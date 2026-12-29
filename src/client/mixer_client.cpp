// SPDX-License-Identifier: GPL-2.0-or-later
#include "client/mixer_client.h"

#include "client/control_names.h"
#include "core/control_value.h"

#include <QJsonObject>

#include <algorithm>
#include <array>
#include <cmath>
#include <type_traits>

namespace hdsp {
namespace {

constexpr int kReconnectMs = 500;
constexpr int kErrorMs = 10000; // long enough to read it
constexpr ParamId kTalkback{ Kind::Talkback };
constexpr std::array kRows{ Row::Input, Row::Playback, Row::Output };

// Both strips' links are one control.
ParamId keyOf(ParamId id)
{
    if (id.kind == Kind::Link)
        id.ch &= ~1;
    return id;
}

bool isSend(Kind kind)
{
    return kind == Kind::SendLevel || kind == Kind::SendPan;
}

// --- Requests

// Those that change controls or names. The others depend on all that was there
// before them, or tell the service to change much at once.
bool isEdit(const Request &request)
{
    return std::holds_alternative<SetParam>(request) || std::holds_alternative<SetCell>(request)
        || std::holds_alternative<RestoreSend>(request)
        || std::holds_alternative<ChannelName>(request);
}

bool isGroupSwitch(const Request &request)
{
    const auto *set = std::get_if<SetParam>(&request);
    return set && (set->id.kind == Kind::FaderGroup || set->id.kind == Kind::MuteGroup
                   || set->id.kind == Kind::SoloGroup);
}

// Whether the later of two requests makes up for the earlier one. Two undos are
// two steps, and what a snapshot or a role is told depends on what came before.
bool sameTarget(const Request &a, const Request &b)
{
    if (a.index() != b.index())
        return false;
    if (const auto *x = std::get_if<SetParam>(&a))
        return x->id == std::get<SetParam>(b).id;
    if (const auto *x = std::get_if<SetCell>(&a)) {
        const SetCell &y = std::get<SetCell>(b);
        return x->row == y.row && x->ch == y.ch && x->outCh == y.outCh;
    }
    if (const auto *x = std::get_if<RestoreSend>(&a)) {
        const RestoreSend &y = std::get<RestoreSend>(b);
        return x->row == y.row && x->ch == y.ch && x->pair == y.pair
            && x->state.partnerPan.has_value() == y.state.partnerPan.has_value();
    }
    if (const auto *x = std::get_if<ChannelName>(&a)) {
        const ChannelName &y = std::get<ChannelName>(b);
        return x->row == y.row && x->ch == y.ch;
    }
    return false;
}

// Linking changes the partner's levels, and unlinking does not undo that.
bool canReplace(const Request &request)
{
    const auto *set = std::get_if<SetParam>(&request);
    return !set || set->id.kind != Kind::Link;
}

// Level and pan at once, unlike a set
bool isWholeSend(const Request &request)
{
    return std::holds_alternative<SetCell>(request) || std::holds_alternative<RestoreSend>(request);
}

// Whatever links there are by now
bool hasBothStrips(const Request &request)
{
    const auto *restore = std::get_if<RestoreSend>(&request);
    return restore && restore->state.partnerPan;
}

// The strip and pair that a request is about; for a cell, its send.
std::optional<ParamId> stripControl(const Request &request)
{
    if (const auto *cell = std::get_if<SetCell>(&request))
        return ParamId{ Kind::SendLevel, cell->row, cell->ch, cell->outCh / 2 };
    if (const auto *restore = std::get_if<RestoreSend>(&request))
        return ParamId{ Kind::SendLevel, restore->row, restore->ch, restore->pair };
    const auto *set = std::get_if<SetParam>(&request);
    if (!set || !isStripControl(set->id.kind))
        return std::nullopt;
    return set->id;
}

// Names a strip, the same at every speed
QString stripKey(Row row, const Channel &channel)
{
    const QString kind = row == Row::Input ? QStringLiteral("input/")
        : row == Row::Playback             ? QStringLiteral("playback/")
                                           : QStringLiteral("output/");
    return kind + QString::fromStdString(channel.id);
}

const std::vector<Channel> &channelsOf(const Layout &layout, Row row)
{
    return row == Row::Input ? layout.inputs : row == Row::Playback ? layout.playbacks : layout.outputs;
}

} // namespace

// --- Connection

MixerClient::MixerClient(const QString &socketPath, QObject *parent)
    : QObject(parent), socketPath_(socketPath),
      midi_({ .name = [this](const Target &target) { return nameOf(target); },
              .keyName = [this](const QString &key) { return nameOf(key); },
              .position = [this](const ParamId &id) {
                  return positionOf(id, mixer_.get(id).value_or(0.0));
              } })
{
    connect(&snapshots_, &SnapshotModel::dataChanged, this, [this] { midi_.namesChanged(); });
    connect(&socket_, &QLocalSocket::connected, this, &MixerClient::onConnected);
    connect(&socket_, &QLocalSocket::disconnected, this, &MixerClient::onDisconnected);
    connect(&socket_, &QLocalSocket::errorOccurred, this, &MixerClient::onNotConnected);
    connect(&socket_, &QLocalSocket::readyRead, this, &MixerClient::onReadyRead);
    reconnectTimer_.setInterval(kReconnectMs);
    connect(&reconnectTimer_, &QTimer::timeout, this, &MixerClient::tryToConnect);
    // A timer, unlike a queued call, fires only once per event loop pass.
    sendTimer_.setSingleShot(true);
    connect(&sendTimer_, &QTimer::timeout, this, &MixerClient::sendPending);
    errorTimer_.setSingleShot(true);
    errorTimer_.setInterval(kErrorMs);
    connect(&errorTimer_, &QTimer::timeout, this, [this] { setLastError({}); });
    connect(&osc_, &OscModel::wanted, this, [this](const Request &request) {
        if (!connected_)
            return;
        const qint64 n = enqueue(request);
        if (std::holds_alternative<SetOsc>(request))
            oscNumber_ = n;
    });
    connect(&cardModel_, &CardModel::wanted, this, [this](const Request &request) {
        if (connected_)
            enqueue(request);
    });
    reconnectTimer_.start();
    tryToConnect();
}

MixerClient::~MixerClient()
{
    socket_.disconnect(this); // it disconnects while we are half destroyed
}

void MixerClient::tryToConnect()
{
    socket_.abort(); // it may still be waiting for a busy service
    socket_.connectToServer(socketPath_); // does not block
}

void MixerClient::tryNow()
{
    if (socket_.state() == QLocalSocket::UnconnectedState)
        tryToConnect();
}

// There is none, or it went away. Only in the first case are we not disconnected.
void MixerClient::onNotConnected()
{
    const QLocalSocket::LocalSocketError error = socket_.error();
    if (error != QLocalSocket::ServerNotFoundError && error != QLocalSocket::ConnectionRefusedError)
        return;
    reached_ = false;
    setLastError({}); // whoever said that is gone
}

void MixerClient::onConnected()
{
    reached_ = true;
    reconnectTimer_.stop();
    send(Hello{});
}

void MixerClient::onDisconnected()
{
    reader_ = {};
    sendTimer_.stop();
    pending_.clear(); // must not be sent to the next service
    lastNumber_ = oscNumber_ = 0;
    edits_.clear();
    moved_.clear();
    interruptEdits();
    nameEdits_.clear();
    midi_.forgetLearning();
    reconnectTimer_.start();
    meters_.clear();
    const bool wasConnected = std::exchange(connected_, false);
    // The service ends it, too, and does not start it again by itself.
    mixer_.store(kTalkback, 0.0);
    confirmed_.store(kTalkback, 0.0);
    updateSwitches();
    if (wasConnected)
        emit connectedChanged();
}

void MixerClient::onReadyRead()
{
    reader_.append(socket_.readAll());
    bool ok = true;
    while (ok) {
        const std::optional<Frame> frame = reader_.next();
        if (!frame)
            break;
        ok = handle(*frame);
    }
    if (ok && !reader_.failed())
        return;
    // Going on could mean to show something wrong.
    qWarning("A message from the mixer service cannot be understood. Connecting again.");
    setLastError(tr("The mixer service sent an unrecognised message. "
                    "If the problem persists, stop the service with “%1” in a terminal, then start it "
                    "again from this window.").arg(stopCommand_));
    socket_.abort();
}

bool MixerClient::handle(const Frame &frame)
{
    if (frame.type == quint8(FrameType::Meters)) {
        acceptMeters(frame.payload);
        return true;
    }
    if (frame.type != quint8(FrameType::Json))
        return false;
    qint64 ack = 0;
    const std::optional<Event> event = parseEvent(frame.payload, &ack);
    if (!event)
        return false;
    std::visit(
        [&](const auto &message) {
            using T = std::decay_t<decltype(message)>;
            if constexpr (std::is_same_v<T, State> || std::is_same_v<T, Changed>
                          || std::is_same_v<T, ChannelName>)
                apply(message, ack);
            else if constexpr (std::is_same_v<T, SnapshotsEvent>)
                snapshots_.set(message);
            else if constexpr (std::is_same_v<T, MidiEvent> || std::is_same_v<T, MidiLearnEvent>
                               || std::is_same_v<T, MidiWaitEvent>)
                midi_.set(message);
            else if constexpr (std::is_same_v<T, CardSettingsEvent>)
                cardModel_.set(message);
            else if constexpr (std::is_same_v<T, OscEvent>)
                apply(message, ack);
            else
                apply(message);
        },
        *event);
    return true;
}

// --- What the service says

void MixerClient::apply(const State &state, qint64 ack)
{
    const CardInfo &card = state.card;
    const bool sameLayout = card_ && card_->type == card.type && card_->speed == card.speed
        && card_->expansion == card.expansion;
    card_ = card;
    if (std::exchange(g_, state.g) != state.g || !sameLayout) {
        // The same path may be another channel now. What was sent for the layout
        // before, the service ignores. Except for the end of talkback: nothing may
        // keep the microphone open.
        std::erase_if(pending_, [](const Pending &pending) {
            const auto *set = std::get_if<SetParam>(&pending.request);
            return !set || set->id != kTalkback || set->value != 0.0;
        });
        const bool talks = mixer_.get(kTalkback) != 0.0;
        std::erase_if(edits_, [&](const auto &edit) { return edit.first != kTalkback || talks; });
        nameEdits_.clear();
        interruptEdits();
        midi_.forgetLearning(); // the service ends it, too
    }

    Mixer confirmed(state.layout);
    for (const Change &value : state.values)
        confirmed.store(value.id, value.value);
    confirmed.setRoles(state.roles);
    confirmed.setMuteGroups(state.groups.members[size_t(GroupKind::Mute)]);
    std::erase_if(edits_, [&](const auto &edit) {
        if (edit.second <= ack)
            return true;
        confirmed.store(edit.first, *confirmed_.get(edit.first));
        return false;
    });
    moved_.clear();
    const Mixer shown = std::exchange(mixer_, confirmed);
    confirmed_ = std::move(confirmed);
    for (const auto &[id, edit] : held_)
        mixer_.store(id, *shown.get(id));

    std::array<std::vector<QString>, kRows.size()> names;
    for (const auto &[row, channels] : { std::pair(Row::Input, &state.layout.inputs),
                                         std::pair(Row::Playback, &state.layout.playbacks),
                                         std::pair(Row::Output, &state.layout.outputs) })
        for (const Channel &channel : *channels)
            names[size_t(row)].push_back(QString::fromStdString(channel.name));
    const auto setName = [&](Row row, int ch, const QString &name) {
        const bool exists = size_t(ch) < names[size_t(row)].size();
        if (exists)
            names[size_t(row)][size_t(ch)] = name;
        return exists;
    };
    for (const ChannelName &name : state.names)
        setName(name.row, name.ch, name.name);
    std::erase_if(nameEdits_, [&](const auto &edit) {
        const auto [row, ch] = edit.first;
        return edit.second <= ack || !setName(row, ch, model(int(row))->name(ch));
    });

    const int pairs = int(state.layout.pairs.size());
    // Without pairs it is kept, for when the card is back.
    const int pair = pairs > 0 ? std::min(chosenPair_, pairs - 1) : selectedPair_;
    const bool pairChanged = std::exchange(selectedPair_, pair) != pair;

    groups_ = state.groups;
    placeStrips(sameLayout);
    givePairs();
    for (Row row : kRows) {
        StripModel *const strips = model(int(row));
        const std::vector<QString> &rowNames = names[size_t(row)];
        if (!sameLayout) {
            strips->reset(mixer_, selectedPair_, rowNames);
            strips->setGroups(groups_);
            continue;
        }
        strips->setGroups(groups_);
        strips->refresh(mixer_, selectedPair_);
        for (int ch = 0; ch < int(rowNames.size()); ++ch)
            strips->setName(ch, rowNames[size_t(ch)]);
    }
    const int sources = inputs_.rowCount() + playbacks_.rowCount();
    meters_.setCount(sources + outputs_.rowCount());
    meters_.setRmsCount(card.outputRms ? sources + outputs_.rowCount() : sources);
    updateHiddenPairs();
    if (pairChanged)
        emit selectedPairChanged();
    updatePairNames();
    updateSwitches();
    updateGroupsFilled();
    snapshots_.set(state.snapshots);
    midi_.set(state.midi);
    midi_.positionsChanged();
    apply(state.osc, ack);
    cardModel_.set(state.cardSettings);
    apply(state.history);
    emit cellsChanged();

    if (std::exchange(cardName_, card.name) != card.name)
        emit cardNameChanged();
    apply(Status{ card.present, card.type ? std::optional(card.speed) : std::nullopt,
                  state.warnings });

    if (!std::exchange(connected_, true)) {
        setLastError({});
        if (metersWanted_)
            send(SubscribeMeters{ true });
        emit connectedChanged();
    }
}

// What the user has changed since is not to go back for a moment, least of all under
// the next change.
void MixerClient::apply(const OscEvent &osc, qint64 ack)
{
    if (ack >= oscNumber_)
        osc_.set(osc);
}

void MixerClient::apply(const Changed &changed, qint64 ack)
{
    bool cells = false;
    std::vector<ParamId> links;
    for (const Change &change : changed.changes) {
        const ParamId id = keyOf(change.id);
        if (id.kind == Kind::Link)
            links.push_back(id);
        const auto edit = edits_.find(id);
        if (edit != edits_.end()) {
            if (edit->second > ack)
                continue;
            edits_.erase(edit);
        }
        confirmed_.store(id, change.value);
        // The answer to an older step of a drag must not pull the partner back.
        const auto moved = moved_.find(id);
        if (moved == moved_.end() || moved->second <= ack)
            cells |= settle(id);
    }

    cells |= settleMoved(ack, links);
    refresh(cells);
    if (!links.empty())
        midi_.namesChanged();
}

void MixerClient::apply(const ChannelName &name, qint64 ack)
{
    const auto edit = nameEdits_.find({ name.row, name.ch });
    if (edit != nameEdits_.end()) {
        if (edit->second > ack)
            return;
        nameEdits_.erase(edit);
    }
    model(int(name.row))->setName(name.ch, name.name);
    updatePairNames();
}

void MixerClient::apply(const Status &status)
{
    const QString speed = status.speed ? speedName(*status.speed) : QString();
    if (std::exchange(sampleSpeed_, speed) != speed)
        emit sampleSpeedChanged();
    if (std::exchange(warnings_, status.warnings) != status.warnings)
        emit warningsChanged();
    if (std::exchange(cardPresent_, status.cardPresent) != status.cardPresent) {
        if (!cardPresent_)
            meters_.clear(); // no more will come
        emit cardPresentChanged();
    }
}

void MixerClient::apply(const RolesEvent &event)
{
    mixer_.setRoles(event.roles);
    confirmed_.setRoles(event.roles);
    refresh(false);
}

void MixerClient::apply(const GroupsEvent &event)
{
    groups_ = event.groups;
    for (Mixer *mixer : { &mixer_, &confirmed_ })
        mixer->setMuteGroups(groups_.members[size_t(GroupKind::Mute)]);
    for (Row row : kRows)
        model(int(row))->setGroups(groups_);
    updateGroupsFilled();
    refresh(true); // others may be muted now
}

void MixerClient::apply(const HistoryEvent &history)
{
    const HistoryEvent before = std::exchange(history_, history);
    if (before.undo != history.undo)
        emit canUndoChanged();
    if (before.redo != history.redo)
        emit canRedoChanged();
}

// Whatever was refused, the service has not changed anything, or has sent a new
// state. A service of another version refuses at every attempt.
void MixerClient::apply(const Error &error)
{
    QString text = error.text;
    if (error.version && *error.version < kProtocolVersion)
        text = tr("The running mixer service is older than this window requires. Stop it with “%1” "
                  "in a terminal, then start the new service from this window.").arg(stopCommand_);
    else if (error.version && *error.version > kProtocolVersion)
        text = tr("The running mixer service is newer than this window supports. "
                  "Close this window and start the newer version of hdspmixer-ng.");
    if (text != lastError_)
        qWarning("The mixer service says: %s", qUtf8Printable(error.text));
    setLastError(text);
}

void MixerClient::setLastError(const QString &text)
{
    if (text.isEmpty())
        errorTimer_.stop();
    else
        errorTimer_.start(); // again, if it is repeated
    if (std::exchange(lastError_, text) != text)
        emit lastErrorChanged();
}

// Shows a control as confirmed, unless it is held. True if that changed a cell.
bool MixerClient::settle(const ParamId &id)
{
    moved_.erase(id);
    const std::optional<double> value = confirmed_.get(id);
    return value && !held_.contains(id) && mixer_.store(id, *value) && isSend(id.kind);
}

// What moved along with a linked strip is right only if the service moved it too,
// and it tells us if it did. Until then it stays where it is, but it goes back to
// what is confirmed where no other answer may come:
// - once the service has processed the request that moved it;
// - if somebody else changed the strips' link first, even if we have changed it
//   since. Unlinked, our edit moves nothing; linked, our linking copies nothing.
bool MixerClient::settleMoved(qint64 ack, const std::vector<ParamId> &links)
{
    std::vector<ParamId> decided;
    for (const auto &[id, n] : moved_) {
        const ParamId link = keyOf({ Kind::Link, id.row, id.ch });
        if (n <= ack || std::find(links.begin(), links.end(), link) != links.end())
            decided.push_back(id);
    }
    bool cells = false;
    for (const ParamId &id : decided)
        cells |= settle(id);
    return cells;
}

void MixerClient::refresh(bool cells)
{
    givePairs(); // a link may be new
    for (Row row : kRows)
        model(int(row))->refresh(mixer_, selectedPair_);
    updateSwitches();
    midi_.positionsChanged();
    if (cells)
        emit cellsChanged();
}

void MixerClient::setPostFader(Row row, bool on)
{
    if (std::exchange(postFader_[size_t(row)], on) != on)
        emit metersPostFaderChanged();
}

void MixerClient::acceptMeters(QByteArrayView payload)
{
    std::vector<float> gains;
    std::vector<int> metered, moved;
    for (Row row : { Row::Input, Row::Playback }) {
        const StripModel &strips = *model(int(row));
        for (int ch = 0; ch < strips.rowCount(); ++ch) {
            const QModelIndex at = strips.index(ch);
            const bool post = postFader_[size_t(row)];
            gains.push_back(!post                                         ? 1.0f
                            : at.data(StripModel::AudibleRole).toBool() ? at.data(StripModel::LevelRole).toFloat()
                                                                        : 0.0f);
            metered.push_back(post ? at.data(StripModel::PairRole).toInt() : -1);
        }
    }
    // The highest peak of one fader says nothing about another.
    if (metered.size() == metered_.size())
        for (size_t i = 0; i < metered.size(); ++i)
            if (metered[i] != metered_[i])
                moved.push_back(int(i));
    metered_ = std::move(metered);
    meters_.restart(moved);
    meters_.acceptFrame(payload, gains);
}

void MixerClient::updatePairNames()
{
    QStringList names;
    for (int ch = 0; ch + 1 < outputs_.rowCount(); ch += 2)
        names.append(pairName(int(Row::Output), ch));
    if (names != pairNames_) {
        pairNames_ = names;
        emit pairNamesChanged();
    }
    midi_.namesChanged(); // any strip may have another
}

// Copies of what mixer_ says about all but strips.
void MixerClient::updateSwitches()
{
    // Told only once all are up to date.
    std::vector<void (MixerClient::*)()> news;
    const auto update = [&](auto &shown, const auto &now, void (MixerClient::*signal)()) {
        if (shown == now)
            return;
        shown = now;
        news.push_back(signal);
    };
    const auto value = [&](Kind kind) { return mixer_.get({ kind }).value_or(0.0); };
    const auto isOn = [&](Kind kind) { return value(kind) != 0.0; };

    int mutes = 0, solos = 0;
    for (Row row : { Row::Input, Row::Playback })
        for (int ch = 0; ch < model(int(row))->rowCount(); ++ch) {
            mutes += mixer_.muted(row, ch);
            solos += mixer_.get({ Kind::Solo, row, ch }) == 1.0;
        }
    update(muteMaster_, isOn(Kind::MuteMaster), &MixerClient::muteMasterChanged);
    update(soloMaster_, isOn(Kind::SoloMaster), &MixerClient::soloMasterChanged);
    update(muteCount_, mutes, &MixerClient::muteCountChanged);
    update(soloCount_, solos, &MixerClient::soloCountChanged);

    update(monitor_.dim, isOn(Kind::Dim), &MixerClient::dimChanged);
    update(monitor_.mono, isOn(Kind::Mono), &MixerClient::monoChanged);
    update(monitor_.speakerB, isOn(Kind::SpeakerB), &MixerClient::speakerBChanged);
    update(monitor_.talkback, isOn(Kind::Talkback), &MixerClient::talkbackChanged);
    update(monitor_.dimLevel, value(Kind::DimLevel), &MixerClient::dimLevelChanged);
    update(monitor_.talkbackLevel, value(Kind::TalkbackLevel), &MixerClient::talkbackLevelChanged);
    update(roles_, mixer_.roles(), &MixerClient::rolesChanged);
    QList<bool> groups;
    for (Kind kind : { Kind::FaderGroup, Kind::MuteGroup, Kind::SoloGroup })
        for (int group = 0; group < kGroups; ++group)
            groups.append(mixer_.get({ kind, {}, group }) != 0.0);
    update(groupSwitches_, groups, &MixerClient::groupSwitchesChanged);

    for (const auto signal : news)
        emit (this->*signal)();
}

void MixerClient::updateGroupsFilled()
{
    QList<bool> filled;
    for (const auto &groups : groups_.members)
        for (const std::set<Strip> &group : groups)
            filled.append(!group.empty());
    if (std::exchange(groupsFilled_, filled) != filled)
        emit groupsFilledChanged();
}

// --- What the user does

void MixerClient::setSelectedPair(int pair)
{
    const int pairs = int(mixer_.layout().pairs.size());
    if (pairs == 0)
        return;
    pair = std::max(pair, 0);
    const bool isNew = std::exchange(chosenPair_, pair) != pair;
    pair = std::min(pair, pairs - 1);
    if (isNew)
        emit chosenPairChanged();
    const int before = std::exchange(selectedPair_, pair);
    if (before == pair)
        return;
    previousPair_ = before;
    for (Row row : kRows)
        model(int(row))->refresh(mixer_, selectedPair_, StripModel::Report::AsOne);
    updateHiddenPairs();
    emit selectedPairChanged();
}

// Decides which pair each strip shows. One that nobody chose keeps its pair if told to,
// so that it does not move away when its fader is pulled down.
void MixerClient::placeStrips(bool keep)
{
    if (!perStrip_)
        return;
    const Layout &layout = mixer_.layout();
    const int pairs = int(layout.pairs.size());
    // Speaker B plays Main's mix: what a strip sends to B itself is not heard.
    const Roles &roles = mixer_.roles();
    const int silent = roles.main >= 0 ? roles.speakerB : -1;
    for (Row row : { Row::Input, Row::Playback }) {
        const std::vector<Channel> &channels = row == Row::Input ? layout.inputs : layout.playbacks;
        std::vector<int> &shown = stripPairs_[size_t(row)];
        const bool known = keep && shown.size() == channels.size();
        shown.resize(channels.size());
        for (int ch = 0; ch < int(channels.size()); ++ch) {
            const auto plays = [&](int pair) { return mixer_.get({ Kind::SendLevel, row, ch, pair }).value_or(0.0) > 0.0; };
            int found = -1;
            if (const auto chosen = stripOutputs_.find(stripKey(row, channels[size_t(ch)])); chosen != stripOutputs_.end())
                for (int pair = 0; pair < pairs; ++pair)
                    if (QString::fromStdString(layout.outputs[size_t(2 * pair)].id) == chosen->second)
                        found = pair;
            if (found < 0 && known)
                continue;
            int own = std::clamp(ch / 2, 0, std::max(pairs - 1, 0));
            if (own == silent)
                own = roles.main;
            if (found < 0 && !plays(own)) {
                if (silent >= 0 && plays(silent))
                    found = roles.main;
                for (int pair = pairs - 1; pair >= 0; --pair)
                    if (pair != silent && plays(pair))
                        found = pair;
            }
            shown[size_t(ch)] = found < 0 ? own : found;
        }
    }
}

// To be followed by a reset or refresh of the models.
void MixerClient::givePairs()
{
    for (Row row : { Row::Input, Row::Playback }) {
        std::vector<int> pairs;
        if (perStrip_)
            pairs = stripPairs_[size_t(row)];
        for (size_t ch = 1; ch < pairs.size(); ch += 2)
            if (mixer_.get({ Kind::Link, row, int(ch) }) == 1.0)
                pairs[ch] = pairs[ch - 1];
        model(int(row))->setPairs(std::move(pairs));
    }
}

void MixerClient::setPerStrip(bool on)
{
    if (std::exchange(perStrip_, on) == on)
        return;
    placeStrips(false);
    givePairs();
    for (Row row : kRows)
        model(int(row))->refresh(mixer_, selectedPair_, StripModel::Report::AsOne);
    emit perStripChanged();
}

void MixerClient::showPair(int row, int ch, int pair)
{
    if (!perStrip_) {
        setSelectedPair(pair);
        return;
    }
    const Layout &layout = mixer_.layout();
    if ((row != int(Row::Input) && row != int(Row::Playback)) || pair < 0 || pair >= int(layout.pairs.size()))
        return;
    const std::vector<Channel> &channels = Row(row) == Row::Input ? layout.inputs : layout.playbacks;
    std::vector<int> &shown = stripPairs_[size_t(row)];
    if (ch < 0 || ch >= int(channels.size()) || shown.size() != channels.size())
        return;
    const QString output = QString::fromStdString(layout.outputs[size_t(2 * pair)].id);
    const auto choose = [&](int strip) {
        shown[size_t(strip)] = pair;
        stripOutputs_[stripKey(Row(row), channels[size_t(strip)])] = output;
    };
    choose(ch);
    if (mixer_.get({ Kind::Link, Row(row), ch }) == 1.0)
        choose(ch ^ 1);
    givePairs();
    model(row)->refresh(mixer_, selectedPair_);
    emit stripOutputsChanged();
}

QStringList MixerClient::stripOutputs() const
{
    QStringList all;
    for (const auto &[strip, output] : stripOutputs_)
        all.append(strip + u'=' + output);
    return all;
}

void MixerClient::setStripOutputs(const QStringList &all)
{
    std::map<QString, QString> outputs;
    for (const QString &one : all) {
        const QStringList parts = one.split(u'=');
        if (parts.size() == 2 && !parts[0].isEmpty() && !parts[1].isEmpty())
            outputs[parts[0]] = parts[1];
    }
    if (std::exchange(stripOutputs_, outputs) == outputs)
        return;
    placeStrips(false);
    givePairs();
    for (Row row : kRows)
        model(int(row))->refresh(mixer_, selectedPair_, StripModel::Report::AsOne);
    emit stripOutputsChanged();
}

void MixerClient::setPairHidden(int row, int pair, bool hidden)
{
    if (!model(row) || pair < 0 || 2 * pair >= model(row)->count() || (hidden && !canHide(row, pair)))
        return;
    const QString key = stripKey(Row(row), channelsOf(mixer_.layout(), Row(row))[size_t(2 * pair)]);
    if (hidden && Row(row) == Row::Output && pair == selectedPair_) {
        const int pairs = model(row)->count() / 2;
        const auto shown = [&](int other) {
            return other >= 0 && other < pairs && other != pair && !model(row)->hiddenPairs().contains(other);
        };
        int next = previousPair_;
        for (int away = 1; !shown(next) && away < pairs; ++away)
            next = shown(pair + away) ? pair + away : pair - away;
        setSelectedPair(next);
    }
    if (hidden ? !hiddenStrips_.insert(key).second : hiddenStrips_.erase(key) == 0)
        return;
    updateHiddenPairs();
    emit hiddenStripsChanged();
}

bool MixerClient::canHide(int row, int pair) const
{
    const StripModel *const strips = model(row);
    const int pairs = strips ? (strips->count() + 1) / 2 : 0;
    return pair >= 0 && pair < pairs && !strips->hiddenPairs().contains(pair)
        && pairs - strips->hiddenPairs().size() > 1;
}

void MixerClient::setHiddenStrips(const QStringList &all)
{
    std::set<QString> strips(all.begin(), all.end());
    strips.erase(QString());
    if (std::exchange(hiddenStrips_, strips) == strips)
        return;
    updateHiddenPairs();
    emit hiddenStripsChanged();
}

void MixerClient::updateHiddenPairs()
{
    for (Row row : kRows) {
        const std::vector<Channel> &channels = channelsOf(mixer_.layout(), row);
        const int pairs = int(channels.size() + 1) / 2;
        QList<int> hidden;
        for (int pair = 0; pair < pairs; ++pair)
            if (hiddenStrips_.contains(stripKey(row, channels[size_t(2 * pair)]))
                && !(row == Row::Output && pair == selectedPair_))
                hidden.append(pair);
        // At this speed there may be no others.
        if (pairs > 0 && hidden.size() == pairs)
            hidden.removeFirst();
        model(int(row))->setHiddenPairs(hidden);
    }
}

void MixerClient::setMetersWanted(bool wanted)
{
    if (std::exchange(metersWanted_, wanted) == wanted)
        return;
    if (connected_)
        send(SubscribeMeters{ wanted });
    emit metersWantedChanged();
}

// Without strips the mixer still has its master switches, but the service
// ignores them.
bool MixerClient::canEdit() const
{
    return connected_ && !mixer_.layout().pairs.empty();
}

std::optional<ParamId> MixerClient::control(const QString &path) const
{
    const std::optional<ParamId> id = fromPath(path.toStdString());
    // Talkback can end even at a sample rate without strips.
    const bool possible = canEdit() || (connected_ && id == kTalkback);
    return id && possible && mixer_.get(*id) ? id : std::nullopt;
}

void MixerClient::set(const QString &path, double v)
{
    const std::optional<ParamId> id = control(path);
    if (id && std::isfinite(v) && !interrupted_.contains(keyOf(*id)))
        set(*id, v, editOf(*id));
}

void MixerClient::set(const ParamId &id, double v, qint64 edit)
{
    const bool wasKnown = mixer_.get(id) == confirmed_.get(id);
    const std::vector<Change> changes = mixer_.set(id, v);
    // A held link that is this way in the service already.
    const bool changesNothing =
        id.kind == Kind::Link && !wasKnown && mixer_.get(id) == confirmed_.get(id);
    // Sent even if nothing changed here: something else may be on its way to us.
    edited(enqueue(SetParam{ id, *mixer_.get(id) }, edit), { keyOf(id) }, changes);
    if (changesNothing)
        refresh(settleMoved(0, { keyOf(id) }));
    if (id.kind == Kind::Link)
        midi_.namesChanged();
}

void MixerClient::setCell(int row, int ch, int outCh, double gain)
{
    if (!canEdit() || !model(row) || outCh < 0 || !std::isfinite(gain))
        return;
    const ParamId level{ Kind::SendLevel, Row(row), ch, outCh / 2 };
    const ParamId pan{ Kind::SendPan, Row(row), ch, outCh / 2 };
    if (!mixer_.get(level) || interrupted_.contains(level))
        return;
    const std::vector<Change> changes = mixer_.setCell(Row(row), ch, outCh, gain);
    edited(enqueue(SetCell{ Row(row), ch, outCh, gain }, editOf(level)), { level, pan }, changes);
}

QVariant MixerClient::savedSend(int row, int ch, int outCh) const
{
    if (!canEdit() || !model(row) || outCh < 0)
        return {};
    const std::optional<SendState> state = mixer_.send(Row(row), ch, outCh / 2);
    return state ? QVariant::fromValue(RestoreSend{ Row(row), ch, outCh / 2, *state }) : QVariant();
}

void MixerClient::restoreSend(const QVariant &saved)
{
    if (!canEdit() || !saved.canConvert<RestoreSend>())
        return;
    const RestoreSend send = saved.value<RestoreSend>();
    const ParamId level{ Kind::SendLevel, send.row, send.ch, send.pair };
    if (interrupted_.contains(level))
        return;
    const auto changes = mixer_.restore(send.row, send.ch, send.pair, send.state);
    if (!changes)
        return; // the service would refuse it as well
    std::vector<ParamId> own;
    for (int ch : { send.ch, send.ch ^ 1 })
        if (ch == send.ch || send.state.partnerPan)
            for (Kind kind : { Kind::SendLevel, Kind::SendPan })
                own.push_back({ kind, send.row, ch, send.pair });
    // Sent even if nothing changed here, as in set.
    edited(enqueue(send, editOf(level)), own, *changes);
}

// own are the controls that request n is about; the changes include them.
void MixerClient::edited(qint64 n, const std::vector<ParamId> &own,
                         const std::vector<Change> &changes)
{
    bool cells = false;
    for (const Change &change : changes) {
        cells |= isSend(change.id.kind);
        moved_[keyOf(change.id)] = n;
    }
    for (const ParamId &id : own) {
        moved_.erase(id);
        edits_[id] = n;
        confirmed_.store(id, *mixer_.get(id));
    }
    refresh(cells);
}

void MixerClient::beginEdit(const QString &path)
{
    const std::optional<ParamId> id = control(path);
    if (id) {
        interrupted_.erase(keyOf(*id));
    } else if (const auto later = fromPath(path.toStdString()); later && *later != kTalkback) {
        // It may be possible again before the hand lets go.
        interrupted_.insert(keyOf(*later));
    }
    if (!id || *id == kTalkback || !held_.try_emplace(keyOf(*id), lastEdit_ + 1).second)
        return;
    ++lastEdit_;
    // The service has to know where the hand is before it moves. If something else,
    // such as a snapshot, moves the fader away from it, now or while this is on its
    // way, the first step of the hand does not throw the fader's group.
    if (id->kind == Kind::SendLevel || id->kind == Kind::OutputLevel)
        enqueue(Hold{ *id, *mixer_.get(*id) }, lastEdit_);
}

// A drag cannot go on in another mix: there it would be a jump.
void MixerClient::interruptEdits()
{
    for (const auto &[id, edit] : held_)
        interrupted_.insert(id);
    held_.clear();
}

qint64 MixerClient::editOf(const ParamId &id) const
{
    const auto held = held_.find(keyOf(id));
    return held == held_.end() ? 0 : held->second;
}

void MixerClient::endEdit(const QString &path)
{
    const std::optional<ParamId> id = fromPath(path.toStdString());
    if (id)
        interrupted_.erase(keyOf(*id));
    if (!id || held_.erase(keyOf(*id)) == 0)
        return;
    const ParamId key = keyOf(*id);
    if (moved_.contains(key))
        return; // the service has yet to decide
    // Our own edits are confirmed values as well, so this is the newer of both.
    const std::optional<double> shown = mixer_.get(key);
    bool cells = settle(key);
    if (key.kind == Kind::Link && mixer_.get(key) != shown)
        cells |= settleMoved(0, { key });
    refresh(cells);
}

double MixerClient::cell(int row, int ch, int outCh) const
{
    return model(row) ? mixer_.cell(Row(row), ch, outCh) : 0.0;
}

void MixerClient::rename(int row, int ch, const QString &name)
{
    StripModel *const strips = model(row);
    if (!canEdit() || !strips || ch < 0 || ch >= strips->rowCount())
        return;
    const QString cleaned = cleanName(name);
    nameEdits_[{ Row(row), ch }] = enqueue(ChannelName{ Row(row), ch, cleaned });
    strips->setName(ch, cleaned.isEmpty() ? strips->originalName(ch) : cleaned);
    updatePairNames();
}

QString MixerClient::pairName(int row, int ch) const
{
    const StripModel *const strips = model(row);
    if (!strips || ch < 0 || ch >= strips->rowCount())
        return {};
    const int first = ch & ~1;
    if (first + 1 >= strips->rowCount()) // it has no partner
        return strips->name(ch);
    return commonName(strips->name(first), strips->name(first + 1));
}

void MixerClient::renamePair(int row, int ch, const QString &name)
{
    const StripModel *const strips = model(row);
    if (!strips || ch < 0 || ch >= strips->rowCount())
        return;
    // Compared before it is shortened: "A / B" can be longer than one name.
    if (cleanName(name, int(name.size())) == pairName(row, ch))
        return;
    const QString base = cleanName(name, kMaxNameLength - 2);
    const int first = ch & ~1;
    if (first + 1 >= strips->rowCount()) {
        rename(row, ch, name);
        return;
    }
    rename(row, first, base.isEmpty() ? base : base + QLatin1String(" L"));
    rename(row, first + 1, base.isEmpty() ? base : base + QLatin1String(" R"));
}

void MixerClient::clearSolos()
{
    if (!canEdit())
        return;
    const qint64 edit = ++lastEdit_; // one for all
    for (Row row : { Row::Input, Row::Playback })
        for (int ch = 0; ch < model(int(row))->rowCount(); ++ch) {
            const ParamId solo{ Kind::Solo, row, ch };
            if (mixer_.get(solo) == 1.0)
                set(solo, 0.0, edit);
        }
}

void MixerClient::setRole(int pair, const QString &role)
{
    const std::optional<Role> wanted = roleFromName(role);
    if (canEdit() && wanted && pair >= 0 && size_t(pair) < mixer_.layout().pairs.size())
        enqueue(SetRole{ pair, *wanted });
}

void MixerClient::setTalkInput(int ch)
{
    if (canEdit() && ch >= -1 && ch < inputs_.rowCount())
        enqueue(SetTalkInput{ ch });
}

void MixerClient::setGroupMember(const QString &kind, int group, int row, int ch, bool member)
{
    const std::optional<GroupKind> wanted = groupKindFromName(kind);
    const StripModel *const strips = model(row);
    if (!canEdit() || !wanted || group < 0 || group >= kGroups || !strips || ch < 0
        || ch >= strips->rowCount() || (Row(row) == Row::Output && *wanted != GroupKind::Fader))
        return;
    enqueue(SetGroupMember{ *wanted, group, Row(row), ch, member });
}

void MixerClient::storeSnapshot(int slot)
{
    act(slot, SnapshotAction::Store);
}

void MixerClient::recallSnapshot(int slot)
{
    act(slot, SnapshotAction::Recall);
}

void MixerClient::renameSnapshot(int slot, const QString &name)
{
    act(slot, SnapshotAction::Rename, cleanName(name));
}

void MixerClient::clearSnapshot(int slot)
{
    act(slot, SnapshotAction::Clear);
}

void MixerClient::act(int slot, SnapshotAction::Do action, const QString &name)
{
    if (canEdit() && slot >= 0 && slot < kSnapshotSlots)
        enqueue(SnapshotAction{ slot, action, name });
}

void MixerClient::undo()
{
    if (canEdit())
        enqueue(Undo{});
}

void MixerClient::redo()
{
    if (canEdit())
        enqueue(Redo{});
}

// --- MIDI

void MixerClient::learn(const QString &path)
{
    const std::optional<Target> target = targetFromPath(path.toStdString());
    const auto *const id = target ? std::get_if<ParamId>(&*target) : nullptr;
    if (!target || !canEdit() || (id && !mixer_.get(*id)))
        return;
    cancelLearn();
    enqueue(MidiLearn{ *target });
}

void MixerClient::cancelLearn()
{
    if (connected_ && midi_.learnState() == QLatin1String("learning"))
        enqueue(MidiCancel{});
}

void MixerClient::editMapping(int id, const QString &option, const QString &value)
{
    const std::optional<Mapping> before = midi_.mapping(id);
    if (!connected_ || !before
        || !QStringList{ "pickup", "encoder", "button" }.contains(option))
        return;
    QJsonObject json = toJson(*before);
    json[option] = value;
    std::optional<Mapping> mapping = mappingFromJson(json);
    if (!mapping)
        return;
    mapping->id = id;
    midi_.edit(*mapping);
    enqueue(MidiEdit{ *mapping });
}

void MixerClient::removeMapping(int id)
{
    if (connected_ && midi_.mapping(id))
        enqueue(MidiRemove{ id });
}

void MixerClient::keepOnlyMapping(int id)
{
    for (int other : midi_.othersOfSource(id))
        removeMapping(other);
}

void MixerClient::setMidiFeedback(const QString &device, bool on)
{
    if (connected_ && isMidiName(device))
        enqueue(MidiFeedbackSwitch{ device, on });
}

// A linked pair has one name for both strips.
QString MixerClient::nameOf(const Target &target) const
{
    const auto *const id = std::get_if<ParamId>(&target);
    if (!id) {
        const Action action = std::get<Action>(target);
        const QString plain = controlName(target, {}, {});
        if (action.what == Action::Undo || action.what == Action::Redo)
            return plain;
        const QString name = snapshots_.data(snapshots_.index(action.slot), SnapshotModel::NameRole).toString();
        // Without one of its own it is called by its number.
        return name.isEmpty() || name == QStringLiteral("Snapshot %1").arg(action.slot + 1)
            ? plain
            : tr("%1, %2").arg(plain, name);
    }
    if (!isStripControl(id->kind))
        return controlName(target, {}, {});
    const StripModel *const strips = model(int(id->row));
    const bool both = id->kind == Kind::Link || mixer_.get({ Kind::Link, id->row, id->ch }) == 1.0;
    QString strip = both ? pairName(int(id->row), id->ch) : strips->name(id->ch);
    if (id->row == Row::Playback)
        strip = tr("Playback %1").arg(strip);
    return controlName(target, strip, pairNames_.value(id->pair));
}

QString MixerClient::nameOf(const QString &key) const
{
    std::vector<Layout> layouts;
    for (Speed speed : { Speed::Single, Speed::Double, Speed::Quad })
        if (card_ && card_->type)
            if (auto layout = layoutFor(*card_->type, speed, card_->expansion))
                layouts.push_back(std::move(*layout));
    return controlNameFromKey(key, layouts);
}

// --- Sending

// Returns the number it gets, or shares with one that it replaces.
qint64 MixerClient::enqueue(Request request, qint64 edit)
{
    for (auto it = pending_.rbegin(); it != pending_.rend(); ++it) {
        if (sameTarget(it->request, request)) {
            // Each edit is a step to undo, so none may vanish in another.
            if (!canReplace(request) || it->edit != edit)
                break;
            it->request = std::move(request);
            return it->n;
        }
        if (orderMatters(it->request, request))
            break;
    }
    pending_.push_back({ std::move(request), ++lastNumber_, edit });
    if (!sendTimer_.isActive())
        sendTimer_.start(0);
    return lastNumber_;
}

// Whether two requests with different targets could end otherwise, or be heard
// otherwise on the way, if they changed places.
bool MixerClient::orderMatters(const Request &a, const Request &b) const
{
    if (!isEdit(a) || !isEdit(b) || isGroupSwitch(a) || isGroupSwitch(b))
        return true;
    const std::optional<ParamId> x = stripControl(a), y = stripControl(b);
    if (!x || !y)
        return false;
    if (x->row != y->row || x->ch / 2 != y->ch / 2)
        return shareGroup(*x, *y);
    if (x->kind == Kind::Link || y->kind == Kind::Link)
        return true;
    // No link request lies between them, so they are linked now as they were.
    if (x->ch != y->ch && mixer_.get({ Kind::Link, x->row, x->ch }) != 1.0 && !hasBothStrips(a)
        && !hasBothStrips(b))
        return false;
    const auto isSwitch = [](Kind kind) { return kind == Kind::Mute || kind == Kind::Solo; };
    if (isSwitch(x->kind) || isSwitch(y->kind))
        return true;
    if (x->pair != y->pair)
        return false;
    return x->kind == y->kind || isWholeSend(a) || isWholeSend(b);
}

// Whether setting one can move the other, on another pair of strips. True also if
// the group is off, or if only a partner that is not linked is in it.
bool MixerClient::shareGroup(const ParamId &x, const ParamId &y) const
{
    if (x.kind != y.kind || x.pair != y.pair)
        return false;
    GroupKind kind;
    switch (x.kind) {
    case Kind::SendLevel:
    case Kind::OutputLevel: kind = GroupKind::Fader; break;
    case Kind::Solo: kind = GroupKind::Solo; break;
    default: return false;
    }
    const auto &groups = groups_.members[size_t(kind)];
    return std::any_of(groups.begin(), groups.end(), [&](const std::set<Strip> &group) {
        const auto has = [&](const ParamId &id) {
            return group.contains({ id.row, id.ch }) || group.contains({ id.row, id.ch ^ 1 });
        };
        return has(x) && has(y);
    });
}

// Sends each target at most once. The second request for one, which there is
// only if the order mattered, waits for the next pass, as does all after it.
void MixerClient::sendPending()
{
    size_t count = 0;
    const auto isSecond = [&](const Request &request) {
        return std::any_of(pending_.begin(), pending_.begin() + qsizetype(count),
                           [&](const Pending &sent) { return sameTarget(sent.request, request); });
    };
    for (; count < pending_.size() && !isSecond(pending_[count].request); ++count)
        send(pending_[count].request, { pending_[count].n, g_, pending_[count].edit });
    pending_.erase(pending_.begin(), pending_.begin() + qsizetype(count));
    if (!pending_.empty())
        sendTimer_.start(0);
    socket_.flush(); // last, because it may find the connection lost
}

void MixerClient::send(const Request &request, Numbers numbers)
{
    socket_.write(encodeFrame(FrameType::Json, buildRequest(request, numbers)));
}

// Null for a row that does not exist.
const StripModel *MixerClient::model(int row) const
{
    switch (row) {
    case int(Row::Input): return &inputs_;
    case int(Row::Playback): return &playbacks_;
    case int(Row::Output): return &outputs_;
    }
    return nullptr;
}

StripModel *MixerClient::model(int row)
{
    return const_cast<StripModel *>(std::as_const(*this).model(row));
}

} // namespace hdsp
