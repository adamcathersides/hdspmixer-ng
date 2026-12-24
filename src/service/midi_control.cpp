// SPDX-License-Identifier: GPL-2.0-or-later
#include "service/midi_control.h"

#include "core/control_value.h"
#include "service/control_key.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace hdsp {
namespace {

// Many devices send where all their knobs are when they are opened.
constexpr qint64 kSettleMs = 500;
constexpr qint64 kGestureMs = 1000; // a longer rest starts the next one
constexpr qint64 kLearnMs = 30'000;
constexpr int kLookMs = 200; // at the clock while learning
constexpr int kLowerMs = 3; // an upper half counts alone after that

bool isKnobShape(ControlShape shape)
{
    return shape == ControlShape::Level || shape == ControlShape::Pan;
}

// Where an endless knob takes a control. It stops at 0 dB and in the middle as a normal
// knob does.
double turned(const ParamId &id, double position, int steps)
{
    const double wanted = std::clamp(position + steps / 127.0, 0.0, 1.0);
    const double centre = id.kind == Kind::SendLevel ? positionOf(id, 1.0) : 0.5;
    const bool hasCentre = id.kind == Kind::SendLevel || id.kind == Kind::SendPan;
    return hasCentre && std::abs(wanted - centre) < 0.5 / 127 ? centre : wanted;
}

} // namespace

MidiControl::MidiControl(Engine &engine, MidiPorts &ports, MidiSetup setup,
                         std::function<bool(const MidiSetup &)> save, std::function<qint64()> nowMs)
    : engine_(engine), ports_(ports), setup_(std::move(setup)), save_(std::move(save)),
      nowMs_(std::move(nowMs)), feedback_(engine, ports, nowMs_)
{
    learnTimer_.setInterval(kLookMs);
    connect(&learnTimer_, &QTimer::timeout, this, [this] {
        if (learning_ && nowMs_() >= learning_->untilMs)
            endLearning(LearnResult::TimedOut);
    });
    lowerTimer_.setSingleShot(true);
    lowerTimer_.setTimerType(Qt::PreciseTimer);
    lowerTimer_.setInterval(kLowerMs);
    connect(&lowerTimer_, &QTimer::timeout, this, [this] {
        const qint64 now = nowMs_();
        for (auto &[id, source] : sources_)
            if (source.waitsAt)
                turnByUpper(id, source, isQuiet(*source.waitsAt, id.device, now) ? Hearing::Quiet : source.upperHeard);
    });
    bind();
}

void MidiControl::start()
{
    connect(&engine_, &Engine::reset, this, &MidiControl::onReset);
    connect(&ports_, &MidiPorts::received, this, &MidiControl::onReceived);
    connect(&ports_, &MidiPorts::devicesChanged, this, &MidiControl::onDevices);
    connect(&ports_, &MidiPorts::gone, this, &MidiControl::onGone);
    connect(&ports_, &MidiPorts::lostMessages, this, &MidiControl::onLostMessages);
    connect(&ports_, &MidiPorts::problemChanged, this, [this](const QString &problem) {
        portsProblem_ = problem;
        emit changed();
    });
    bind(); // the engine may have started since
    feedback_.set(setup_, devices_);
    connectDevices();
    ports_.start();
}

void MidiControl::setFileProblem(const QString &problem)
{
    if (std::exchange(fileProblem_, problem) != problem)
        emit changed();
}

QString MidiControl::problem() const
{
    for (const QString &problem : { portsProblem_, saveProblem_ })
        if (!problem.isEmpty())
            return problem;
    return fileProblem_;
}

// --- Mappings

