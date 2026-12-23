// SPDX-License-Identifier: GPL-2.0-or-later
// What the service and its clients say to each other, as JSON and back. Unknown
// members of a message are ignored.
#pragma once

#include "core/groups.h"
#include "core/layout.h"
#include "core/mixer.h"
#include "core/param.h"

#include <QByteArray>
#include <QByteArrayView>
#include <QString>
#include <QStringList>
#include <QStringView>

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <variant>
#include <vector>

namespace hdsp {

inline constexpr int kProtocolVersion = 3;
// Up to here every integer is exact in JSON.
inline constexpr qint64 kMaxNumber = (qint64(1) << 53) - 1;

// $XDG_RUNTIME_DIR/hdspmixer-ng.sock, or hdspmixer-ng-sim.sock
QString defaultSocketPath(bool simulated = false);

QString cardTypeName(CardType);
QString speedName(Speed);
// "none", "main", "speakerB", "phones1" to "phones4"
QString roleName(Role);
std::optional<CardType> cardTypeFromName(QStringView);
std::optional<Speed> speedFromName(QStringView);
std::optional<Role> roleFromName(QStringView);
std::optional<GroupKind> groupKindFromName(QStringView); // "fader", "mute", "solo"

// Channels are 0-based here and 1-based in the JSON.

// In both directions. From a client, an empty name restores the original; from
// the service, it is the name to show, never empty.
struct ChannelName {
    Row row;
    int ch;
    QString name;
};

// In characters, not UTF-16 units.
inline constexpr int kMaxNameLength = 64;
// The name as the service stores it: on one line, trimmed, and not too long.
QString cleanName(QString, int maxLength = kMaxNameLength);

inline constexpr int kSnapshotSlots = 8;

// --- From a client

// Talkback, the control /talkback/on, belongs to those who hold it: it is on while
// at least one client that has set it on is connected and has not set it off. A
// client whose message cannot be understood lets go, too. Setting it off counts
// whatever the g of the request. If the service ends it by itself, whoever still
// holds it has to set it on again.

struct Hello {
    int version = kProtocolVersion;
};
struct SetParam {
    ParamId id;
    double value;
};
struct SetCell {
    Row row;
    int ch, outCh;
    double gain;
};
// Takes an edit back: the send gets the level and pan it had, and so does that of
// a linked partner, in one step and with nothing mirrored. partnerPan is there if
// the strips were linked then; if that has changed the service leaves both alone.
// It answers with the values of all strips that this is about.
// {"t":"restore","row":"input","ch":5,"pair":1,"level":1,"pan":0.2,"partnerPan":0.2,"n":8,"g":1}
struct RestoreSend {
    Row row;
    int ch, pair;
    SendState state;
};
// A hand is on a control, where the client shows that value: sent on a press, before
// the gesture "e" moves anything. It changes nothing. But if the control is
// elsewhere, by now or when the gesture first sets it, that moves it alone and not
// its groups. It needs an "e", and is answered only if there is no such control.
// {"t":"hold","p":"/input/1/send/1/level","v":0.5,"e":5,"n":8,"g":1}
struct Hold {
    ParamId id;
    double value;
};
struct SubscribeMeters {
    bool on;
};
// {"t":"role","pair":1,"role":"main"}
struct SetRole {
    int pair;
    Role role;
};
// {"t":"talkInput","ch":26}, with 0 for none
struct SetTalkInput {
    int ch; // -1 for none
};
// {"t":"group","kind":"fader","group":1,"row":"input","ch":3,"on":true}
struct SetGroupMember {
    GroupKind kind; // "fader", "mute", "solo"
    int group;
    Row row;
    int ch;
    bool on;
};
// {"t":"snapshot","slot":1,"do":"rename","name":"Tracking"}
struct SnapshotAction {
    enum Do { Store, Recall, Clear, Rename };
    int slot;
    Do action;
    QString name = {}; // only to rename; empty restores the original
};
// What they change is told to everyone, the sender included.
struct Undo { };
struct Redo { };

using Request = std::variant<Hello, SetParam, SetCell, RestoreSend, Hold, ChannelName,
                             SubscribeMeters, SetRole, SetTalkInput, SetGroupMember,
                             SnapshotAction, Undo, Redo>;

// A client may number the requests about the mixer (all but hello and meters),
// counting up from 1. All messages of the service but status and error
// carry an "ack": the highest number it has processed from that client, or 0. So a
// value for a control that the client has set in a request with a higher number is
// out of date, and to be ignored.
//
// They must also carry the "g" of the state that they are based on. It counts the
// layouts: at another sample rate the same path is another channel. A request with
// another g than the service's present one is acknowledged and otherwise ignored;
// the state with the new layout is on its way then.
//
// set, cell and restore can carry an "e", and hold must: a number that this client has
// for each gesture, such as a drag. What has the same is undone together.
struct Numbers {
    qint64 n = 0; // 0 for none
    qint64 g = 0;
    qint64 e = 0; // 0 for none
};

// Values must be finite. g is left out of hello and meters.
QByteArray buildRequest(const Request &, Numbers = {});
// Sets n even if the rest of the message is wrong, to 0 if it has none.
std::optional<Request> parseRequest(const QByteArray &json, Numbers *, QString *error);

// --- From the service

struct CardInfo {
    std::optional<CardType> type; // none until a card was found
    Speed speed; // the layout's; this and the expansion need a type
    Expansion expansion;
    QString name;
    bool present;
    // False if the outputs' meters have the peak as their RMS. In the JSON only then,
    // as "outputRms", so a service that says nothing means true.
    bool outputRms = true;
};
// A slot without a name of its own has its default name.
struct SnapshotEntry {
    QString name;
    bool filled = false; // has a mix for the present speed
};
// {"t":"snapshots","slots":[{"name":"Tracking","filled":true}, ...],"active":1,"modified":false}
struct SnapshotsEvent {
    std::array<SnapshotEntry, kSnapshotSlots> entries;
    int active = -1; // last stored or recalled; -1 for none, 0 in the JSON
    bool modified = false; // the mix, since then
};
// Whether there is something to undo and to redo.
// {"t":"history","undo":true,"redo":false}
struct HistoryEvent {
    bool undo = false, redo = false;
};
struct State {
    CardInfo card;
    Layout layout; // empty if the card has none at this speed
    std::vector<ChannelName> names; // only of renamed channels
    // Every control. Parsed ones are sorted by path; to restore a mixer from
    // them, set the links last.
    std::vector<Change> values;
    QStringList warnings;
    qint64 g = 0; // differs from the last state's if the layout does; see Numbers
    // As in the events that tell their changes. A new state may have others without
    // such an event.
    Roles roles = {};
    Groups groups = {};
    SnapshotsEvent snapshots = {};
    HistoryEvent history = {};
};
// 0 for none: {"t":"roles","main":1,"speakerB":0,"phones":[13,0,0,0],"talkInput":26}
struct RolesEvent {
    Roles roles;
};
// Four of each kind, with their strips:
// {"t":"groups","fader":[[["input",3]],[],[],[]],"mute":[...],"solo":[...]}
struct GroupsEvent {
    Groups groups;
};
struct Changed {
    std::vector<Change> changes;
};
struct Status {
    bool cardPresent;
    std::optional<Speed> speed; // may arrive just before the state with that speed's layout
    QStringList warnings;
};
struct Error {
    QString text;
    // Of the protocol that the service speaks, if it refuses the client's.
    std::optional<int> version = {};
};

using Event = std::variant<State, Changed, ChannelName, Status, Error, RolesEvent, GroupsEvent,
                           SnapshotsEvent, HistoryEvent>;

QByteArray buildEvent(const Event &, qint64 ack = 0);
// Fails also for a state whose channels are not those of our own layout.
// ack is set to 0 for events that carry none.
std::optional<Event> parseEvent(const QByteArray &json, qint64 *ack = nullptr);

// --- Meters, one entry per channel: inputs, playbacks, outputs

// The spans must be equally long.
QByteArray encodeMeters(std::span<const float> peak, std::span<const float> rms,
                        std::span<const uint8_t> over);
// Resizes the vectors. False if the payload's length is impossible.
bool decodeMeters(QByteArrayView payload, std::vector<float> &peak, std::vector<float> &rms,
                  std::vector<uint8_t> &over);

} // namespace hdsp
