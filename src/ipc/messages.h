// SPDX-License-Identifier: GPL-2.0-or-later
// What the service and its clients say to each other, as JSON and back. Unknown
// members of a message are ignored.
#pragma once

#include "core/groups.h"
#include "core/layout.h"
#include "core/mixer.h"
#include "core/param.h"
#include "core/target.h"
#include "card/controls.h"
#include "ipc/osc_settings.h"
#include "midi/mapping.h"

#include <QByteArray>
#include <QByteArrayView>
#include <QJsonObject>
#include <QMap>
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

inline constexpr int kProtocolVersion = 8;
// Up to here every integer is exact in JSON.
inline constexpr qint64 kMaxNumber = (qint64(1) << 53) - 1;

// $XDG_RUNTIME_DIR/hdspmixer-ng.sock, or hdspmixer-ng-sim.sock
QString defaultSocketPath(bool simulated = false);

// Names a strip in the files of the service and the window, the same at every speed: "input/adat1.3"
QString channelKey(Row, const Channel &);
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

// MIDI, see service/midi_mappings.h. Only the first is about the present layout and
// so needs a "g". It is answered with MidiLearnEvents, the others with a MidiEvent
// to everyone, or an error.
// {"t":"midiLearn","p":"/input/1/send/1/level"}, or an action, as in "/snapshot/1/recall"
struct MidiLearn {
    Target target;
};
// {"t":"midiCancel"}
struct MidiCancel { };
// All of the mapping, as in MidiEvent but without "p":
// {"t":"midiEdit","id":3,"device":"Knob box: MIDI 1","type":"cc",...}
struct MidiEdit {
    Mapping mapping;
};
// {"t":"midiRemove","id":3}
struct MidiRemove {
    int id;
};
// {"t":"midiFeedback","device":"Knob box: MIDI 1","on":false}
struct MidiFeedbackSwitch {
    QString device;
    bool on;
};

// All of the settings for remote control over OSC. Without "on" the rest is only kept.
// A network that is not there can only be kept, not chosen. Answered with an OscEvent to
// everyone, or an error.
// {"t":"setOsc","on":true,"interface":"eth0","network":"192.0.2.0/24","port":8000,
//  "any":false,"pickup":"untold","devices":[{"address":"192.0.2.7","feedbackPort":9000}]}
struct SetOsc {
    OscSettings settings;
};
// Answered with an OscEvent, whose choices are those of this moment: {"t":"getOsc"}
struct GetOsc { };
// The same for browsers, answered with a WebEvent:
// {"t":"setWeb","on":true,"interface":"eth0","network":"192.0.2.0/24","port":8480}
struct SetWeb {
    WebSettings settings;
};
struct GetWeb { };
// One that waits may come in, or one that was allowed no longer: {"t":"webAllow","id":3}
struct WebAllow {
    int id;
};
struct WebRemove {
    int id;
};
// The colours of the window's theme, by name, for the web interface. The service keeps the
// last ones. "#rrggbb", or "#rrggbbaa" if it is transparent:
// {"t":"webColors","colors":{"ground":"#202327","ticks":"#ffffff22",...}}
using WebColors = QMap<QString, QString>;
struct SetWebColors {
    WebColors colors;
};
// None if there is anything else in it, or too much.
std::optional<WebColors> webColorsFromJson(const QJsonValue &);
QJsonObject toJson(const WebColors &);
// One of the card's own settings, by ALSA's name; see CardControl for the value. An Error if
// the card refuses it: {"t":"setCard","name":"Sample Clock Source","value":3}
struct SetCardControl {
    QString name;
    int value;
};
// What was set is not to be set again when the service starts: {"t":"forgetCard"}
struct ForgetCardSettings { };

using Request = std::variant<Hello, SetParam, SetCell, RestoreSend, Hold, ChannelName,
                             SubscribeMeters, SetRole, SetTalkInput, SetGroupMember,
                             SnapshotAction, Undo, Redo, MidiLearn, MidiCancel, MidiEdit,
                             MidiRemove, MidiFeedbackSwitch, SetOsc, GetOsc, SetWeb, GetWeb, WebAllow, WebRemove,
                             SetWebColors, SetCardControl, ForgetCardSettings>;