MidiMappings::Learn MidiControl::learn(const Target &target, int learner)
{
    Target first = target;
    const Mixer &mixer = engine_.mixer();
    if (mixer.layout().pairs.empty())
        return Learn::NoSuchControl;
    if (ParamId *id = std::get_if<ParamId>(&first)) {
        if (!mixer.get(*id))
            return Learn::NoSuchControl;
        // The strips of a link share all but the pan.
        if (isStripControl(id->kind) && id->kind != Kind::SendPan
            && mixer.get({ Kind::Link, id->row, id->ch }) == 1.0)
            id->ch &= ~1;
    }
    const QString key = controlKey(mixer.layout(), first);
    if (key.isEmpty())
        return Learn::NoSuchControl;
    if (learning_ && learning_->learner != learner)
        return Learn::Busy;
    if (learning_)
        endLearning(LearnResult::Cancelled);
    endTalk();
    learning_ = std::make_unique<Learning>(
        Learning{ learner, target, key, SourceFinder(shapeOf(first)), nowMs_() + kLearnMs });
    learnTimer_.start();
    connectDevices();
    return Learn::Started;
}

void MidiControl::cancelLearn(int learner)
{
    if (learning_ && learning_->learner == learner)
        endLearning(LearnResult::Cancelled);
}

void MidiControl::endLearning(LearnResult::How how, int mapping)
{
    const std::unique_ptr<Learning> ended = std::exchange(learning_, nullptr);
    learnTimer_.stop();
    connectDevices();
    emit learnEnded(ended->learner, { how, ended->asked, mapping });
}

void MidiControl::finishLearning(const Learned &learned)
{
    std::vector<Mapping> &mappings = setup_.mappings;
    auto mapping = std::find_if(mappings.begin(), mappings.end(), [&](const Mapping &m) {
        return m.source == learned.source && m.target == learning_->key;
    });
    if (mapping == mappings.end()) {
        if (mappings.size() >= size_t(kMaxMappings))
            return endLearning(LearnResult::Cancelled);
        int id = 0;
        for (const Mapping &m : mappings)
            id = std::max(id, m.id);
        mappings.push_back({ id + 1, learned.source, learning_->key, learned.options });
        mapping = mappings.end() - 1;
    } else {
        mapping->options.encoder = learned.options.encoder;
    }
    const int id = mapping->id;
    setupChanged();
    endLearning(LearnResult::Learned, id);
}

bool MidiControl::edit(const Mapping &wanted)
{
    std::vector<Mapping> &mappings = setup_.mappings;
    const auto mapping = std::find_if(mappings.begin(), mappings.end(),
                                      [&](const Mapping &m) { return m.id == wanted.id; });
    if (mapping == mappings.end())
        return false;
    if (*mapping == wanted)
        return true;
    letGo(wanted.id);
    forgetHold(wanted.id);
    *mapping = wanted;
    // Two that are the same would switch something on and off again.
    std::erase_if(mappings, [&](const Mapping &m) {
        const bool twin = m.id != wanted.id && m.source == wanted.source && m.target == wanted.target;
        if (twin)
            letGo(m.id), forgetHold(m.id);
        return twin;
    });
    setupChanged();
    return true;
}

bool MidiControl::remove(int id)
{
    if (std::erase_if(setup_.mappings, [&](const Mapping &m) { return m.id == id; }) == 0)
        return false;
    letGo(id);
    forgetHold(id);
    setupChanged();
    return true;
}

void MidiControl::setFeedback(const QString &device, bool on)
{
    if (on ? setup_.silent.erase(device) > 0 : setup_.silent.insert(device).second)
        setupChanged();
}

void MidiControl::setupChanged()
{
    bind();
    feedback_.set(setup_, devices_);
    connectDevices();
    const bool saved = save_(setup_);
    saveProblem_ = saved ? QString() : QStringLiteral("The MIDI mappings could not be saved.");
    if (saved) // a bad file has been replaced, and kept under another name
        fileProblem_.clear();
    emit changed();
}

void MidiControl::connectDevices()
{
    QStringList devices;
    for (const Mapping &mapping : setup_.mappings)
        devices.append(mapping.source.device);
    devices.sort();
    devices.removeDuplicates();
    ports_.setWanted(devices, learning_ != nullptr);
}

