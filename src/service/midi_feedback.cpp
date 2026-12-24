// SPDX-License-Identifier: GPL-2.0-or-later
#include "service/midi_feedback.h"

#include "core/control_value.h"
#include "service/control_key.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <utility>

namespace hdsp {
namespace {

int stepsOf(SourceType type)
{
    return type == SourceType::Cc14 || type == SourceType::PitchBend ? 16383 : 127;
}

// The inverse of midiPosition
int midiValue(const ParamId &id, double position, int steps)
{
    if (id.kind == Kind::SendPan) {
        const int middle = (steps + 1) / 2;
        return int(std::lround(position <= 0.5 ? 2.0 * position * middle
                                               : middle + (2.0 * position - 1.0) * (steps - middle)));
    }
    return int(std::lround(position * steps));
}

std::vector<MidiMessage> messagesFor(const MidiSource &source, int value)
{
    const auto channel = uint8_t(source.channel), number = uint8_t(source.number);
    switch (source.type) {
    case SourceType::Cc:
        return { { MidiMessage::ControlChange, channel, number, uint16_t(value) } };
    case SourceType::Cc14:
        return { { MidiMessage::ControlChange, channel, number, uint16_t(value >> 7) },
                 { MidiMessage::ControlChange, channel, uint8_t(number + 32), uint16_t(value & 127) } };
    case SourceType::PitchBend: return { { MidiMessage::PitchBend, channel, 0, uint16_t(value) } };
    case SourceType::Note: // off is velocity 0, which every device with lights knows
        return { { MidiMessage::NoteOn, channel, number, uint16_t(value) } };
    }
    return {};
}

bool isNote(const MidiMessage &message)
{
    return message.type == MidiMessage::NoteOn || message.type == MidiMessage::NoteOff;
}

bool isPress(const MidiMessage &message)
{
    return isNote(message) ? message.type == MidiMessage::NoteOn && message.value > 0
                           : message.value >= 64;
}

bool isSame(const MidiMessage &sent, const MidiMessage &heard)
{
    if (isNote(sent) && isNote(heard) && !isPress(sent) && !isPress(heard))
        return sent.channel == heard.channel && sent.number == heard.number;
    return sent == heard;
}

} // namespace

MidiFeedback::MidiFeedback(const Engine &engine, MidiPorts &ports, std::function<qint64()> nowMs)
    : engine_(engine), ports_(ports), nowMs_(std::move(nowMs))
{
    timer_.setSingleShot(true);
    timer_.setTimerType(Qt::PreciseTimer);
    connect(&timer_, &QTimer::timeout, this, &MidiFeedback::tick);
    connect(&engine_, &Engine::changed, this, &MidiFeedback::onChanged);
    connect(&engine_, &Engine::reset, this, [this] {
        for (auto &[id, source] : sources_)
            source.sent = source.shown = std::nullopt;
        bind();
    });
}

void MidiFeedback::set(const MidiSetup &setup, const std::vector<MidiDevice> &devices)
{
    std::map<QString, Device> before = std::exchange(devices_, {});
    for (const MidiDevice &device : devices)
        if (device.output)
            devices_[device.name].ports.insert(device.port);
    for (auto &[name, device] : devices_) {
        const auto old = before.find(name);
        const bool isNew = old == before.end()
            || !std::includes(old->second.ports.begin(), old->second.ports.end(),
                              device.ports.begin(), device.ports.end());
        if (!isNew)
            device = Device{ device.ports, old->second.firstSentMs, old->second.echoes };
        else // but what another of that name was sent can still return
            for (auto &[from, source] : sources_)
                if (from.device == name)
                    source = Source{ .id = source.id, .recent = std::move(source.recent) };
    }
    setup_ = setup;
    bind();
}

void MidiFeedback::bind()
{
    Sources before = std::exchange(sources_, {});
    byControl_.clear();
    for (const Mapping &mapping : setup_.mappings) {
        const MidiSource &from = mapping.source;
        if (!devices_.contains(from.device) || setup_.silent.contains(from.device)
            || sources_.contains(from))
            continue;
        const std::optional<Target> target = controlFor(engine_.mixer().layout(), mapping.target);
        const ParamId *id = target ? std::get_if<ParamId>(&*target) : nullptr;
        if (!id)
            continue;
        const ControlShape shape = shapeOf(id->kind);
        const bool button = shape != ControlShape::Level && shape != ControlShape::Pan;
        if (!button && from.type == SourceType::Note)
            continue;
        Source source;
        if (const auto old = before.find(from); old != before.end())
            source = std::move(old->second); // what it shows, and what may still return
        source.id = *id;
        source.button = button;
        source.endless = from.type == SourceType::Cc && mapping.options.encoder != Encoder::Absolute;
        source.due = true;
        Source &added = sources_.emplace(from, std::move(source)).first->second;
        byControl_[*id].push_back(&added);
    }
    tick();
}

void MidiFeedback::onChanged(const std::vector<Change> &changes)
{
    bool any = false;
    for (const Change &change : changes)
        if (const auto it = byControl_.find(change.id); it != byControl_.end())
            for (Source *source : it->second)
                any = source->due = true;
    if (any)
        tick();
}

int MidiFeedback::valueOf(const MidiSource &from, const Source &source) const
{
    const double value = engine_.mixer().get(source.id).value_or(0.0);
    const int steps = stepsOf(from.type);
    if (source.button)
        return value != 0.0 ? steps : 0;
    return midiValue(source.id, positionOf(source.id, value), steps);
}

void MidiFeedback::tick()
{
    const qint64 now = nowMs_();
    const auto wait = [this](qint64 ms) {
        if (!timer_.isActive())
            timer_.start(int(ms));
    };
    if (tickedMs_ && now - *tickedMs_ < kIntervalMs)
        return wait(kIntervalMs - (now - *tickedMs_));
    tickedMs_ = now;

    std::vector<Sources::value_type *> due;
    for (auto &entry : sources_)
        if (entry.second.due)
            due.push_back(&entry);
    // Everybody gets a turn, although not all fit in at once.
    std::stable_sort(due.begin(), due.end(), [](const auto *a, const auto *b) {
        return a->second.sentMs < b->second.sentMs;
    });
    std::map<QString, std::vector<MidiMessage>> out;
    bool left = false;
    for (auto *entry : due) {
        const MidiSource &from = entry->first;
        Source &source = entry->second;
        const int value = valueOf(from, source);
        const bool rests = !source.movedMs || now - *source.movedMs >= kRestMs;
        const bool changed = source.sent != value;
        // The light of a button need not wait: nobody's finger holds it in place.
        if (!rests && !(source.button && changed)) {
            left = true;
            continue;
        }
        const int tolerance = source.heardIt && stepsOf(from.type) > 127 ? 2 : 0;
        if (source.shown && std::abs(*source.shown - value) <= tolerance) {
            source.due = false;
            continue;
        }
        std::vector<MidiMessage> &messages = out[from.device];
        const std::vector<MidiMessage> own = messagesFor(from, value);
        if (messages.size() + own.size() > size_t(kAtOnce)) {
            left = true;
            continue;
        }
        std::erase_if(source.recent, [&](const Sent &s) { return now - s.atMs > kEchoMs; });
        for (const MidiMessage &message : own) {
            messages.push_back(message);
            source.recent.push_back({ message, now });
        }
        source.sent = source.shown = value;
        source.heardIt = false;
        source.sentMs = now;
        source.due = !rests; // once more, as some buttons have changed their light by then
        left = left || source.due;
        if (!rests)
            source.shown.reset();
    }
    for (const auto &[name, messages] : out) {
        if (messages.empty())
            continue;
        Device &device = devices_[name];
        if (!device.firstSentMs)
            device.firstSentMs = now;
        ports_.send(name, messages);
    }
    if (left)
        wait(kIntervalMs);
}

bool MidiFeedback::isEcho(const MidiInput &input)
{
    const MidiMessage &message = input.message;
    bool echo = false;
    const auto look = [&](SourceType type, int number) {
        const auto it = sources_.find({ input.device, type, message.channel, number });
        if (it != sources_.end())
            echo = hear(it->first, it->second, input) || echo;
    };
    switch (message.type) {
    case MidiMessage::ControlChange:
        look(SourceType::Cc, message.number);
        look(SourceType::Cc14, message.number);
        look(SourceType::Cc14, message.number - 32);
        break;
    case MidiMessage::PitchBend: look(SourceType::PitchBend, 0); break;
    case MidiMessage::NoteOn:
    case MidiMessage::NoteOff: look(SourceType::Note, message.number); break;
    }
    return echo;
}

bool MidiFeedback::hear(const MidiSource &from, Source &source, const MidiInput &input)
{
    const MidiMessage &message = input.message;
    const bool returned = std::any_of(source.recent.begin(), source.recent.end(), [&](const Sent &s) {
        return isSame(s.message, message) && input.atMs - s.atMs <= kEchoMs;
    });
    // Whether a device returns things shows with the first ones that it gets. If it does
    // not, a button that is pressed twice in a row has to work twice, and a knob may be
    // turned to where it was just sent.
    Device &device = devices_[input.device];
    if (!device.echoes) {
        if (returned)
            device.echoes = true;
        else if (device.firstSentMs && input.atMs - *device.firstSentMs > kEchoMs)
            device.echoes = false;
    }

    if (source.button) {
        const bool press = isPress(message);
        const bool echo = returned && (press ? device.echoes.value_or(true) : !source.pressed);
        if (echo)
            return true;
        source.pressed = press;
        source.shown.reset();
    } else if (returned && device.echoes.value_or(true)) {
        return true;
    } else if (source.endless) {
        source.shown.reset();
    } else if (from.type == SourceType::Cc14) {
        (message.number == from.number ? source.upper : source.lower) = message.value;
        source.shown = source.upper && source.lower ? std::optional(*source.upper << 7 | *source.lower)
                                                    : std::nullopt;
        source.heardIt = true;
    } else {
        source.shown = message.value;
        source.heardIt = true;
    }
    source.movedMs = input.atMs;
    source.due = true;
    if (!timer_.isActive())
        timer_.start(kIntervalMs);
    return false;
}

} // namespace hdsp
