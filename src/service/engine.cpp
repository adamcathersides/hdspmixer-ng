// SPDX-License-Identifier: GPL-2.0-or-later
#include "service/engine.h"

#include "core/gain.h"
#include "ipc/messages.h"

#include <QFile>
#include <QJsonArray>

#include <dirent.h>
#include <fcntl.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

namespace hdsp {
namespace {

constexpr int kSaveDelayMs = 500;
constexpr int kMaxSaveDelayMs = 5000; // if there is always another change
constexpr int kRetryMs = 1000;
constexpr int kDriverLookMs = 20; // as long as a reset by snd-hdspe may be heard
constexpr int kLastTries = 3; // to close the microphone at the end
constexpr int kLastTryMs = 50;
constexpr size_t kMaxGestures = 64; // far more than go on at once

QString speedKey(Speed speed)
{
    switch (speed) {
    case Speed::Single: return QStringLiteral("single");
    case Speed::Double: return QStringLiteral("double");
    case Speed::Quad: break;
    }
    return QStringLiteral("quad");
}

constexpr const char *kRoleNames[] = { "", "main", "speakerB", "phones1", "phones2",
                                       "phones3", "phones4" }; // by Role
const QString kSpeakerBRole = QStringLiteral("speakerB");
const QString kTalkInput = QStringLiteral("talkInput");
const QString kNoSpeakerB = QStringLiteral("noSpeakerB");

// The switches beside the mix that each speed has its own of, because they go off when
// the card's gains are adopted, and then only there.
constexpr ParamId kSwitches[] = { { Kind::Dim }, { Kind::Mono }, { Kind::SpeakerB },
                                  { Kind::MuteGroup, {}, 0 }, { Kind::MuteGroup, {}, 1 },
                                  { Kind::MuteGroup, {}, 2 }, { Kind::MuteGroup, {}, 3 } };
static_assert(kGroups == 4);

bool isSwitch(Kind kind)
{
    return std::any_of(std::begin(kSwitches), std::end(kSwitches),
                       [&](const ParamId &id) { return id.kind == kind; });
}

// The controls beside the mix that are the same at every speed and are saved.
bool isShared(Kind kind)
{
    return !isMixControl(kind) && !isSwitch(kind) && kind != Kind::Talkback;
}

QString pathOf(const ParamId &id)
{
    return QString::fromStdString(toPath(id));
}

// The controls of the wanted kinds that are not at their default.
QJsonObject toJson(const Mixer &mixer, bool (*wanted)(Kind))
{
    const std::vector<Change> values = mixer.all();
    const std::vector<Change> defaults = Mixer(mixer.layout()).all(); // in the same order
    QJsonObject json;
    for (size_t i = 0; i < values.size(); ++i)
        if (wanted(values[i].id.kind) && values[i].value != defaults[i].value)
            json[pathOf(values[i].id)] = values[i].value;
    return json;
}

// The mixer must be new. It ignores controls it lacks and clamps the values. Those
// that are not part of a mix are left alone.
void restore(Mixer &mixer, const QJsonObject &json)
{
    // Links come last: a linked strip would pass its values on to its partner,
    // which may have its own mute and pan. Levels are equal by then, so that
    // making the link does not change them.
    std::vector<Change> links;
    for (auto it = json.begin(); it != json.end(); ++it) {
        const std::optional<ParamId> id = fromPath(it.key().toStdString());
        if (!id || !isMixControl(id->kind))
            continue;
        if (id->kind == Kind::Link)
            links.push_back({ *id, it->toDouble() });
        else
            mixer.set(*id, it->toDouble());
    }
    for (const Change &link : links)
        mixer.set(link.id, link.value);
}

// Every crosspoint of the card that no control of the mixer is for, silent.
std::vector<GainWrite> crosspointsOutside(CardType type, const Mixer &mixer)
{
    std::set<std::pair<int, int>> inside;
    for (const GainWrite &g : mixer.gains())
        inside.emplace(g.src, g.dst);
    std::vector<GainWrite> outside;
    for (int src = 0; src < kMaxSources; ++src)
        for (int dst = 0; dst < kMaxDestinations; ++dst)
            if (hasCrosspoint(type, src, dst) && !inside.contains({ src, dst }))
                outside.push_back({ src, dst, 0 });
    return outside;
}

Roles rolesIn(const Layout &layout, const QJsonObject &named, bool noSpeakerB)
{
    const auto pairOf = [&](const QString &role) {
        for (size_t pair = 0; pair < layout.pairs.size(); ++pair)
            if (named[role].toString() == channelKey(Row::Output, layout.outputs[2 * pair]))
                return int(pair);
        return -1;
    };
    Roles roles{ .main = pairOf(QStringLiteral("main")) };
    if (!noSpeakerB)
        roles.speakerB = pairOf(kSpeakerBRole);
    for (size_t i = 0; i < roles.phones.size(); ++i)
        roles.phones[i] = pairOf(QLatin1String(kRoleNames[size_t(Role::Phones1) + i]));
    for (size_t ch = 0; ch < layout.inputs.size(); ++ch)
        if (named[kTalkInput].toString() == channelKey(Row::Input, layout.inputs[ch]))
            roles.talkInput = int(ch);
    return roles;
}

// The levels that keep a mixer's outputs as quiet as they are when they are no longer Main
// or Speaker B: as dim has made them, and silent if that is Main while Speaker B plays.
std::vector<Change> levelsWithoutMonitor(const Mixer &mixer, const Roles &before, const Roles &after, bool dimmed,
                                         bool playsB)
{
    std::vector<Change> levels;
    for (int pair = 0; pair < int(mixer.layout().pairs.size()); ++pair) {
        const bool silent = playsB && pair == before.main && before.speakerB >= 0;
        if (!before.isMonitor(pair) || after.isMonitor(pair) || !(dimmed || silent))
            continue;
        const double factor = silent ? 0.0 : *mixer.get({ Kind::DimLevel });
        for (int out : { 2 * pair, 2 * pair + 1 }) {
            const ParamId id{ Kind::OutputLevel, Row::Output, out };
            levels.push_back({ id, *mixer.get(id) * factor });
        }
    }
    return levels;
}

// Speaker B starts at Main's level, not at whatever its outputs had while they were
// not in use: its own mix is silent, so nobody has heard that. If only Main is new,
// what is lower than Main stays.
std::vector<Change> levelsForSpeakerB(const Mixer &mixer, const Roles &before, const Roles &after)
{
    if (after.main < 0 || after.speakerB < 0 || (before.main >= 0 && before.speakerB == after.speakerB))
        return {};
    const auto level = [&](int pair, int side) {
        return *mixer.get({ Kind::OutputLevel, Row::Output, 2 * pair + side });
    };
    std::array<double, 2> wanted{ level(after.main, 0), level(after.main, 1) };
    if (before.speakerB == after.speakerB)
        for (int side : { 0, 1 })
            wanted[size_t(side)] = std::min(wanted[size_t(side)], level(after.speakerB, side));
    if (mixer.get({ Kind::Link, Row::Output, 2 * after.speakerB }) == 1.0)
        wanted[0] = wanted[1] = std::min(wanted[0], wanted[1]);
    std::vector<Change> changes;
    for (int side : { 0, 1 })
        if (level(after.speakerB, side) != wanted[size_t(side)])
            changes.push_back({ { Kind::OutputLevel, Row::Output, 2 * after.speakerB + side }, wanted[size_t(side)] });
    return changes;
}

// For a snapshot. It can be older than the choice of Speaker B, whose outputs may have been
// much louder then, and nobody would hear that before switching to it.
void keepSpeakerB(Mixer &wanted, const Mixer &present)
{
    const Roles &roles = present.roles();
    if (roles.main < 0 || roles.speakerB < 0)
        return;
    const ParamId left{ Kind::OutputLevel, Row::Output, 2 * roles.speakerB };
    const ParamId right{ Kind::OutputLevel, Row::Output, left.ch + 1 };
    double leftLevel = *present.get(left), rightLevel = *present.get(right);
    if (wanted.get({ Kind::Link, Row::Output, left.ch }) == 1.0)
        leftLevel = rightLevel = std::min(leftLevel, rightLevel);
    wanted.set(left, leftLevel);
    wanted.set(right, rightLevel);
}

} // namespace

// Asked again and again by the thread that moves the faders, so it is quick.
bool stockMixerRunning(const QString &procDir)
{
    const std::unique_ptr<DIR, int (*)(DIR *)> proc(
        ::opendir(QFile::encodeName(procDir).constData()), ::closedir);
    if (!proc)
        return false;
    while (const dirent *entry = ::readdir(proc.get())) {
        if (entry->d_name[0] < '0' || entry->d_name[0] > '9')
            continue;
        const std::string path = std::string(entry->d_name) + "/comm";
        const int file = ::openat(::dirfd(proc.get()), path.c_str(), O_RDONLY | O_CLOEXEC);
        if (file < 0)
            continue; // it has ended
        char name[32];
        const ssize_t size = ::read(file, name, sizeof name);
        ::close(file);
        if (size > 0 && std::string_view(name, size_t(size)) == "hdspmixer\n")
            return true;
    }
    return false;
}

Engine::Engine(CardBackend &card, Store &store, std::function<bool()> otherMixerRunning,
               int lookMs)
    : card_(card), store_(store), otherMixerRunning_(std::move(otherMixerRunning)),
      writer_(card), mixer_(Layout{})
{
    clock_.start();
    for (QTimer *timer : { &flushTimer_, &retryTimer_, &saveTimer_, &talkTimer_ })
        timer->setSingleShot(true);
    connect(&flushTimer_, &QTimer::timeout, this, &Engine::flush);
    connect(&retryTimer_, &QTimer::timeout, this, &Engine::onRetry);
    connect(&saveTimer_, &QTimer::timeout, this, &Engine::save);
    connect(&talkTimer_, &QTimer::timeout, this, [this] { closeTalk(false); });
    otherMixerTimer_.setInterval(lookMs);
    connect(&otherMixerTimer_, &QTimer::timeout, this, &Engine::checkOtherMixer);
    driverTimer_.setInterval(kDriverLookMs);
    connect(&driverTimer_, &QTimer::timeout, this, &Engine::undoDriverReset);
}

Engine::~Engine()
{
    const QSignalBlocker quiet(this); // nobody should look at us any more
    if (talks()) {
        lookForOtherMixer();
        if (knowsTheCard()) {
            mixer_.set({ Kind::Talkback }, 0.0);
            flush();
        }
    }
    savePending();
    // There is no later for this.
    for (int i = 0; i < kLastTries; ++i) {
        closeTalk(true);
        if (talkGains_.empty() || !cardPresent_)
            break;
        std::this_thread::sleep_for(std::chrono::milliseconds(kLastTryMs));
    }
}

bool Engine::savePending()
{
    if (flushTimer_.isActive()) {
        flushTimer_.stop();
        flush();
    }
    if (dirty_)
        save();
    return !dirty_;
}

void Engine::start()
{
    connect(&card_, &CardBackend::lost, this, &Engine::onLost);
    connect(&card_, &CardBackend::found, this, &Engine::onFound);
    connect(&card_, &CardBackend::speedChanged, this, &Engine::onSpeedChanged);
    cardPresent_ = true;

    QString warning;
    const std::optional<QJsonObject> saved = store_.load(card_.identity(), &warning);
    setWarning(Warning::File, warning);
    if (saved) {
        speeds_ = (*saved)[QLatin1String("speeds")].toObject();
        roles_ = (*saved)[QLatin1String("roles")].toObject();
        groups_.load((*saved)[QLatin1String("groups")].toObject());
        snapshots_.load((*saved)[QLatin1String("snapshots")].toArray());
        // enterSpeed passes these on.
        const QJsonObject monitor = (*saved)[QLatin1String("monitor")].toObject();
        for (auto it = monitor.begin(); it != monitor.end(); ++it)
            if (const auto id = fromPath(it.key().toStdString()); id && isShared(id->kind))
                mixer_.set(*id, it->toDouble());
        const QJsonObject names = (*saved)[QLatin1String("names")].toObject();
        for (auto it = names.begin(); it != names.end(); ++it)
            if (const QString name = cleanName(it->toString()); !name.isEmpty())
                names_[it.key()] = name;
    }

    checkOtherMixer();
    const bool otherMixer = otherMixerRuns_;
    otherMixerTimer_.start();
    keepPrevious_ = otherMixer && saved;
    // Only here: later speed changes restore even if another mixer is running.
    enterSpeed(!otherMixer, false, false);
    if (card_.driver() == CardDriver::SndHdspe)
        driverTimer_.start();
}

// Whenever a program sets up a stream, snd-hdspe sets each playback to 0 dB on its own
// output, without telling anybody. Returns where it has, and nothing if a gain is neither
// that nor what we left there: then somebody else has changed it.
std::vector<GainWrite> Engine::gainsResetByDriver()
{
    std::vector<GainWrite> reset;
    const Layout &layout = mixer_.layout();
    for (const Channel &output : layout.outputs) {
        const int src = layout.playbackOffset + output.hw;
        if (writer_.isTied(src, output.hw))
            continue; // holds something else than we think anyway
        const std::optional<int> value = card_.readGain(src, output.hw);
        if (!value)
            return {};
        const GainWrite gain{ src, output.hw, *value };
        if (writer_.expects(gain, *value))
            continue;
        if (*value != kHwUnity)
            return {};
        reset.push_back(gain);
    }
    return reset;
}

void Engine::undoDriverReset()
{
    if (!knowsTheCard() || gainsResetByDriver().empty())
        return;
    // The stream may have another rate as well. Then the present mix is not for it.
    const Speed before = speed_;
    card_.refreshSpeed();
    if (speed_ != before || !knowsTheCard())
        return;
    const std::vector<GainWrite> reset = gainsResetByDriver();
    for (const GainWrite &g : reset)
        writer_.forget(g.src, g.dst);
    if (!reset.empty())
        flush();
}

bool Engine::lookForOtherMixer()
{
    otherMixerRuns_ = otherMixerRunning_();
    unchecked_ |= otherMixerRuns_;
    if (otherMixerRuns_)
        rest_.clear();
    return otherMixerRuns_;
}

void Engine::checkOtherMixer()
{
    lookForOtherMixer();
    if (!cardPresent_)
        unchecked_ = otherMixerRuns_; // the gains are lost anyway
    // While it runs, its last word is still to come.
    if ((unchecked_ && !otherMixerRuns_) || changed_.contains(speed_)) {
        const std::optional<bool> changed = cardWasChanged();
        if (!changed && !otherMixerRuns_ && !mixer_.layout().pairs.empty())
            return; // the warnings stay, and we ask again
        if (changed) {
            unchecked_ = otherMixerRuns_;
            if (*changed)
                changed_.insert(speed_);
            else
                changed_.erase(speed_);
        }
    }
    showChangedLevels(); // first, so that there is no moment without a warning
    setWarning(Warning::OtherMixer,
               otherMixerRuns_ ? QStringLiteral("The old hdspmixer is running. Close it: the two "
                                                "overwrite each other's levels.")
                               : QString());
}

std::optional<bool> Engine::cardWasChanged()
{
    if (sync_ != Sync::Done)
        return std::nullopt; // nothing is known about the card yet
    const std::optional<CardGains> card = readGains(seededBy_ == Sync::Restore ? Sync::Restore : Sync::Adopt);
    if (!card)
        return std::nullopt;
    // Both lists are in the same order.
    const std::vector<GainWrite> seen = card->mixer.gains();
    for (size_t i = 0; i < seen.size(); ++i)
        if (!writer_.expects(card->values[i], seen[i].value))
            return true;
    return false;
}

void Engine::showChangedLevels()
{
    setWarning(Warning::ChangedLevels,
               changed_.contains(speed_)
                   ? QStringLiteral("The old hdspmixer has changed levels on the card. "
                                    "Restart the mixer service to restore the mix.")
                   : QString());
}

void Engine::set(const ParamId &id, double value, int origin, qint64 edit)
{
    // Without strips the master switches would still exist.
    if (mixer_.layout().pairs.empty() || !mixer_.get(id))
        return;
    // Whoever held it last time does not hold it now.
    if (id.kind == Kind::Talkback && !talks() && !talkHolders_.contains(origin))
        talkHolders_.clear();
    std::vector<Change> followers; // worked out before the control moves
    if (mayMoveGroups(id, origin, edit))
        followers = balance_.followers(mixer_, groupsHere_, id, value);
    std::vector<Change> changes = mixer_.set(id, value);
    rememberGesture(id, *mixer_.get(id), origin, edit);
    if (changes.empty())
        return; // e.g. "not muted" again, which is not to open the others
    for (const Change &follower : followers) {
        const std::vector<Change> more = mixer_.set(follower.id, follower.value);
        changes.insert(changes.end(), more.begin(), more.end());
    }
    reportEdit(changes, origin, edit);
}

void Engine::holdTalk(int holder)
{
    if (!talks())
        talkHolders_.clear();
    talkHolders_.insert(holder); // first, so that whoever hears of it can ask
    set({ Kind::Talkback }, 1.0, holder);
}

void Engine::releaseTalk(int holder)
{
    talkHolders_.erase(holder);
    if (talkHolders_.empty())
        set({ Kind::Talkback }, 0.0, kEngineOrigin);
}

bool Engine::holdsTalk(int holder) const
{
    return talks() && talkHolders_.contains(holder);
}

void Engine::hold(const ParamId &id, double value, int origin, qint64 edit)
{
    if (!mixer_.layout().pairs.empty() && mixer_.get(id))
        rememberGesture(id, limited(id.kind, value), origin, edit);
}

void Engine::setCell(Row row, int ch, int outCh, double gain, int origin, qint64 edit)
{
    reportEdit(mixer_.setCell(row, ch, outCh, gain), origin, edit);
}

void Engine::restoreSend(Row row, int ch, int pair, const SendState &state, int origin, qint64 edit)
{
    if (const auto changes = mixer_.restore(row, ch, pair, state))
        reportEdit(*changes, origin, edit);
}

void Engine::reportEdit(const std::vector<Change> &changes, int origin, qint64 edit)
{
    if (changes.empty())
        return;
    history_.add(changes, origin, edit, clock_.elapsed());
    report(changes, origin);
    showHistory();
}

// Not if the gesture has held or moved the control before, and it is not there now.
bool Engine::mayMoveGroups(const ParamId &id, int origin, qint64 edit) const
{
    return std::none_of(gestures_.begin(), gestures_.end(), [&](const Gesture &g) {
        return edit != 0 && g.origin == origin && g.edit == edit && g.id == id
            && mixer_.get(id) != g.value;
    });
}

// Nothing else forgets a gesture, not even adoption or a new layout: the hand may
// still be on the control, and that has moved.
void Engine::rememberGesture(const ParamId &id, double value, int origin, qint64 edit)
{
    if (edit == 0)
        return;
    std::erase_if(gestures_, [&](const Gesture &g) {
        return g.origin == origin && g.edit == edit && g.id == id;
    });
    gestures_.push_back({ origin, edit, id, value });
    if (gestures_.size() <= kMaxGestures)
        return;
    // The oldest of the origin that has the most, so that nobody pushes out what
    // another still holds.
    std::map<int, int> counts;
    for (const Gesture &g : gestures_)
        ++counts[g.origin];
    gestures_.erase(std::max_element(gestures_.begin(), gestures_.end(),
                                     [&](const Gesture &a, const Gesture &b) {
                                         return counts[a.origin] < counts[b.origin];
                                     }));
}

void Engine::showHistory()
{
    const std::pair now(canUndo(), canRedo());
    if (std::exchange(shownHistory_, now) != now)
        emit historyChanged();
}

void Engine::forgetHistory()
{
    history_.clear();
    shownHistory_ = {};
    balance_.clear();
}

std::vector<Change> Engine::store(std::vector<Change> values)
{
    // All are compared first, because the two strips of a link share its value.
    std::erase_if(values, [&](Change &change) {
        change.before = mixer_.get(change.id).value_or(change.value);
        return change.before == change.value;
    });
    for (const Change &change : values)
        mixer_.store(change.id, change.value);
    return values;
}

void Engine::undo()
{
    report(store(history_.undo()), 0);
    showHistory();
}

void Engine::redo()
{
    report(store(history_.redo()), 0);
    showHistory();
}

void Engine::setGroupMember(GroupKind kind, int group, Row row, int ch, bool member)
{
    const Channel *strip = channel(row, ch);
    if (group < 0 || group >= kGroups || !strip || (row == Row::Output && kind != GroupKind::Fader))
        return;
    bool changed = groups_.set(kind, group, channelKey(row, *strip), member);
    if (mixer_.get({ Kind::Link, row, ch }) == 1.0)
        changed |= groups_.set(kind, group, channelKey(row, *channel(row, ch ^ 1)), member);
    if (!changed)
        return;
    groupsHere_ = groups_.in(mixer_.layout());
    if (kind == GroupKind::Mute) {
        mixer_.setMuteGroups(groupsHere_.members[size_t(kind)]);
        flushTimer_.start(0); // it may be muted now, or no longer
    }
    scheduleSave();
    emit groupsChanged();
}

std::array<SnapshotInfo, Snapshots::kSlots> Engine::snapshots() const
{
    return snapshots_.infos(speedKey(speed_));
}

bool Engine::storeSnapshot(int slot)
{
    if (!haveMix_ || !snapshots_.store(slot, speedKey(speed_), toJson(mixer_, isMixControl)))
        return false;
    scheduleSave();
    emit snapshotsChanged();
    return true;
}

bool Engine::recallSnapshot(int slot)
{
    const std::optional<QJsonObject> mix = snapshots_.mix(slot, speedKey(speed_));
    if (!haveMix_ || !mix)
        return false;
    Mixer wanted(mixer_.layout());
    restore(wanted, *mix);
    keepSpeakerB(wanted, mixer_);
    std::vector<Change> values = wanted.all();
    std::erase_if(values, [](const Change &change) { return !isMixControl(change.id.kind); });

    snapshots_.setActive(-1); // else it would count as modified
    // The number is its own, so that it does not join the step of another recall.
    reportEdit(store(std::move(values)), 0, --recalls_);
    snapshots_.setActive(slot);
    emit snapshotsChanged();
    return true;
}

void Engine::renameSnapshot(int slot, const QString &name)
{
    if (!snapshots_.rename(slot, name))
        return;
    scheduleSave();
    emit snapshotsChanged();
}

void Engine::clearSnapshot(int slot)
{
    if (!snapshots_.clear(slot))
        return;
    scheduleSave();
    emit snapshotsChanged();
}

void Engine::report(const std::vector<Change> &changes, int origin)
{
    if (changes.empty())
        return;
    flushTimer_.start(0);
    const bool mixChanged =
        std::any_of(changes.begin(), changes.end(),
                    [](const Change &change) { return isMixControl(change.id.kind); });
    if (mixChanged)
        onlySilence_ = keepsSavedMix_ = false;
    if (std::any_of(changes.begin(), changes.end(),
                    [](const Change &change) { return isSwitch(change.id.kind); }))
        keepsSavedMix_ = false;
    // The card's gains are not made with what the user sets now.
    if (sync_ == Sync::AdoptKeeping
        && std::any_of(changes.begin(), changes.end(),
                       [](const Change &change) {
                           return isSwitch(change.id.kind) || change.id.kind == Kind::DimLevel
                               || change.id.kind == Kind::OutputLevel;
                       }))
        sync_ = Sync::Adopt;
    const bool saveMix = savesMix();
    bool save = false;
    for (const Change &change : changes) {
        save |= isShared(change.id.kind) || (saveMix && change.id.kind != Kind::Talkback);
        if (!isSwitch(change.id.kind))
            continue;
        for (auto speed = speeds_.begin(); speed != speeds_.end(); ++speed) {
            QJsonObject mix = speed->toObject();
            if (change.value != 0.0)
                mix[pathOf(change.id)] = change.value;
            else
                mix.remove(pathOf(change.id));
            *speed = mix;
            save = true;
        }
    }
    if (save)
        scheduleSave();
    emit changed(changes, origin);
    if (mixChanged && snapshots_.setModified())
        emit snapshotsChanged();
}

Roles Engine::rolesHere() const
{
    return rolesIn(mixer_.layout(), roles_, noSpeakerB_);
}

void Engine::setRole(int pair, Role role)
{
    if (pair < 0 || size_t(pair) >= mixer_.layout().pairs.size())
        return;
    const Roles &here = mixer_.roles();
    Role present = pair == here.main ? Role::Main : pair == here.speakerB ? Role::SpeakerB : Role::None;
    for (size_t i = 0; i < here.phones.size(); ++i)
        if (pair == here.phones[i])
            present = Role(size_t(Role::Phones1) + i);
    if (role == present)
        return;

    const QString key = channelKey(Row::Output, *channel(Row::Output, 2 * pair));
    QJsonObject roles = roles_;
    for (const char *name : kRoleNames)
        if (roles.value(QLatin1String(name)).toString() == key)
            roles.remove(QLatin1String(name));
    if (role != Role::None)
        roles[QLatin1String(kRoleNames[size_t(role)])] = key;
    changeRoles(roles, role == Role::SpeakerB);
}

void Engine::setTalkInput(int input)
{
    const Channel *strip = channel(Row::Input, input);
    if (input == mixer_.roles().talkInput || (input >= 0 && !strip))
        return;
    QJsonObject roles = roles_;
    if (strip)
        roles[kTalkInput] = channelKey(Row::Input, *strip);
    else
        roles.remove(kTalkInput);
    changeRoles(roles, false);
}

void Engine::changeRoles(const QJsonObject &roles, bool setsSpeakerB)
{
    const Roles before = mixer_.roles();
    const QJsonObject speedsBefore = speeds_;
    // What adoption did to the role is out of date once the user decides.
    if (setsSpeakerB || roles.value(kSpeakerBRole) != roles_.value(kSpeakerBRole)) {
        noSpeakerB_ = false;
        for (auto speed = speeds_.begin(); speed != speeds_.end(); ++speed) {
            QJsonObject mix = speed->toObject();
            mix.remove(kNoSpeakerB);
            *speed = mix;
        }
    }
    if (sync_ == Sync::AdoptKeeping)
        sync_ = Sync::Adopt; // as in report
    const QJsonObject rolesBefore = std::exchange(roles_, roles);
    mixer_.setRoles(rolesHere());

    for (Speed speed : { Speed::Single, Speed::Double, Speed::Quad }) {
        const std::optional<Layout> layout = layoutFor(card_.type(), speed, expansion_, card_.driver());
        QJsonObject mix = speeds_.value(speedKey(speed)).toObject();
        if (!layout || mix.isEmpty())
            continue;
        Mixer saved(*layout);
        restore(saved, mix);
        saved.set({ Kind::DimLevel }, *mixer_.get({ Kind::DimLevel }));
        const auto rolesWith = [&](const QJsonObject &named, const QJsonObject &speeds) {
            return rolesIn(*layout, named, speeds[speedKey(speed)][kNoSpeakerB].toDouble() != 0.0);
        };
        const Roles then = rolesWith(rolesBefore, speedsBefore), now = rolesWith(roles_, speeds_);
        const auto isOn = [&](Kind kind) { return mix[pathOf({ kind })].toDouble() >= 0.5; };
        std::vector<Change> levels = levelsWithoutMonitor(saved, then, now, isOn(Kind::Dim), isOn(Kind::SpeakerB));
        for (const Change &level : levels)
            saved.set(level.id, level.value);
        for (const Change &level : levelsForSpeakerB(saved, then, now))
            levels.push_back(level);
        for (const Change &level : levels)
            mix[pathOf(level.id)] = level.value;
        if (!levels.empty())
            speeds_[speedKey(speed)] = mix;
    }
    const bool dimmed = mixer_.get({ Kind::Dim }) == 1.0 || talks();
    std::vector<Change> levels = store(
        levelsWithoutMonitor(mixer_, before, mixer_.roles(), dimmed, mixer_.get({ Kind::SpeakerB }) == 1.0));
    for (const Change &level : store(levelsForSpeakerB(mixer_, before, mixer_.roles())))
        levels.push_back(level);
    if (!levels.empty()) { // undo would bring the old levels back
        history_.clear();
        balance_.clear();
        report(levels, 0);
        showHistory();
    }
    flushTimer_.start(0);
    scheduleSave();
    emit rolesChanged();
}

const Channel *Engine::channel(Row row, int ch) const
{
    const Layout &layout = mixer_.layout();
    const std::vector<Channel> &channels = row == Row::Input ? layout.inputs
        : row == Row::Playback                               ? layout.playbacks
                                                             : layout.outputs;
    return ch >= 0 && size_t(ch) < channels.size() ? &channels[size_t(ch)] : nullptr;
}

QString Engine::name(Row row, int ch) const
{
    const Channel *strip = channel(row, ch);
    if (!strip)
        return {};
    return names_[channelKey(row, *strip)].toString(QString::fromStdString(strip->name));
}

void Engine::setName(Row row, int ch, const QString &name, int origin)
{
    const Channel *strip = channel(row, ch);
    if (!strip)
        return;
    const QString key = channelKey(row, *strip);
    const QString cleaned = cleanName(name);
    if (cleaned == names_.value(key).toString()) // empty if it has none
        return;
    if (cleaned.isEmpty())
        names_.remove(key);
    else
        names_[key] = cleaned;
    scheduleSave();
    emit nameChanged(row, ch, this->name(row, ch), origin);
}

// If another mixer has changed something, what we would send could be louder than
// what the card plays.
bool Engine::knowsTheCard() const
{
    return cardPresent_ && sync_ == Sync::Done && !otherMixerRuns_ && !unchecked_
        && !changed_.contains(speed_);
}

QStringList Engine::warnings() const
{
    QStringList texts;
    for (const auto &[warning, text] : warnings_)
        texts.append(text);
    return texts;
}

void Engine::setWarning(Warning warning, const QString &text)
{
    const auto it = warnings_.find(warning);
    if (text == (it == warnings_.end() ? QString() : it->second))
        return;
    if (text.isEmpty())
        warnings_.erase(it);
    else
        warnings_[warning] = text;
    emit statusChanged();
}

void Engine::onLost()
{
    cardPresent_ = false;
    // A card that comes back has lost its gains. Whatever was going on, the mix
    // we have is then the right one.
    sync_ = haveMix_ ? Sync::Restore : Sync::Adopt;
    retryTimer_.stop();
    // So are those of the other mixer.
    unchecked_ = false;
    changed_.clear();
    rest_.clear();
    talkGains_.clear();
    talkTimer_.stop();
    showChangedLevels();
    setWarning(Warning::Read, {});
    setWarning(Warning::Write, {});
    emit statusChanged();
}

void Engine::onFound()
{
    cardPresent_ = true;
    if (card_.speed() != speed_ || card_.expansion() != expansion_) {
        changeSpeed(true);
    } else {
        if (haveMix_)
            sync_ = Sync::Restore;
        if (syncWithCard())
            emit reset();
    }
    emit statusChanged();
}

void Engine::onSpeedChanged()
{
    if (card_.speed() != speed_)
        changeSpeed(false);
}

void Engine::onRetry()
{
    if (sync_ == Sync::AdoptKeeping && (lookForOtherMixer() || unchecked_))
        sync_ = Sync::Adopt;
    if (sync_ == Sync::Done)
        flush();
    else if (syncWithCard())
        emit reset();
}

void Engine::changeSpeed(bool gainsLost)
{
    // Too late to compare: the other mixer may have changed something.
    const bool perhapsChanged = !lookForOtherMixer() && unchecked_;
    if (perhapsChanged && haveMix_ && !gainsLost)
        changed_.insert(speed_);
    const bool mayRestore = gainsLost || (!perhapsChanged && changed_.empty());
    const bool hadMix = haveMix_ && !onlySilence_;
    if (hadMix) {
        keepsSavedMix_ = false;
        speeds_ = speedsToSave();
        scheduleSave();
    }
    bool keepSwitches = false;
    if (!mayRestore || !hasSavedMix()) {
        mixer_.set({ Kind::Talkback }, 0.0);
        if (knowsTheCard())
            flush();
        // Unless something could not be written
        keepSwitches = knowsTheCard() && writer_.holds(mixer_.gains());
        closeTalk(true);
    }
    if (dirty_ && (hadMix || !mayRestore))
        save();
    if (!mayRestore)
        keepPrevious_ = true; // the mix that is not restored now
    // What is silenced must be in the file, or it could be lost.
    enterSpeed(mayRestore, mayRestore && hadMix && !dirty_ && !otherMixerRuns_, keepSwitches);
    closeTalk(false); // Talk may go on, but not where this layout has no controls
}

double Engine::lastOutputLevel(const Mixer &previous, const std::string &id) const
{
    const auto find = [&](const Layout &layout) -> std::optional<ParamId> {
        for (size_t ch = 0; ch < layout.outputs.size(); ++ch)
            if (layout.outputs[ch].id == id)
                return ParamId{ Kind::OutputLevel, Row::Output, int(ch) };
        return std::nullopt;
    };
    if (const auto here = find(previous.layout()))
        return *previous.get(*here);
    double lowest = 1.0; // if the speeds do not agree
    for (Speed speed : { Speed::Single, Speed::Double, Speed::Quad }) {
        const QJsonValue mix = speeds_.value(speedKey(speed));
        const std::optional<Layout> layout = layoutFor(card_.type(), speed, expansion_, card_.driver());
        const auto there = layout && mix.isObject() ? find(*layout) : std::nullopt;
        if (!there)
            continue;
        const double level = limited(there->kind, mix[pathOf(*there)].toDouble(1.0));
        if (speed == speed_)
            return level;
        lowest = std::min(lowest, level);
    }
    return lowest;
}

bool Engine::hasSavedMix() const
{
    return layoutFor(card_.type(), card_.speed(), card_.expansion(), card_.driver())
        && speeds_.value(speedKey(card_.speed())).isObject();
}

// Makes the mixer for the card's present speed, with its saved mix if there is
// one and it may be restored. Only then can the rest be silenced.
void Engine::enterSpeed(bool mayRestore, bool silenceRest, bool keepSwitches)
{
    speed_ = card_.speed();
    expansion_ = card_.expansion();
    const std::optional<Layout> layout = layoutFor(card_.type(), speed_, expansion_, card_.driver());

    const Mixer previous = std::exchange(mixer_, Mixer(layout.value_or(Layout{})));
    for (const Change &control : previous.all())
        if (!isMixControl(control.id.kind))
            mixer_.set(control.id, control.value);
    haveMix_ = mayRestore && hasSavedMix();
    sync_ = haveMix_ ? Sync::Restore : keepSwitches ? Sync::AdoptKeeping : Sync::Adopt;
    if (!keepSwitches)
        noSpeakerB_ = false;
    if (haveMix_) {
        const QJsonObject mix = speeds_.value(speedKey(speed_)).toObject();
        restore(mixer_, mix);
        for (const ParamId &id : kSwitches)
            mixer_.set(id, mix[pathOf(id)].toDouble());
        noSpeakerB_ = mix[kNoSpeakerB].toDouble() != 0.0;
    }
    mixer_.setRoles(rolesHere());
    groupsHere_ = groups_.in(mixer_.layout());
    mixer_.setMuteGroups(groupsHere_.members[size_t(GroupKind::Mute)]);
    forgetHistory();
    snapshots_.setActive(-1); // the new mix does not come from it
    if (!haveMix_) { // the card's gains are made with these
        const std::vector<Channel> outputs = mixer_.layout().outputs;
        for (size_t ch = 0; ch < outputs.size(); ++ch)
            mixer_.set({ Kind::OutputLevel, Row::Output, int(ch) }, lastOutputLevel(previous, outputs[ch].id));
        mixer_.takeSends(previous);
    }
    onlySilence_ = keepsSavedMix_ = false;
    rest_ = haveMix_ && silenceRest ? crosspointsOutside(card_.type(), mixer_) : std::vector<GainWrite>();

    retryTimer_.stop();
    setWarning(Warning::Read, {});
    setWarning(Warning::Write, {});
    setWarning(Warning::Layout,
               layout ? QString()
                      : QStringLiteral("The mixer does not support this card at its current "
                                       "sample rate."));
    showChangedLevels();
    syncWithCard();
    emit reset();
}

std::optional<Engine::CardGains> Engine::readGains(Sync how)
{
    if (!cardPresent_ || mixer_.layout().pairs.empty())
        return std::nullopt;
    CardGains card{ {}, mixer_ };
    bool complete = true;
    const auto read = [&](int src, int dst) {
        const std::optional<int> value = complete ? card_.readGain(src, dst) : std::nullopt;
        complete = value.has_value();
        int gain = value.value_or(0);
        // A microphone that could not be closed yet is no part of a mix.
        if (sync_ != Sync::Done && how != Sync::Restore)
            for (const GainWrite &g : talkGains_)
                if (g.src == src && g.dst == dst)
                    gain = std::min(gain, g.value);
        card.values.push_back({ src, dst, gain });
        return gain;
    };
    // A saved mix is compared with what the card plays, not with what its output
    // levels would make of that: else an output that is off would seem to be off at
    // the card too, and would never be written.
    if (how == Sync::Restore)
        card.mixer.adopt(read);
    else if (how == Sync::AdoptKeeping)
        card.mixer.adoptKeepingSwitches(read);
    else
        card.mixer.adoptKeepingOutputs(read);
    return complete ? std::optional(std::move(card)) : std::nullopt;
}

std::optional<std::vector<GainWrite>> Engine::readRest()
{
    std::vector<GainWrite> atCard = rest_;
    for (GainWrite &g : atCard) {
        const std::optional<int> value = card_.readGain(g.src, g.dst);
        if (!value)
            return std::nullopt;
        g.value = *value;
    }
    return atCard;
}

// Until every gain could be read, nothing is adopted and nothing written.
bool Engine::syncWithCard()
{
    if (!cardPresent_ || mixer_.layout().pairs.empty())
        return false;
    const bool adopt = sync_ != Sync::Restore;
    std::optional<CardGains> card = readGains(sync_);
    seededBy_ = sync_;
    const std::optional<std::vector<GainWrite>> rest = readRest();
    if (!card || !rest) {
        retryTimer_.start(kRetryMs);
        setWarning(Warning::Read, QStringLiteral("The card's gains cannot be read, so nothing "
                                                 "is sent to it. Retrying."));
        return false;
    }

    // Seeding with the gains as the model sees them, not as read, keeps those it
    // cannot hold from being rewritten before the user changes them.
    const std::vector<GainWrite> &atCard = card->values;
    const std::vector<GainWrite> seen = card->mixer.gains();
    std::vector<GainWrite> known = seen;
    known.insert(known.end(), rest->begin(), rest->end());
    writer_.seed(known);
    // Both lists hold each send's left and right side next to each other, in the
    // same order.
    const auto differs = [&](size_t i) { return std::abs(seen[i].value - atCard[i].value) > 1; };
    for (size_t i = 0; i + 1 < seen.size(); i += 2)
        if (differs(i) || differs(i + 1))
            writer_.tie(seen[i].src, seen[i].dst, seen[i + 1].dst);
    // Some versions of snd-hdspe say 0 for a gain that they do not know, because nobody
    // has set it since they were loaded. So that 0 is true, it is written once.
    const bool writesZeros = card_.driver() == CardDriver::SndHdspe && !otherMixerRuns_;
    if (writesZeros)
        for (const std::vector<GainWrite> *gains : { &atCard, &*rest })
            for (const GainWrite &g : *gains)
                if (g.value == 0 && !writer_.isTied(g.src, g.dst))
                    writer_.forget(g.src, g.dst);
    sync_ = Sync::Done;
    if (adopt) {
        noSpeakerB_ |= card->mixer.roles().speakerB != mixer_.roles().speakerB;
        mixer_ = std::move(card->mixer);
        forgetHistory();
        // After a reboot the card is silent, so this must be in the file by then.
        // But silence is no mix worth keeping, and a saved one is not replaced.
        const bool isFirst = !speeds_.contains(speedKey(speed_));
        onlySilence_ = isFirst
            && std::all_of(atCard.begin(), atCard.end(), [](const GainWrite &g) { return g.value == 0; });
        keepsSavedMix_ = !isFirst;
        if (isFirst && !onlySilence_)
            scheduleSave();
        haveMix_ = true;
        for (const GainWrite &g : talkGains_) { // still open: they were adopted as closed
            writer_.forget(g.src, g.dst);
            flushTimer_.start(0);
        }
        if (writesZeros)
            flushTimer_.start(0);
    } else {
        flushTimer_.start(0);
    }
    unchecked_ = otherMixerRuns_;
    changed_.erase(speed_);
    showChangedLevels();
    setWarning(Warning::Read, {});
    return adopt;
}

// Behind an output that is off, the card may play what the mixer cannot show. A strip
// that is muted or off has to silence that as well, although its gain was 0 already.
void Engine::silenceTied()
{
    const Layout &layout = mixer_.layout();
    for (Row row : { Row::Input, Row::Playback }) {
        const std::vector<Channel> &strips = row == Row::Input ? layout.inputs : layout.playbacks;
        const int offset = row == Row::Input ? 0 : layout.playbackOffset;
        for (int ch = 0; ch < int(strips.size()); ++ch) {
            const int src = offset + strips[size_t(ch)].hw;
            for (int pair = 0; pair < int(layout.pairs.size()); ++pair) {
                const int dst = layout.pairs[size_t(pair)].hwLeft;
                if (writer_.isTied(src, dst)
                    && (!mixer_.audible(row, ch) || mixer_.get({ Kind::SendLevel, row, ch, pair }) == 0.0))
                    writer_.forget(src, dst);
            }
        }
    }
}

std::map<std::pair<int, int>, int> Engine::gainsWithoutTalk() const
{
    Mixer quiet = mixer_;
    quiet.set({ Kind::Talkback }, 0.0);
    std::map<std::pair<int, int>, int> gains;
    for (const GainWrite &g : quiet.gains())
        gains[{ g.src, g.dst }] = g.value;
    return gains;
}

// Before a flush, because a write that seems to fail may have worked.
void Engine::noteTalk()
{
    const bool talks = mixer_.get({ Kind::Talkback }) == 1.0;
    if (!talks && talkGains_.empty())
        return;
    const auto quiet = gainsWithoutTalk();
    for (GainWrite &g : talkGains_)
        if (const auto here = quiet.find({ g.src, g.dst }); here != quiet.end())
            g.value = here->second;
    if (!talks)
        return;
    for (const GainWrite &g : mixer_.gains()) {
        const int without = quiet.at({ g.src, g.dst });
        // Of Main, Talk only makes gains smaller.
        if (g.value > without
            && std::none_of(talkGains_.begin(), talkGains_.end(),
                            [&](const GainWrite &t) { return t.src == g.src && t.dst == g.dst; }))
            talkGains_.push_back({ g.src, g.dst, without });
    }
}

// After a flush: those that the card is known to have without Talk
void Engine::forgetClosedTalk()
{
    if (talkGains_.empty())
        return;
    const auto quiet = gainsWithoutTalk();
    std::erase_if(talkGains_, [&](const GainWrite &g) {
        return quiet.contains({ g.src, g.dst }) && writer_.holds({ g });
    });
}

void Engine::closeTalk(bool all)
{
    talkTimer_.stop();
    if (talkGains_.empty() || !cardPresent_)
        return;
    // Where the layout has them, flush closes them, or Talk is still on.
    const bool talks = mixer_.get({ Kind::Talkback }) == 1.0;
    const bool flushes = !all && (sync_ == Sync::Done || (sync_ == Sync::Restore && talks));
    const auto here = flushes ? gainsWithoutTalk() : std::map<std::pair<int, int>, int>();
    bool left = false;
    std::erase_if(talkGains_, [&](const GainWrite &g) {
        if (here.contains({ g.src, g.dst }))
            return false;
        const std::optional<int> value = card_.readGain(g.src, g.dst);
        const bool closed = value && (*value <= g.value || card_.writeGain(g.src, g.dst, g.value));
        left |= !closed;
        return closed;
    });
    if (left)
        talkTimer_.start(kRetryMs);
}

void Engine::flush()
{
    if (cardPresent_ && sync_ != Sync::Done)
        closeTalk(false); // that does not wait until all gains can be read
    if (!cardPresent_ || sync_ != Sync::Done)
        return;
    if (!rest_.empty())
        lookForOtherMixer(); // forgets them if it has started meanwhile
    std::vector<GainWrite> wanted = rest_; // first, so that it never gets louder
    const std::vector<GainWrite> gains = mixer_.gains();
    wanted.insert(wanted.end(), gains.begin(), gains.end());
    silenceTied();
    noteTalk();
    writer_.flush(wanted);
    forgetClosedTalk();
    if (writer_.holds(wanted)) {
        rest_.clear();
        retryTimer_.stop();
        setWarning(Warning::Write, {});
    } else {
        retryTimer_.start(kRetryMs);
        setWarning(Warning::Write,
                   QStringLiteral("The card does not accept changes. Retrying."));
    }
}

void Engine::scheduleSave()
{
    dirty_ = true;
    if (!saveTimer_.isActive())
        firstUnsaved_.start();
    const qint64 left = kMaxSaveDelayMs - firstUnsaved_.elapsed();
    saveTimer_.start(int(std::clamp<qint64>(left, 0, kSaveDelayMs)));
}

// If this fails, the next change or the end of the program tries again.
void Engine::save()
{
    const QString identity = card_.identity();
    if (keepPrevious_ && store_.keepPrevious(identity))
        keepPrevious_ = false;
    QJsonObject state{ { QStringLiteral("names"), names_ },
                       { QStringLiteral("speeds"), speedsToSave() } };
    if (!roles_.isEmpty())
        state[QLatin1String("roles")] = roles_;
    if (const QJsonObject monitor = toJson(mixer_, isShared); !monitor.isEmpty())
        state[QLatin1String("monitor")] = monitor;
    if (const QJsonObject groups = groups_.toJson(); !groups.isEmpty())
        state[QLatin1String("groups")] = groups;
    if (const QJsonArray snapshots = snapshots_.toJson(); !snapshots.isEmpty())
        state[QLatin1String("snapshots")] = snapshots;
    const bool saved = !keepPrevious_ && store_.save(identity, state);
    dirty_ = !saved;
    setWarning(Warning::Save, saved ? QString() : QStringLiteral("The mix could not be saved."));
}

// What is not known, or not loaded, stays as it was in the file.
QJsonObject Engine::speedsToSave() const
{
    QJsonObject speeds = speeds_;
    if (savesMix()) {
        QJsonObject mix = toJson(mixer_, isMixControl);
        const QJsonObject switches = toJson(mixer_, isSwitch);
        for (auto it = switches.begin(); it != switches.end(); ++it)
            mix[it.key()] = *it;
        if (noSpeakerB_)
            mix[kNoSpeakerB] = 1;
        speeds[speedKey(speed_)] = mix;
    }
    return speeds;
}

} // namespace hdsp