void MidiControl::bind()
{
    std::map<MidiSource, Source> before = std::exchange(sources_, {});
    for (const Mapping &mapping : setup_.mappings) {
        const std::optional<Target> target = controlFor(engine_.mixer().layout(), mapping.target);
        if (!target)
            continue;
        const auto [it, isNew] = sources_.try_emplace(mapping.source);
        const auto old = before.find(mapping.source);
        if (isNew && old != before.end()) {
            it->second = old->second;
            it->second.bindings.clear();
        }
        std::vector<Binding> &bindings = it->second.bindings;
        if (std::any_of(bindings.begin(), bindings.end(),
                        [&](const Binding &b) { return b.target == *target; }))
            continue; // a file can have the same twice
        Binding binding{ mapping.id, *target, mapping.options, {} };
        if (old != before.end()) // what has not changed goes on
            for (const Binding &b : old->second.bindings)
                if (b.mapping == mapping.id && b.target == *target && b.options == mapping.options)
                    binding = b;
        bindings.push_back(std::move(binding));
    }
}

// --- Devices

void MidiControl::onDevices(const std::vector<MidiDevice> &devices)
{
    const std::map<int, Port> before = known_;
    for (const auto &[port, was] : before)
        if (std::none_of(devices.begin(), devices.end(), [&, port = port, name = was.device](const MidiDevice &d) {
                return d.port == port && d.name == name;
            }))
            onGone(port);
    for (const MidiDevice &device : devices)
        known_.try_emplace(device.port, Port{ device.name, nowMs_() });
    if (std::exchange(devices_, devices) == devices)
        return;
    feedback_.set(setup_, devices_);
    emit changed();
}

void MidiControl::onGone(int port)
{
    std::erase_if(talking_, [&](const auto &held) { return held.second == port; });
    if (talking_.empty() && engine_.holdsTalk(kMidiOrigin))
        engine_.releaseTalk(kMidiOrigin);
    // Other switches stay as they are: a mute that ends by itself would be loud.
    std::erase_if(holding_, [&](const auto &held) { return held.second == port; });
    const auto known = known_.find(port);
    if (known == known_.end())
        return;
    for (auto &[id, source] : sources_) {
        if (id.device != known->second.device)
            continue;
        source.forget();
        for (Binding &binding : source.bindings)
            binding.takeover.forget(), binding.knob.reset();
    }
    known_.erase(known);
}

void MidiControl::onLostMessages()
{
    endTalk(); // the release may be among them
    for (auto &[id, source] : sources_)
        source.forget();
}

void MidiControl::onReset()
{
    endTalk();
    if (learning_)
        endLearning(LearnResult::Cancelled);
    bind();
    for (auto &[id, source] : sources_) {
        source.edit = 0;
        for (Binding &binding : source.bindings)
            binding.takeover.release();
    }
    // Not now: others have yet to hear of the new layout.
    if (!letGo_.empty())
        QMetaObject::invokeMethod(this, &MidiControl::switchOffLetGo, Qt::QueuedConnection);
}

// --- Messages

bool MidiControl::isQuiet(int port, const QString &device, qint64 atMs)
{
    const Port &from = known_.try_emplace(port, Port{ device, atMs }).first->second;
    return atMs - from.sinceMs < kSettleMs || learning_ || !engine_.cardPresent();
}

void MidiControl::onReceived(const std::vector<MidiInput> &inputs)
{
    for (const MidiInput &input : inputs) {
        const bool echo = feedback_.isEcho(input);
        const bool quiet = isQuiet(input.port, input.device, input.atMs);
        handle(input, echo ? Hearing::Echo : quiet ? Hearing::Quiet : Hearing::All);
        if (!learning_ || echo)
            continue;
        const bool before = learning_->finder.oneWay();
        if (const std::optional<Learned> learned = learning_->finder.hear(input))
            finishLearning(*learned);
        else if (!before && learning_->finder.oneWay())
            emit turnedOneWay(learning_->learner, learning_->asked);
    }
}