// A client may number the requests about the mixer (all but hello and meters),
// counting up from 1. All messages of the service but status and error
// carry an "ack": the highest number it has processed from that client, or 0. So a
// value for a control that the client has set in a request with a higher number is
// out of date, and to be ignored.
//
// They must also carry the "g" of the state that they are based on. It counts the
// layouts: at another sample rate the same path is another channel. A request with
// another g than the service's present one is acknowledged and otherwise ignored;
// the state with the new layout is on its way then. What is not about a layout has no
// g: see needsLayout.
//
// set, cell and restore can carry an "e", and hold must: a number that this client has
// for each gesture, such as a drag. What has the same is undone together.
struct Numbers {
    qint64 n = 0; // 0 for none
    qint64 g = 0;
    qint64 e = 0; // 0 for none
};

// Whether a request has to carry the g.
bool needsLayout(const Request &);

// Values must be finite.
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
    bool operator==(const SnapshotEntry &) const = default;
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
// Everything about MIDI but what is being learned:
// {"t":"midi","problem":"","devices":[{"name":"Knob box: MIDI 1","present":true,
//  "output":true,"feedback":true}],"mappings":[{"id":3,"p":"/input/3/send/8/level",...}]}
// The rest of a mapping is as in toJson(Mapping).
struct MidiEvent {
    struct Device { // that is there, or has a mapping or a setting
        QString name;
        bool present = false;
        bool output = false;  // can be told values
        bool feedback = true; // and is to be
        bool operator==(const Device &) const = default;
    };
    struct Entry {
        Mapping mapping;
        std::optional<Target> target; // in the present layout, if that has it
        bool operator==(const Entry &) const = default;
    };
    QString problem; // empty: MIDI works
    std::vector<Device> devices;
    std::vector<Entry> mappings;
};
// The settings as in SetOsc, and with them:
// {"t":"osc",...,"state":"listening","at":"192.0.2.2:8000","problem":"","heard":true,
//  "strangers":["192.0.2.9"],"choices":[{"interface":"eth0","network":"192.0.2.0/24",
//  "address":"192.0.2.2","loopback":false}]}
struct OscEvent : NetworkEvent {
    OscSettings settings;
    bool heard = false; // something has arrived there
    std::vector<QHostAddress> strangers; // want something and are not allowed
};
// Likewise, with the browsers that are allowed and those that want to be. Whoever wants to be
// shows the same code:
// {"t":"web",...,"browsers":[{"id":3,"name":"Firefox on Linux, 192.0.2.7","present":true}],
//  "waiting":[{"id":4,"name":"Chrome on Android, 192.0.2.8","code":"4821"}]}
struct WebEvent : NetworkEvent {
    struct Browser {
        int id = 0; // the ids are others after a restart
        QString name;
        bool present = false;
    };
    struct Waiting {
        int id = 0;
        QString name, code;
    };
    WebSettings settings;
    std::vector<Browser> browsers;
    std::vector<Waiting> waiting;
};
// The card's own settings and states, none if it has none that are known:
// {"t":"cardSettings","controls":[{"name":"ADAT Lock Status","index":1,"writable":false,
//  "items":["No Lock","Lock","Sync"],"value":2}],"kept":["Sample Clock Source"],"problem":""}
struct CardSettingsEvent {
    std::vector<CardControl> controls;
    QStringList kept; // the names of those that are set again when the service starts
    QString problem;
    bool operator==(const CardSettingsEvent &) const = default;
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
    MidiEvent midi = {};
    OscEvent osc = {};
    WebEvent web = {};
    CardSettingsEvent cardSettings = {};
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
// To the client that learns, or wanted to:
// {"t":"midiLearn","p":"/input/1/send/1/level","how":"learned","id":3}
struct MidiLearnEvent {
    enum How { Learning, Learned, Cancelled, TimedOut, Busy }; // busy: somebody else learns
    Target target;
    How how;
    int mapping = 0; // its id, if learned
    // While learning: an endless knob was turned one way, and has to be the other way, too.
    // "oneWay":true, or missing
    bool oneWay = false;
};
// To everyone, at most every 16 ms: a knob turns without effect, because it is not
// where the control is. {"t":"midiWait","p":"/input/1/send/1/level","pos":0.42}
struct MidiWaitEvent {
    ParamId id;
    double position; // of the knob, 0..1
};
struct Error {
    QString text;
    // Of the protocol that the service speaks, if it refuses the client's.
    std::optional<int> version = {};
};

using Event = std::variant<State, Changed, ChannelName, Status, Error, RolesEvent, GroupsEvent,
                           SnapshotsEvent, HistoryEvent, MidiEvent, MidiLearnEvent, MidiWaitEvent, OscEvent,
                           WebEvent, CardSettingsEvent>;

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
