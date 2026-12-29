// SPDX-License-Identifier: GPL-2.0-or-later
#include "ipc/messages.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QtEndian>

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include <type_traits>
#include <utility>

namespace hdsp {
namespace {

template<typename T>
struct Named {
    T value;
    const char16_t *name;
};

constexpr Named<CardType> kCardTypes[] = {
    { CardType::Multiface, u"Multiface" }, { CardType::Digiface, u"Digiface" },
    { CardType::Rpm, u"Rpm" },             { CardType::H9652, u"H9652" },
    { CardType::H9632, u"H9632" },         { CardType::Madi, u"Madi" },
    { CardType::Aes, u"Aes" },             { CardType::RayDat, u"RayDat" },
    { CardType::Aio, u"Aio" },
};
constexpr Named<Speed> kSpeeds[] = {
    { Speed::Single, u"single" },
    { Speed::Double, u"double" },
    { Speed::Quad, u"quad" },
};
constexpr Named<Row> kRows[] = {
    { Row::Input, u"input" },
    { Row::Playback, u"playback" },
    { Row::Output, u"output" },
};
constexpr Named<GroupKind> kGroupKinds[] = {
    { GroupKind::Fader, u"fader" },
    { GroupKind::Mute, u"mute" },
    { GroupKind::Solo, u"solo" },
};
constexpr Named<Role> kRoles[] = {
    { Role::None, u"none" },         { Role::Main, u"main" },
    { Role::SpeakerB, u"speakerB" }, { Role::Phones1, u"phones1" },
    { Role::Phones2, u"phones2" },   { Role::Phones3, u"phones3" },
    { Role::Phones4, u"phones4" },
};
constexpr Named<SnapshotAction::Do> kSnapshotActions[] = {
    { SnapshotAction::Store, u"store" },
    { SnapshotAction::Recall, u"recall" },
    { SnapshotAction::Clear, u"clear" },
    { SnapshotAction::Rename, u"rename" },
};

constexpr Named<MidiLearnEvent::How> kLearnStates[] = {
    { MidiLearnEvent::Learning, u"learning" },   { MidiLearnEvent::Learned, u"learned" },
    { MidiLearnEvent::Cancelled, u"cancelled" }, { MidiLearnEvent::TimedOut, u"timedOut" },
    { MidiLearnEvent::Busy, u"busy" },
};
constexpr Named<NetworkEvent::State> kNetworkStates[] = {
    { NetworkEvent::Off, u"off" },
    { NetworkEvent::Listening, u"listening" },
    { NetworkEvent::Waiting, u"waiting" },
    { NetworkEvent::Failed, u"failed" },
};

// The "t" of each message. One that is missing here does not compile.
template<typename Message> constexpr QLatin1String kType = Message::kHasNoType;
// In both directions
template<> constexpr QLatin1String kType<ChannelName>{ "name" };
// From a client
template<> constexpr QLatin1String kType<Hello>{ "hello" };
template<> constexpr QLatin1String kType<SetParam>{ "set" };
template<> constexpr QLatin1String kType<SetCell>{ "cell" };
template<> constexpr QLatin1String kType<RestoreSend>{ "restore" };
template<> constexpr QLatin1String kType<Hold>{ "hold" };
template<> constexpr QLatin1String kType<SubscribeMeters>{ "meters" };
template<> constexpr QLatin1String kType<SetRole>{ "role" };
template<> constexpr QLatin1String kType<SetTalkInput>{ "talkInput" };
template<> constexpr QLatin1String kType<SetGroupMember>{ "group" };
template<> constexpr QLatin1String kType<SnapshotAction>{ "snapshot" };
template<> constexpr QLatin1String kType<Undo>{ "undo" };
template<> constexpr QLatin1String kType<Redo>{ "redo" };
template<> constexpr QLatin1String kType<MidiLearn>{ "midiLearn" };
template<> constexpr QLatin1String kType<MidiCancel>{ "midiCancel" };
template<> constexpr QLatin1String kType<MidiEdit>{ "midiEdit" };
template<> constexpr QLatin1String kType<MidiRemove>{ "midiRemove" };
template<> constexpr QLatin1String kType<MidiFeedbackSwitch>{ "midiFeedback" };
template<> constexpr QLatin1String kType<SetOsc>{ "setOsc" };
template<> constexpr QLatin1String kType<GetOsc>{ "getOsc" };
template<> constexpr QLatin1String kType<SetWeb>{ "setWeb" };
template<> constexpr QLatin1String kType<GetWeb>{ "getWeb" };
template<> constexpr QLatin1String kType<WebAllow>{ "webAllow" };
template<> constexpr QLatin1String kType<WebRemove>{ "webRemove" };
template<> constexpr QLatin1String kType<SetWebColors>{ "webColors" };
template<> constexpr QLatin1String kType<SetCardControl>{ "setCard" };
template<> constexpr QLatin1String kType<ForgetCardSettings>{ "forgetCard" };
// From the service
template<> constexpr QLatin1String kType<State>{ "state" };
template<> constexpr QLatin1String kType<Changed>{ "changed" };
template<> constexpr QLatin1String kType<Status>{ "status" };
template<> constexpr QLatin1String kType<Error>{ "error" };
template<> constexpr QLatin1String kType<RolesEvent>{ "roles" };
template<> constexpr QLatin1String kType<GroupsEvent>{ "groups" };
template<> constexpr QLatin1String kType<SnapshotsEvent>{ "snapshots" };
template<> constexpr QLatin1String kType<HistoryEvent>{ "history" };
template<> constexpr QLatin1String kType<MidiEvent>{ "midi" };
template<> constexpr QLatin1String kType<MidiLearnEvent>{ "midiLearn" };
template<> constexpr QLatin1String kType<MidiWaitEvent>{ "midiWait" };
template<> constexpr QLatin1String kType<OscEvent>{ "osc" };
template<> constexpr QLatin1String kType<WebEvent>{ "web" };
template<> constexpr QLatin1String kType<CardSettingsEvent>{ "cardSettings" };

template<typename... Messages> struct Kinds {
    static bool has(const Request &request) { return (std::holds_alternative<Messages>(request) || ...); }
    static bool has(const QString &type) { return ((type == kType<Messages>) || ...); }
};
// What carries the "g" of the state.
using AboutLayout = Kinds<SetParam, SetCell, RestoreSend, Hold, ChannelName, SetRole, SetTalkInput,
                          SetGroupMember, SnapshotAction, Undo, Redo, MidiLearn>;
// What can carry the "e" of a gesture.
using OfGesture = Kinds<SetParam, SetCell, RestoreSend, Hold>;

template<typename T, size_t N>
QString nameOf(const Named<T> (&table)[N], T value)
{
    for (const Named<T> &entry : table)
        if (entry.value == value)
            return QString::fromUtf16(entry.name);
    return {};
}

template<typename T, size_t N>
std::optional<T> valueOf(const Named<T> (&table)[N], QStringView name)
{
    for (const Named<T> &entry : table)
        if (name == QStringView(entry.name))
            return entry.value;
    return std::nullopt;
}

template<typename... Ts>
struct Overloaded : Ts... {
    using Ts::operator()...;
};
template<typename... Ts>
Overloaded(Ts...) -> Overloaded<Ts...>;

QByteArray compact(const QJsonObject &object)
{
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

std::optional<double> toNumber(const QJsonValue &value)
{
    const double number = value.toDouble(std::numeric_limits<double>::quiet_NaN());
    return std::isfinite(number) ? std::optional(number) : std::nullopt;
}

std::optional<int> toInt(const QJsonValue &value)
{
    const std::optional<double> number = toNumber(value);
    if (!number || *number != std::trunc(*number)
        || std::abs(*number) > std::numeric_limits<int>::max())
        return std::nullopt;
    return int(*number);
}

// A request's number or an ack; 0 if it is missing.
std::optional<qint64> toCounter(const QJsonValue &value)
{
    if (value.isUndefined())
        return 0;
    const std::optional<double> number = toNumber(value);
    if (!number || *number < 0 || *number > double(kMaxNumber) || *number != std::trunc(*number))
        return std::nullopt;
    return qint64(*number);
}

// From 1-based to 0-based.
std::optional<int> toIndex(const QJsonValue &value)
{
    const std::optional<int> number = toInt(value);
    return number && *number >= 1 ? std::optional(*number - 1) : std::nullopt;
}

// The same for what there are only so many of.
std::optional<int> toIndex(const QJsonValue &value, int count)
{
    const std::optional<int> index = toIndex(value);
    return index && *index < count ? index : std::nullopt;
}

// The same with 0 for none, which becomes -1.
std::optional<int> toIndexOrNone(const QJsonValue &value)
{
    return toInt(value) == 0 ? -1 : toIndex(value);
}

std::optional<QStringList> toStrings(const QJsonValue &value)
{
    if (!value.isArray())
        return std::nullopt;
    QStringList strings;
    for (const QJsonValue &entry : value.toArray()) {
        if (!entry.isString())
            return std::nullopt;
        strings.append(entry.toString());
    }
    return strings;
}

std::optional<Change> toChange(const QString &path, const QJsonValue &value)
{
    const std::optional<ParamId> id = fromPath(path.toStdString());
    const std::optional<double> number = toNumber(value);
    return id && number ? std::optional(Change{ *id, *number }) : std::nullopt;
}

QJsonObject toJson(const ChannelName &message)
{
    return { { "row", nameOf(kRows, message.row) },
             { "ch", message.ch + 1 },
             { "v", message.name } };
}

std::optional<ChannelName> toChannelName(const QJsonObject &json)
{
    const auto row = valueOf(kRows, json["row"].toString());
    const auto ch = toIndex(json["ch"]);
    if (!row || !ch || !json["v"].isString())
        return std::nullopt;
    return ChannelName{ *row, *ch, json["v"].toString() };
}

// --- Roles, groups, snapshots and history: events, and parts of the state

QJsonObject toJson(const Roles &roles)
{
    QJsonArray phones;
    for (int pair : roles.phones)
        phones.append(pair + 1);
    return { { "main", roles.main + 1 },
             { "speakerB", roles.speakerB + 1 },
             { "phones", phones },
             { "talkInput", roles.talkInput + 1 } };
}

std::optional<Roles> toRoles(const QJsonValue &json)
{
    const auto main = toIndexOrNone(json["main"]), speakerB = toIndexOrNone(json["speakerB"]);
    const auto talkInput = toIndexOrNone(json["talkInput"]);
    const QJsonArray phones = json["phones"].toArray();
    Roles roles;
    if (!main || !speakerB || !talkInput || phones.size() != qsizetype(roles.phones.size()))
        return std::nullopt;
    roles.main = *main;
    roles.speakerB = *speakerB;
    roles.talkInput = *talkInput;
    for (size_t i = 0; i < roles.phones.size(); ++i) {
        const auto pair = toIndexOrNone(phones[qsizetype(i)]);
        if (!pair)
            return std::nullopt;
        roles.phones[i] = *pair;
    }
    return roles;
}

QJsonObject toJson(const Groups &groups)
{
    QJsonObject json;
    for (const auto &[kind, name] : kGroupKinds) {
        QJsonArray ofKind;
        for (const std::set<Strip> &members : groups.members[size_t(kind)]) {
            QJsonArray strips;
            for (const Strip &strip : members)
                strips.append(QJsonArray{ nameOf(kRows, strip.row), strip.ch + 1 });
            ofKind.append(strips);
        }
        json[QStringView(name)] = ofKind;
    }
    return json;
}

std::optional<Groups> toGroups(const QJsonValue &json)
{
    Groups groups;
    for (const auto &[kind, name] : kGroupKinds) {
        const QJsonArray ofKind = json[QStringView(name)].toArray();
        if (ofKind.size() != kGroups)
            return std::nullopt;
        for (int group = 0; group < kGroups; ++group) {
            if (!ofKind[group].isArray())
                return std::nullopt;
            for (const QJsonValue &strip : ofKind[group].toArray()) {
                const auto row = valueOf(kRows, strip[0].toString());
                const auto ch = toIndex(strip[1]);
                if (!row || !ch)
                    return std::nullopt;
                groups.members[size_t(kind)][size_t(group)].insert({ *row, *ch });
            }
        }
    }
    return groups;
}

QJsonObject toJson(const SnapshotsEvent &snapshots)
{
    QJsonArray entries;
    for (const SnapshotEntry &entry : snapshots.entries)
        entries.append(QJsonObject{ { "name", entry.name }, { "filled", entry.filled } });
    return { { "slots", entries },
             { "active", snapshots.active + 1 },
             { "modified", snapshots.modified } };
}

std::optional<SnapshotsEvent> toSnapshots(const QJsonValue &json)
{
    const QJsonArray entries = json["slots"].toArray();
    const auto active = toIndexOrNone(json["active"]);
    if (entries.size() != kSnapshotSlots || !active || *active >= kSnapshotSlots
        || !json["modified"].isBool())
        return std::nullopt;
    SnapshotsEvent snapshots{ {}, *active, json["modified"].toBool() };
    for (int slot = 0; slot < kSnapshotSlots; ++slot) {
        const QJsonValue name = entries[slot]["name"], filled = entries[slot]["filled"];
        if (!name.isString() || !filled.isBool())
            return std::nullopt;
        snapshots.entries[size_t(slot)] = { name.toString(), filled.toBool() };
    }
    return snapshots;
}

QJsonObject toJson(const HistoryEvent &history)
{
    return { { "undo", history.undo }, { "redo", history.redo } };
}

std::optional<HistoryEvent> toHistory(const QJsonValue &json)
{
    if (!json["undo"].isBool() || !json["redo"].isBool())
        return std::nullopt;
    return HistoryEvent{ json["undo"].toBool(), json["redo"].toBool() };
}

// --- MIDI

QString pathOf(const Target &target)
{
    return QString::fromStdString(toPath(target));
}

std::optional<Target> toTarget(const QJsonValue &path)
{
    return targetFromPath(path.toString().toStdString());
}

std::optional<int> toMappingId(const QJsonValue &value)
{
    const std::optional<int> id = toInt(value);
    return id && *id >= 1 ? id : std::nullopt;
}

QJsonObject withId(const Mapping &mapping)
{
    QJsonObject json = toJson(mapping);
    json["id"] = mapping.id;
    return json;
}

std::optional<Mapping> toMapping(const QJsonObject &json)
{
    const auto id = toMappingId(json["id"]);
    std::optional<Mapping> mapping = mappingFromJson(json);
    if (!id || !mapping)
        return std::nullopt;
    mapping->id = *id;
    return mapping;
}

QJsonObject toJson(const MidiEvent &midi)
{
    QJsonArray devices, mappings;
    for (const MidiEvent::Device &device : midi.devices)
        devices.append(QJsonObject{ { "name", device.name },
                                    { "present", device.present },
                                    { "output", device.output },
                                    { "feedback", device.feedback } });
    for (const MidiEvent::Entry &entry : midi.mappings) {
        QJsonObject json = withId(entry.mapping);
        if (entry.target)
            json["p"] = pathOf(*entry.target);
        mappings.append(json);
    }
    return { { "problem", midi.problem }, { "devices", devices }, { "mappings", mappings } };
}

std::optional<MidiEvent> toMidi(const QJsonValue &json)
{
    if (!json["problem"].isString() || !json["devices"].isArray() || !json["mappings"].isArray())
        return std::nullopt;
    MidiEvent midi;
    midi.problem = json["problem"].toString();
    for (const QJsonValue &device : json["devices"].toArray()) {
        if (!device["name"].isString() || !device["present"].isBool()
            || !device["output"].isBool() || !device["feedback"].isBool())
            return std::nullopt;
        midi.devices.push_back({ device["name"].toString(), device["present"].toBool(),
                                 device["output"].toBool(), device["feedback"].toBool() });
    }
    for (const QJsonValue &entry : json["mappings"].toArray()) {
        const auto mapping = toMapping(entry.toObject());
        const auto target = toTarget(entry["p"]);
        if (!mapping || (!target && !entry["p"].isUndefined()))
            return std::nullopt;
        midi.mappings.push_back({ *mapping, target });
    }
    return midi;
}

QJsonObject toJson(const MidiLearnEvent &event)
{
    QJsonObject json{ { "p", pathOf(event.target) }, { "how", nameOf(kLearnStates, event.how) } };
    if (event.how == MidiLearnEvent::Learned)
        json["id"] = event.mapping;
    if (event.how == MidiLearnEvent::Learning && event.oneWay)
        json["oneWay"] = true;
    return json;
}

// --- The card's settings

QJsonObject toJson(const CardSettingsEvent &settings)
{
    QJsonArray controls;
    for (const CardControl &control : settings.controls)
        controls.append(QJsonObject{ { "name", control.name },
                                     { "index", control.index },
                                     { "writable", control.writable },
                                     { "items", QJsonArray::fromStringList(control.items) },
                                     { "value", control.value } });
    return { { "controls", controls },
             { "kept", QJsonArray::fromStringList(settings.kept) },
             { "problem", settings.problem } };
}

std::optional<CardSettingsEvent> toCardSettings(const QJsonValue &json)
{
    const auto kept = toStrings(json["kept"]);
    if (!json["controls"].isArray() || !kept || !json["problem"].isString())
        return std::nullopt;
    CardSettingsEvent settings{ {}, *kept, json["problem"].toString() };
    for (const QJsonValue control : json["controls"].toArray()) {
        const auto items = toStrings(control["items"]);
        const auto index = toInt(control["index"]), value = toInt(control["value"]);
        if (!control["name"].isString() || !control["writable"].isBool() || !items || !index || !value
            || (!items->isEmpty() && (*value < 0 || *value >= items->size())))
            return std::nullopt;
        settings.controls.push_back({ control["name"].toString(), *index, control["writable"].toBool(), *items, *value });
    }
    return settings;
}

// --- OSC and browsers

// What both events have, with their settings
QJsonObject toJson(const NetworkEvent &event, QJsonObject json)
{
    QJsonArray choices;
    for (const NetworkChoice &choice : event.choices)
        choices.append(QJsonObject{ { "interface", choice.interface }, { "network", choice.network },
                                    { "address", choice.address.toString() }, { "loopback", choice.loopback } });
    json["state"] = nameOf(kNetworkStates, event.state);
    json["at"] = event.at;
    json["problem"] = event.problem;
    json["choices"] = choices;
    return json;
}

bool read(const QJsonValue &json, NetworkEvent &event)
{
    const auto state = valueOf(kNetworkStates, json["state"].toString());
    if (!state || !json["choices"].isArray())
        return false;
    event.state = *state;
    event.at = json["at"].toString();
    event.problem = json["problem"].toString();
    for (const QJsonValue &choice : json["choices"].toArray())
        event.choices.push_back({ choice["interface"].toString(), choice["network"].toString(),
                                  QHostAddress(choice["address"].toString()), choice["loopback"].toBool() });
    return true;
}

QJsonObject toJson(const OscEvent &osc)
{
    QJsonArray strangers;
    for (const QHostAddress &stranger : osc.strangers)
        strangers.append(stranger.toString());
    QJsonObject json = toJson(osc, toJson(osc.settings));
    json["heard"] = osc.heard;
    json["strangers"] = strangers;
    return json;
}

std::optional<OscEvent> toOsc(const QJsonValue &json)
{
    OscEvent osc;
    if (!read(json, osc) || !json["strangers"].isArray())
        return std::nullopt;
    osc.settings = oscFromJson(json.toObject());
    osc.heard = json["heard"].toBool();
    for (const QJsonValue &stranger : json["strangers"].toArray())
        osc.strangers.emplace_back(stranger.toString());
    return osc;
}

QJsonObject toJson(const WebEvent &web)
{
    QJsonArray browsers, waiting;
    for (const WebEvent::Browser &browser : web.browsers)
        browsers.append(QJsonObject{ { "id", browser.id }, { "name", browser.name }, { "present", browser.present } });
    for (const WebEvent::Waiting &browser : web.waiting)
        waiting.append(QJsonObject{ { "id", browser.id }, { "name", browser.name }, { "code", browser.code } });
    QJsonObject json = toJson(web, toJson(web.settings));
    json["browsers"] = browsers;
    json["waiting"] = waiting;
    return json;
}

std::optional<WebEvent> toWeb(const QJsonValue &json)
{
    WebEvent web;
    if (!read(json, web) || !json["browsers"].isArray() || !json["waiting"].isArray())
        return std::nullopt;
    web.settings = webFromJson(json.toObject());
    for (const QJsonValue &browser : json["browsers"].toArray())
        web.browsers.push_back({ browser["id"].toInt(), browser["name"].toString(), browser["present"].toBool() });
    for (const QJsonValue &browser : json["waiting"].toArray())
        web.waiting.push_back({ browser["id"].toInt(), browser["name"].toString(), browser["code"].toString() });
    return web;
}

std::optional<MidiLearnEvent> toMidiLearn(const QJsonObject &json)
{
    const auto target = toTarget(json["p"]);
    const auto how = valueOf(kLearnStates, json["how"].toString());
    const auto id = toMappingId(json["id"]);
    if (!target || !how || (how == MidiLearnEvent::Learned && !id))
        return std::nullopt;
    return MidiLearnEvent{ *target, *how, how == MidiLearnEvent::Learned ? *id : 0,
                           how == MidiLearnEvent::Learning && json["oneWay"].toBool() };
}

std::optional<MidiWaitEvent> toMidiWait(const QJsonObject &json)
{
    const auto wait = toChange(json["p"].toString(), json["pos"]);
    if (!wait || wait->value < 0.0 || wait->value > 1.0)
        return std::nullopt;
    return MidiWaitEvent{ wait->id, wait->value };
}

// Of any message: what body makes of it, and its type.
template<typename Message, typename Body>
QJsonObject build(const Message &message, const Body &body)
{
    return std::visit([&](const auto &m) {
        QJsonObject json = body(m);
        json["t"] = kType<std::decay_t<decltype(m)>>;
        return json;
    }, message);
}

// --- State

constexpr std::pair<const char *, std::vector<Channel> Layout::*> kStripLists[] = {
    { "inputs", &Layout::inputs },
    { "playbacks", &Layout::playbacks },
    { "outputs", &Layout::outputs },
};

QJsonObject toJson(const State &state)
{
    const CardInfo &card = state.card;

    QJsonObject layout;
    for (const auto &[key, list] : kStripLists) {
        QJsonArray channels;
        for (const Channel &channel : state.layout.*list)
            channels.append(QJsonObject{ { "id", QString::fromStdString(channel.id) },
                                         { "name", QString::fromStdString(channel.name) } });
        layout[QLatin1String(key)] = channels;
    }

    QJsonObject names;
    for (const ChannelName &name : state.names)
        names[nameOf(kRows, name.row) + u'/' + QString::number(name.ch + 1)] = name.name;

    // A QJsonObject is a sorted array: built in order, nothing has to move.
    std::vector<std::pair<QString, double>> sorted;
    sorted.reserve(state.values.size());
    for (const Change &value : state.values)
        sorted.emplace_back(QString::fromStdString(toPath(value.id)), value.value);
    std::sort(sorted.begin(), sorted.end());
    QJsonObject values;
    for (const auto &[path, value] : sorted)
        values.insert(path, value);

    QJsonObject cardJson{ { "name", card.name }, { "present", card.present } };
    if (card.type) {
        cardJson["type"] = cardTypeName(*card.type);
        cardJson["speed"] = speedName(card.speed);
        cardJson["expansion"] =
            QJsonObject{ { "in", card.expansion.in }, { "out", card.expansion.out } };
    }
    if (!card.outputRms)
        cardJson["outputRms"] = false;

    return { { "v", kProtocolVersion },
             { "g", state.g },
             { "card", cardJson },
             { "layout", layout },
             { "names", names },
             { "values", values },
             { "warnings", QJsonArray::fromStringList(state.warnings) },
             { "roles", toJson(state.roles) },
             { "groups", toJson(state.groups) },
             { "snapshots", toJson(state.snapshots) },
             { "history", toJson(state.history) },
             { "midi", toJson(state.midi) },
             { "osc", toJson(state.osc) },
             { "web", toJson(state.web) },
             { "cardSettings", toJson(state.cardSettings) } };
}

bool sameChannels(const QJsonValue &json, const std::vector<Channel> &channels)
{
    const QJsonArray array = json.toArray();
    return json.isArray()
        && std::equal(array.begin(), array.end(), channels.begin(), channels.end(),
                      [](const QJsonValue &entry, const Channel &channel) {
                          return entry["id"].toString().toStdString() == channel.id;
                      });
}

std::optional<State> toState(const QJsonObject &json)
{
    const QJsonValue card = json["card"];
    const auto warnings = toStrings(json["warnings"]);
    const auto g = toCounter(json["g"]);
    if (toInt(json["v"]) != kProtocolVersion || !g || !json.contains("g") || !warnings
        || !card["name"].isString() || !card["present"].isBool() || !json["names"].isObject()
        || !json["values"].isObject())
        return std::nullopt;
    const auto roles = toRoles(json["roles"]);
    const auto groups = toGroups(json["groups"]);
    const auto snapshots = toSnapshots(json["snapshots"]);
    const auto history = toHistory(json["history"]);
    const auto midi = toMidi(json["midi"]);
    const auto osc = toOsc(json["osc"]);
    const auto web = toWeb(json["web"]);
    const auto cardSettings = toCardSettings(json["cardSettings"]);
    if (!roles || !groups || !snapshots || !history || !midi || !osc || !web || !cardSettings)
        return std::nullopt;

    State state{};
    state.card.name = card["name"].toString();
    state.card.present = card["present"].toBool();
    state.card.outputRms = card["outputRms"].toBool(true);
    state.warnings = *warnings;
    state.g = *g;
    state.roles = *roles;
    state.groups = *groups;
    state.snapshots = *snapshots;
    state.history = *history;
    state.midi = *midi;
    state.osc = *osc;
    state.web = *web;
    state.cardSettings = *cardSettings;

    if (!card["type"].isUndefined()) {
        const QJsonValue expansion = card["expansion"];
        const auto type = cardTypeFromName(card["type"].toString());
        const auto speed = speedFromName(card["speed"].toString());
        if (!type || !speed || !expansion["in"].isBool() || !expansion["out"].isBool())
            return std::nullopt;
        state.card.type = type;
        state.card.speed = *speed;
        state.card.expansion = { expansion["in"].toBool(), expansion["out"].toBool() };
        state.layout = layoutFor(*type, *speed, state.card.expansion).value_or(Layout{});
    } else if (state.card.present) {
        return std::nullopt;
    }
    for (const auto &[key, list] : kStripLists)
        if (!sameChannels(json["layout"][QLatin1String(key)], state.layout.*list))
            return std::nullopt;

    const QJsonObject names = json["names"].toObject();
    for (auto it = names.begin(); it != names.end(); ++it) {
        const qsizetype slash = it.key().indexOf(u'/');
        const auto row = valueOf(kRows, QStringView(it.key()).left(std::max<qsizetype>(slash, 0)));
        bool isNumber = false;
        const int number = QStringView(it.key()).mid(slash + 1).toInt(&isNumber);
        if (!row || !isNumber || number < 1 || !it->isString())
            return std::nullopt;
        state.names.push_back({ *row, number - 1, it->toString() });
    }

    const QJsonObject values = json["values"].toObject();
    state.values.reserve(size_t(values.size()));
    for (auto it = values.begin(); it != values.end(); ++it) {
        const auto change = toChange(it.key(), *it);
        if (!change)
            return std::nullopt;
        state.values.push_back(*change);
    }
    return state;
}

// --- Other events

std::optional<Changed> toChanged(const QJsonObject &json)
{
    if (!json["c"].isArray())
        return std::nullopt;
    Changed changed;
    for (const QJsonValue &entry : json["c"].toArray()) {
        const auto change = toChange(entry[0].toString(), entry[1]);
        if (!change)
            return std::nullopt;
        changed.changes.push_back(*change);
    }
    return changed;
}

std::optional<Status> toStatus(const QJsonObject &json)
{
    const auto speed = speedFromName(json["speed"].toString());
    const auto warnings = toStrings(json["warnings"]);
    if (!json["present"].isBool() || (!speed && !json["speed"].isUndefined()) || !warnings)
        return std::nullopt;
    return Status{ json["present"].toBool(), speed, *warnings };
}

} // namespace

QString defaultSocketPath(bool simulated)
{
    return QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation)
        + QLatin1String(simulated ? "/hdspmixer-ng-sim.sock" : "/hdspmixer-ng.sock");
}

QString channelKey(Row row, const Channel &channel)
{
    return QString::fromStdString(std::string(rowName(row)) + '/' + channel.id);
}

QString cardTypeName(CardType type) { return nameOf(kCardTypes, type); }
QString speedName(Speed speed) { return nameOf(kSpeeds, speed); }
QString roleName(Role role) { return nameOf(kRoles, role); }
std::optional<CardType> cardTypeFromName(QStringView name) { return valueOf(kCardTypes, name); }
std::optional<Speed> speedFromName(QStringView name) { return valueOf(kSpeeds, name); }
std::optional<Role> roleFromName(QStringView name) { return valueOf(kRoles, name); }
std::optional<GroupKind> groupKindFromName(QStringView name) { return valueOf(kGroupKinds, name); }

QString cleanName(QString name, int maxLength)
{
    name.removeIf([](QChar c) {
        return c.category() == QChar::Other_Control || c.category() == QChar::Separator_Line
            || c.category() == QChar::Separator_Paragraph;
    });
    // Counted in code points, so that a surrogate pair is never split.
    const QList<uint> characters = name.trimmed().toUcs4().mid(0, maxLength);
    return QString::fromUcs4(reinterpret_cast<const char32_t *>(characters.constData()),
                             characters.size())
        .trimmed();
}

std::optional<WebColors> webColorsFromJson(const QJsonValue &json)
{
    // They get into a style sheet.
    static const QRegularExpression name(QStringLiteral("\\A[a-zA-Z0-9]{1,24}\\z")),
        color(QStringLiteral("\\A#(?:[0-9a-f]{2}){3,4}\\z"));
    const QJsonObject object = json.toObject();
    if (object.isEmpty() || object.size() > 100)
        return std::nullopt;
    WebColors colors;
    for (auto it = object.begin(); it != object.end(); ++it) {
        if (!name.match(it.key()).hasMatch() || !color.match(it->toString()).hasMatch())
            return std::nullopt;
        colors[it.key()] = it->toString();
    }
    return colors;
}

QJsonObject toJson(const WebColors &colors)
{
    QJsonObject json;
    for (auto it = colors.begin(); it != colors.end(); ++it)
        json[it.key()] = it.value();
    return json;
}

bool needsLayout(const Request &request) { return AboutLayout::has(request); }

QByteArray buildRequest(const Request &request, Numbers numbers)
{
    QJsonObject json = build(
        request, Overloaded{
            [](const Hello &m) { return QJsonObject{ { "v", m.version } }; },
            [](const SetParam &m) {
                return QJsonObject{ { "p", QString::fromStdString(toPath(m.id)) },
                                    { "v", m.value } };
            },
            [](const SetCell &m) {
                return QJsonObject{ { "row", nameOf(kRows, m.row) },
                                    { "ch", m.ch + 1 },
                                    { "out", m.outCh + 1 },
                                    { "v", m.gain } };
            },
            [](const RestoreSend &m) {
                QJsonObject out{ { "row", nameOf(kRows, m.row) },
                                 { "ch", m.ch + 1 },
                                 { "pair", m.pair + 1 },
                                 { "level", m.state.level },
                                 { "pan", m.state.pan } };
                if (m.state.partnerPan)
                    out["partnerPan"] = *m.state.partnerPan;
                return out;
            },
            [](const Hold &m) {
                return QJsonObject{ { "p", QString::fromStdString(toPath(m.id)) },
                                    { "v", m.value } };
            },
            [](const ChannelName &m) { return toJson(m); },
            [](const SubscribeMeters &m) {
                return QJsonObject{ { "on", m.on } };
            },
            [](const SetRole &m) {
                return QJsonObject{ { "pair", m.pair + 1 },
                                    { "role", roleName(m.role) } };
            },
            [](const SetTalkInput &m) {
                return QJsonObject{ { "ch", m.ch + 1 } };
            },
            [](const SetGroupMember &m) {
                return QJsonObject{ { "kind", nameOf(kGroupKinds, m.kind) },
                                    { "group", m.group + 1 },
                                    { "row", nameOf(kRows, m.row) },
                                    { "ch", m.ch + 1 },
                                    { "on", m.on } };
            },
            [](const SnapshotAction &m) {
                QJsonObject out{ { "slot", m.slot + 1 },
                                 { "do", nameOf(kSnapshotActions, m.action) } };
                if (m.action == SnapshotAction::Rename)
                    out["name"] = m.name;
                return out;
            },
            [](const Undo &) { return QJsonObject(); },
            [](const Redo &) { return QJsonObject(); },
            [](const MidiLearn &m) {
                return QJsonObject{ { "p", pathOf(m.target) } };
            },
            [](const MidiCancel &) { return QJsonObject(); },
            [](const MidiEdit &m) { return withId(m.mapping); },
            [](const MidiRemove &m) {
                return QJsonObject{ { "id", m.id } };
            },
            [](const MidiFeedbackSwitch &m) {
                return QJsonObject{ { "device", m.device }, { "on", m.on } };
            },
            [](const SetOsc &m) { return toJson(m.settings); },
            [](const GetOsc &) { return QJsonObject(); },
            [](const SetWeb &m) { return toJson(m.settings); },
            [](const GetWeb &) { return QJsonObject(); },
            [](const WebAllow &m) { return QJsonObject{ { "id", m.id } }; },
            [](const WebRemove &m) { return QJsonObject{ { "id", m.id } }; },
            [](const SetWebColors &m) { return QJsonObject{ { "colors", toJson(m.colors) } }; },
            [](const SetCardControl &m) {
                return QJsonObject{ { "name", m.name }, { "value", m.value } };
            },
            [](const ForgetCardSettings &) { return QJsonObject(); },
        });
    if (numbers.n > 0)
        json["n"] = numbers.n;
    if (needsLayout(request))
        json["g"] = numbers.g;
    if (numbers.e > 0 && OfGesture::has(request))
        json["e"] = numbers.e;
    return compact(json);
}

std::optional<Request> parseRequest(const QByteArray &data, Numbers *numbers, QString *error)
{
    *numbers = {};
    const auto fail = [&](const QString &text) {
        *error = text;
        return std::nullopt;
    };

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(data, &parseError);
    if (parseError.error != QJsonParseError::NoError)
        return fail(QStringLiteral("Not valid JSON: ") + parseError.errorString());
    const QJsonObject json = document.object(); // empty for an array
    const QString type = json["t"].toString();
    const std::optional<qint64> counter = toCounter(json["n"]);
    if (!counter)
        return fail(QStringLiteral("The message's \"n\" is not a whole number from 0 up."));
    numbers->n = *counter;

    if (AboutLayout::has(type)) {
        const std::optional<qint64> g = toCounter(json["g"]);
        if (!g || !json.contains("g"))
            return fail(QStringLiteral("The message's \"g\" is missing or not a whole number from "
                                       "0 up. It is that of the state."));
        numbers->g = *g;
    }
    if (OfGesture::has(type)) {
        const std::optional<qint64> e = toCounter(json["e"]);
        if (!e)
            return fail(QStringLiteral("The message's \"e\" is not a whole number from 0 up."));
        numbers->e = *e;
    }

    if (type == kType<Hello>) {
        if (const auto version = toInt(json["v"]))
            return Hello{ *version };
    } else if (type == kType<SetParam>) {
        if (const auto change = toChange(json["p"].toString(), json["v"]))
            return SetParam{ change->id, change->value };
    } else if (type == kType<SetCell>) {
        const auto row = valueOf(kRows, json["row"].toString());
        const auto ch = toIndex(json["ch"]), out = toIndex(json["out"]);
        const auto gain = toNumber(json["v"]);
        if (row && ch && out && gain)
            return SetCell{ *row, *ch, *out, *gain };
    } else if (type == kType<RestoreSend>) {
        const auto row = valueOf(kRows, json["row"].toString());
        const auto ch = toIndex(json["ch"]), pair = toIndex(json["pair"]);
        const auto level = toNumber(json["level"]), pan = toNumber(json["pan"]);
        const auto partnerPan = toNumber(json["partnerPan"]);
        if (row && ch && pair && level && pan && (partnerPan || !json.contains("partnerPan")))
            return RestoreSend{ *row, *ch, *pair, { *level, *pan, partnerPan } };
    } else if (type == kType<Hold>) {
        const auto change = toChange(json["p"].toString(), json["v"]);
        if (change && numbers->e > 0)
            return Hold{ change->id, change->value };
    } else if (type == kType<ChannelName>) {
        if (const auto name = toChannelName(json))
            return *name;
    } else if (type == kType<SubscribeMeters>) {
        if (json["on"].isBool())
            return SubscribeMeters{ json["on"].toBool() };
    } else if (type == kType<SetRole>) {
        const auto pair = toIndex(json["pair"]);
        const auto role = roleFromName(json["role"].toString());
        if (pair && role)
            return SetRole{ *pair, *role };
    } else if (type == kType<SetTalkInput>) {
        if (const auto ch = toIndexOrNone(json["ch"]))
            return SetTalkInput{ *ch };
    } else if (type == kType<SetGroupMember>) {
        const auto kind = groupKindFromName(json["kind"].toString());
        const auto group = toIndex(json["group"], kGroups), ch = toIndex(json["ch"]);
        const auto row = valueOf(kRows, json["row"].toString());
        if (kind && group && row && ch && json["on"].isBool())
            return SetGroupMember{ *kind, *group, *row, *ch, json["on"].toBool() };
    } else if (type == kType<SnapshotAction>) {
        const auto slot = toIndex(json["slot"], kSnapshotSlots);
        const auto action = valueOf(kSnapshotActions, json["do"].toString());
        if (slot && action && (action != SnapshotAction::Rename || json["name"].isString()))
            return SnapshotAction{ *slot, *action, json["name"].toString() };
    } else if (type == kType<Undo>) {
        return Undo{};
    } else if (type == kType<Redo>) {
        return Redo{};
    } else if (type == kType<MidiLearn>) {
        if (const auto target = toTarget(json["p"]))
            return MidiLearn{ *target };
    } else if (type == kType<MidiCancel>) {
        return MidiCancel{};
    } else if (type == kType<MidiEdit>) {
        if (const auto mapping = toMapping(json))
            return MidiEdit{ *mapping };
    } else if (type == kType<MidiRemove>) {
        if (const auto id = toMappingId(json["id"]))
            return MidiRemove{ *id };
    } else if (type == kType<MidiFeedbackSwitch>) {
        const QString device = json["device"].toString();
        if (isMidiName(device) && json["on"].isBool())
            return MidiFeedbackSwitch{ device, json["on"].toBool() };
    } else if (type == kType<SetOsc>) {
        bool good = json["on"].isBool();
        const OscSettings settings = good ? oscFromJson(json, &good) : OscSettings();
        if (good)
            return SetOsc{ settings };
    } else if (type == kType<GetOsc>) {
        return GetOsc{};
    } else if (type == kType<SetWeb>) {
        bool good = json["on"].isBool();
        const WebSettings settings = good ? webFromJson(json, &good) : WebSettings();
        if (good)
            return SetWeb{ settings };
    } else if (type == kType<GetWeb>) {
        return GetWeb{};
    } else if (type == kType<WebAllow>) {
        if (const auto id = toInt(json["id"]))
            return WebAllow{ *id };
    } else if (type == kType<WebRemove>) {
        if (const auto id = toInt(json["id"]))
            return WebRemove{ *id };
    } else if (type == kType<SetWebColors>) {
        if (const auto colors = webColorsFromJson(json["colors"]))
            return SetWebColors{ *colors };
    } else if (type == kType<SetCardControl>) {
        const auto value = toInt(json["value"]);
        if (json["name"].isString() && value)
            return SetCardControl{ json["name"].toString(), *value };
    } else if (type == kType<ForgetCardSettings>) {
        return ForgetCardSettings{};
    } else {
        return fail(QStringLiteral("Unknown message type \"%1\".").arg(type.left(32)));
    }
    return fail(QStringLiteral("Something is missing or wrong in this \"%1\" message.").arg(type));
}

QByteArray buildEvent(const Event &event, qint64 ack)
{
    QJsonObject json = build(
        event, Overloaded{
            [](const State &m) { return toJson(m); },
            [](const Changed &m) {
                QJsonArray changes;
                for (const Change &change : m.changes)
                    changes.append(QJsonArray{ QString::fromStdString(toPath(change.id)),
                                               change.value });
                return QJsonObject{ { "c", changes } };
            },
            [](const ChannelName &m) { return toJson(m); },
            [](const Status &m) {
                QJsonObject status{ { "present", m.cardPresent },
                                    { "warnings", QJsonArray::fromStringList(m.warnings) } };
                if (m.speed)
                    status["speed"] = speedName(*m.speed);
                return status;
            },
            [](const Error &m) {
                QJsonObject error{ { "m", m.text } };
                if (m.version)
                    error["version"] = *m.version;
                return error;
            },
            [](const RolesEvent &m) { return toJson(m.roles); },
            [](const GroupsEvent &m) { return toJson(m.groups); },
            [](const SnapshotsEvent &m) { return toJson(m); },
            [](const HistoryEvent &m) { return toJson(m); },
            [](const MidiEvent &m) { return toJson(m); },
            [](const MidiLearnEvent &m) { return toJson(m); },
            [](const OscEvent &m) { return toJson(m); },
            [](const WebEvent &m) { return toJson(m); },
            [](const CardSettingsEvent &m) { return toJson(m); },
            [](const MidiWaitEvent &m) {
                return QJsonObject{ { "p", pathOf(m.id) },
                                    { "pos", m.position } };
            },
        });
    if (!std::holds_alternative<Status>(event) && !std::holds_alternative<Error>(event))
        json["ack"] = ack;
    return compact(json);
}

std::optional<Event> parseEvent(const QByteArray &data, qint64 *ack)
{
    const QJsonObject json = QJsonDocument::fromJson(data).object();
    const QString type = json["t"].toString();
    const std::optional<qint64> counter = toCounter(json["ack"]);
    if (!counter)
        return std::nullopt;
    if (ack)
        *ack = *counter;

    // The parsers return different types, so each result is converted.
    const auto event = [](const auto &message) {
        return message ? std::optional<Event>(*message) : std::nullopt;
    };
    if (type == kType<State>)
        return event(toState(json));
    if (type == kType<Changed>)
        return event(toChanged(json));
    if (type == kType<ChannelName>)
        return event(toChannelName(json));
    if (type == kType<Status>)
        return event(toStatus(json));
    if (type == kType<SnapshotsEvent>)
        return event(toSnapshots(json));
    if (type == kType<HistoryEvent>)
        return event(toHistory(json));
    if (type == kType<MidiEvent>)
        return event(toMidi(json));
    if (type == kType<OscEvent>)
        return event(toOsc(json));
    if (type == kType<WebEvent>)
        return event(toWeb(json));
    if (type == kType<CardSettingsEvent>)
        return event(toCardSettings(json));
    if (type == kType<MidiLearnEvent>)
        return event(toMidiLearn(json));
    if (type == kType<MidiWaitEvent>)
        return event(toMidiWait(json));
    if (type == kType<RolesEvent>)
        if (const auto roles = toRoles(json))
            return RolesEvent{ *roles };
    if (type == kType<GroupsEvent>)
        if (const auto groups = toGroups(json))
            return GroupsEvent{ *groups };
    if (type == kType<Error> && json["m"].isString())
        return Error{ json["m"].toString(),
                      json["version"].isDouble() ? std::optional(json["version"].toInt())
                                                 : std::nullopt };
    return std::nullopt;
}

QByteArray encodeMeters(std::span<const float> peak, std::span<const float> rms,
                        std::span<const uint8_t> over)
{
    Q_ASSERT(peak.size() == rms.size() && peak.size() == over.size());
    const qsizetype n = qsizetype(peak.size());
    QByteArray payload(n * 9, Qt::Uninitialized);
    char *out = payload.data();
    qToLittleEndian<float>(peak.data(), n, out);
    qToLittleEndian<float>(rms.data(), n, out + 4 * n);
    std::copy(over.begin(), over.end(), out + 8 * n);
    return payload;
}

bool decodeMeters(QByteArrayView payload, std::vector<float> &peak, std::vector<float> &rms,
                  std::vector<uint8_t> &over)
{
    if (payload.size() % 9 != 0)
        return false;
    const qsizetype n = payload.size() / 9;
    peak.resize(size_t(n));
    rms.resize(size_t(n));
    qFromLittleEndian<float>(payload.data(), n, peak.data());
    qFromLittleEndian<float>(payload.data() + 4 * n, n, rms.data());
    over.assign(payload.begin() + 8 * n, payload.end());
    return true;
}

} // namespace hdsp