void MidiControl::handle(const MidiInput &input, Hearing hearing)
{
    const MidiMessage &message = input.message;
    const auto find = [&](SourceType type, int number) {
        return sources_.find({ input.device, type, message.channel, number });
    };
    if (message.type == MidiMessage::PitchBend) {
        if (const auto it = find(SourceType::PitchBend, 0); it != sources_.end())
            turn(it->first, it->second, message.value, 16383, input.atMs, hearing);
        return;
    }
    if (message.type != MidiMessage::ControlChange) {
        const bool down = message.type == MidiMessage::NoteOn && message.value > 0;
        hearWithoutControl({ input.device, SourceType::Note, message.channel, message.number }, down,
                           input.port, hearing);
        const auto it = find(SourceType::Note, message.number);
        if (it == sources_.end())
            return;
        if (hearing == Hearing::Echo) {
            if (!down)
                endTalkOf(it->second);
        } else if (down) {
            press(it->second, input.port, hearing);
        } else {
            release(it->second);
        }
        return;
    }
    if (const auto it = find(SourceType::Cc14, message.number); it != sources_.end())
        hearUpper(it->first, it->second, input, hearing);
    if (const auto it = find(SourceType::Cc14, message.number - 32); it != sources_.end()) {
        Source &source = it->second;
        source.lower = message.value;
        if (source.upper) {
            source.waitsAt.reset();
            turn(it->first, source, *source.upper << 7 | message.value, 16383, input.atMs, hearing);
        }
    }
    hearWithoutControl({ input.device, SourceType::Cc, message.channel, message.number },
                       message.value >= 64, input.port, hearing);
    const auto it = find(SourceType::Cc, message.number);
    if (it == sources_.end())
        return;
    turn(it->first, it->second, message.value, 127, input.atMs, hearing);
    const bool down = message.value >= 64;
    if (hearing == Hearing::Echo) {
        if (!down)
            endTalkOf(it->second);
        return;
    }
    const bool wasDown = std::exchange(it->second.down, down).value_or(false);
    if (down && !wasDown)
        press(it->second, input.port, hearing);
    else if (!down)
        release(it->second);
}

// The upper half comes first, as the standard has it. With the old lower half it would be
// a step to and fro, so it waits for the new one.
void MidiControl::hearUpper(const MidiSource &from, Source &source, const MidiInput &input, Hearing hearing)
{
    if (source.waitsAt)
        turnByUpper(from, source, source.upperHeard);
    const int value = input.message.value;
    source.upperBefore = source.upper.value_or(value);
    source.upper = value;
    source.waitsAt = input.port;
    source.upperMs = input.atMs;
    source.upperHeard = hearing;
    if (!lowerTimer_.isActive()) // if it ends too early for this one, nothing is lost
        lowerTimer_.start();
}

// The lower half may still come: this must not go beyond it.
void MidiControl::turnByUpper(const MidiSource &from, Source &source, Hearing hearing)
{
    source.waitsAt.reset();
    const int upper = *source.upper;
    if (!source.lower) // the device seems to have none
        return turn(from, source, upper, 127, source.upperMs, hearing);
    const int lower = upper > source.upperBefore ? 0 : upper < source.upperBefore ? 127 : *source.lower;
    turn(from, source, upper << 7 | lower, 16383, source.upperMs, hearing);
}

void MidiControl::turn(const MidiSource &from, Source &source, int value, int steps, qint64 atMs,
                       Hearing hearing)
{
    const Mixer &mixer = engine_.mixer();
    struct Move {
        Binding *binding;
        ParamId id;
        std::optional<double> value; // nothing if it is there already
        bool jumps = false;
    };
    // Decided for all before any is set: one can move another by its group.
    std::vector<Move> moves;
    bool disturbed = false;
    for (Binding &binding : source.bindings) {
        const ParamId *id = std::get_if<ParamId>(&binding.target);
        const std::optional<double> has = id ? mixer.get(*id) : std::nullopt;
        if (!has || !isKnobShape(shapeOf(id->kind)))
            continue;
        if (from.type == SourceType::Cc && binding.options.encoder != Encoder::Absolute) {
            const int by = encoderSteps(binding.options.encoder, value);
            if (hearing != Hearing::All || by == 0)
                continue;
            moves.push_back({ &binding, *id, valueAt(*id, turned(*id, positionOf(*id, *has), by)) });
            disturbed |= binding.edit == source.edit && binding.left != *has;
            continue;
        }
        const double position = midiPosition(*id, value, steps);
        const Takeover::Result result =
            binding.takeover.move(position, 1.0 / steps, *has, positionOf(*id, *has), atMs,
                                  hearing != Hearing::Echo);
        // Not if the device only repeats where the knob is, or tells it for the first time.
        const bool moved = binding.knob && *binding.knob != position;
        binding.knob = position;
        if (hearing != Hearing::All) {
            // A hand that passes the value of an echo is still on the knob.
            const bool goesOn = result == Takeover::Result::Follow || result == Takeover::Result::Same;
            if (hearing == Hearing::Quiet || !goesOn)
                binding.takeover.release();
        } else if (result == Takeover::Result::Wait && moved && binding.options.pickup == Pickup::Jump) {
            moves.push_back({ &binding, *id, valueAt(*id, position), true });
            disturbed |= binding.edit == source.edit && binding.left != *has;
        } else if (result == Takeover::Result::Wait) {
            emit waiting(*id, position);
        } else {
            const bool there = result == Takeover::Result::Same;
            moves.push_back({ &binding, *id, there ? std::nullopt : std::optional(valueAt(*id, position)) });
            disturbed |= binding.edit == source.edit && binding.left != *has;
        }
    }
    if (hearing != Hearing::All)
        return;
    if (source.edit == 0 || disturbed || atMs - source.movedMs >= kGestureMs)
        source.edit = ++lastEdit_;
    source.movedMs = atMs;

    // Those that the first one's group has moved are then away from where the gesture
    // held them, so that they do not move the group once more.
    if (moves.size() > 1)
        for (const Move &move : moves)
            engine_.hold(move.id, *mixer.get(move.id), kMidiOrigin, source.edit);
    // One that jumps does so alone, as it is then not where the gesture held it. The
    // group goes along from there.
    for (const Move &move : moves)
        if (move.jumps)
            engine_.hold(move.id, *move.value, kMidiOrigin, source.edit);
    for (const Move &move : moves)
        if (move.value)
            engine_.set(move.id, *move.value, kMidiOrigin, source.edit);
    for (const Move &move : moves) {
        Binding &binding = *move.binding;
        const double has = *mixer.get(move.id);
        binding.takeover.follow(has);
        if (move.value || binding.edit == source.edit) {
            binding.edit = source.edit;
            binding.left = has;
        }
    }
}

// The same as in the window.
bool MidiControl::mayPress(const ParamId &id) const
{
    const Roles &roles = engine_.mixer().roles();
    switch (id.kind) {
    case Kind::Dim:
    case Kind::Mono: return roles.main >= 0;
    case Kind::SpeakerB: return roles.main >= 0 && roles.speakerB >= 0;
    case Kind::Talkback: return roles.main >= 0 && roles.talkInput >= 0;
    default: return true;
    }
}

void MidiControl::press(Source &source, int port, Hearing hearing)
{
    if (hearing != Hearing::All)
        return;
    // First, so that the switches toggle what these leave.
    for (const Binding &binding : source.bindings)
        if (const Action *action = std::get_if<Action>(&binding.target))
            perform(*action);
    const Mixer &mixer = engine_.mixer();
    std::vector<std::pair<ParamId, double>> switches;
    for (const Binding &binding : source.bindings) {
        const ParamId *id = std::get_if<ParamId>(&binding.target);
        const std::optional<double> has = id ? mixer.get(*id) : std::nullopt;
        if (!has || !mayPress(*id))
            continue;
        const ControlShape shape = shapeOf(id->kind);
        if (shape == ControlShape::Switch) {
            const bool holds = binding.options.button == ButtonMode::Follow;
            if (holds)
                holding_[binding.mapping] = port;
            switches.emplace_back(*id, holds || *has == 0.0 ? 1.0 : 0.0);
        } else if (shape == ControlShape::Hold) {
            engine_.holdTalk(kMidiOrigin);
            if (engine_.holdsTalk(kMidiOrigin))
                talking_[binding.mapping] = port;
        }
    }
    setAll(switches);
}

void MidiControl::setAll(const std::vector<std::pair<ParamId, double>> &switches)
{
    if (switches.empty())
        return;
    const qint64 edit = ++lastEdit_;
    if (switches.size() > 1) // as in turn
        for (const auto &[id, value] : switches)
            engine_.hold(id, *engine_.mixer().get(id), kMidiOrigin, edit);
    for (const auto &[id, value] : switches)
        engine_.set(id, value, kMidiOrigin, edit);
}

void MidiControl::perform(const Action &action)
{
    switch (action.what) {
    case Action::RecallSnapshot: engine_.recallSnapshot(action.slot); break;
    case Action::StoreSnapshot: engine_.storeSnapshot(action.slot); break;
    case Action::Undo: engine_.undo(); break;
    case Action::Redo: engine_.redo(); break;
    }
}

void MidiControl::release(const Source &source)
{
    std::vector<std::pair<ParamId, double>> switches;
    for (const Binding &binding : source.bindings) {
        letGo(binding.mapping);
        const ParamId *id = std::get_if<ParamId>(&binding.target);
        if (holding_.erase(binding.mapping) > 0 && id && !isHeldOn(binding.target))
            switches.emplace_back(*id, 0.0);
    }
    setAll(switches);
}

void MidiControl::hearWithoutControl(const MidiSource &from, bool down, int port, Hearing hearing)
{
    if (hearing == Hearing::Echo || (down ? letGo_.empty() : holding_.empty()))
        return;
    for (const Mapping &mapping : setup_.mappings) {
        if (mapping.source != from || isBound(mapping.id))
            continue;
        if (!down && holding_.erase(mapping.id) > 0)
            letGo_.insert(mapping.id);
        else if (down && letGo_.erase(mapping.id) > 0) // as if it had been held all the time
            holding_[mapping.id] = port;
    }
}

void MidiControl::switchOffLetGo()
{
    std::vector<std::pair<ParamId, double>> switches;
    for (const auto &[from, source] : sources_)
        for (const Binding &binding : source.bindings) {
            const ParamId *id = std::get_if<ParamId>(&binding.target);
            if (letGo_.erase(binding.mapping) > 0 && id && !isHeldOn(binding.target))
                switches.emplace_back(*id, 0.0);
        }
    setAll(switches);
}

bool MidiControl::isBound(int mapping) const
{
    for (const auto &[from, source] : sources_)
        for (const Binding &binding : source.bindings)
            if (binding.mapping == mapping)
                return true;
    return false;
}

void MidiControl::forgetHold(int mapping)
{
    holding_.erase(mapping);
    letGo_.erase(mapping);
}

bool MidiControl::isHeldOn(const Target &target) const
{
    for (const auto &[from, source] : sources_)
        for (const Binding &binding : source.bindings)
            if (binding.target == target && holding_.contains(binding.mapping))
                return true;
    return false;
}

// Ends talkback if this was the last that held it.
void MidiControl::letGo(int mapping)
{
    if (talking_.erase(mapping) > 0 && talking_.empty() && engine_.holdsTalk(kMidiOrigin))
        engine_.releaseTalk(kMidiOrigin);
}

// What looks like an echo can be the release, if the same control change is also for a
// level. A microphone that stays on is worse than one that ends too early.
void MidiControl::endTalkOf(Source &source)
{
    for (const Binding &binding : source.bindings)
        if (talking_.contains(binding.mapping)) {
            letGo(binding.mapping);
            source.down = false; // so that the next press counts
        }
}

void MidiControl::endTalk()
{
    talking_.clear();
    if (engine_.holdsTalk(kMidiOrigin))
        engine_.releaseTalk(kMidiOrigin);
}

} // namespace hdsp
