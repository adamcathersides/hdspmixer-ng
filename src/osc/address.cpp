// SPDX-License-Identifier: GPL-2.0-or-later
#include "osc/address.h"

#include "core/gain.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace hdsp::osc {
namespace {

constexpr double kOffDb = -144.0;
constexpr double kPositionMargin = 0.001, kDbMargin = 0.05; // for rounding
constexpr std::string_view kDbEnd = "/db", kSend = "/send/";

constexpr std::string_view kSendRange = "0 to 1; 1 is +6 dB, 0.785 is 0 dB";
constexpr std::string_view kOutputRange = "0 to 1; 1 is 0 dB";
constexpr std::string_view kSendDb = "-144 (off) to 6", kOutputDb = "-144 (off) to 0";
constexpr std::string_view kPanRange = "0 left, 0.5 centre, 1 right", kSwitchRange = "0 or 1";

constexpr Entry kTable[] = {
    { Kind::SendLevel, Unit::Position, "/input/<n>/send/<pair>/level", kSendRange, "Level of an input in an output pair" },
    { Kind::SendLevel, Unit::Db, "/input/<n>/send/<pair>/level/db", kSendDb, "The same in dB" },
    { Kind::SendPan, Unit::Pan, "/input/<n>/send/<pair>/pan", kPanRange, "Pan of an input in an output pair" },
    { Kind::Mute, Unit::Switch, "/input/<n>/mute", kSwitchRange, "Mute an input" },
    { Kind::Solo, Unit::Switch, "/input/<n>/solo", kSwitchRange, "Solo an input" },
    { Kind::Link, Unit::Switch, "/input/<n>/link", kSwitchRange, "Link an input with its partner" },
    { Kind::SendLevel, Unit::Position, "/playback/<n>/send/<pair>/level", kSendRange, "Level of a playback in an output pair" },
    { Kind::SendLevel, Unit::Db, "/playback/<n>/send/<pair>/level/db", kSendDb, "The same in dB" },
    { Kind::SendPan, Unit::Pan, "/playback/<n>/send/<pair>/pan", kPanRange, "Pan of a playback in an output pair" },
    { Kind::Mute, Unit::Switch, "/playback/<n>/mute", kSwitchRange, "Mute a playback" },
    { Kind::Solo, Unit::Switch, "/playback/<n>/solo", kSwitchRange, "Solo a playback" },
    { Kind::Link, Unit::Switch, "/playback/<n>/link", kSwitchRange, "Link a playback with its partner" },
    { Kind::OutputLevel, Unit::Position, "/output/<n>/level", kOutputRange, "Level of an output" },
    { Kind::OutputLevel, Unit::Db, "/output/<n>/level/db", kOutputDb, "The same in dB" },
    { Kind::Link, Unit::Switch, "/output/<n>/link", kSwitchRange, "Link an output with its partner" },
    { Kind::MuteMaster, Unit::Switch, "/master/mute", kSwitchRange, "Whether mutes count" },
    { Kind::SoloMaster, Unit::Switch, "/master/solo", kSwitchRange, "Whether solos count" },
    { Kind::Dim, Unit::Switch, "/master/dim", kSwitchRange, "Dim Main and Speaker B" },
    { Kind::DimLevel, Unit::Position, "/master/dimLevel", kOutputRange, "How loud they are then" },
    { Kind::DimLevel, Unit::Db, "/master/dimLevel/db", kOutputDb, "The same in dB" },
    { Kind::Mono, Unit::Switch, "/master/mono", kSwitchRange, "Main and Speaker B in mono" },
    { Kind::SpeakerB, Unit::Switch, "/master/speakerB", kSwitchRange, "Speaker B in place of Main" },
    { Kind::Talkback, Unit::Switch, "/talkback/on", kSwitchRange, "Talk to the phones" },
    { Kind::TalkbackLevel, Unit::Position, "/talkback/level", kOutputRange, "How loud talkback is" },
    { Kind::TalkbackLevel, Unit::Db, "/talkback/level/db", kOutputDb, "The same in dB" },
    { Kind::FaderGroup, Unit::Switch, "/group/fader/<n>", kSwitchRange, "Whether a fader group is on" },
    { Kind::MuteGroup, Unit::Switch, "/group/mute/<n>", kSwitchRange, "Mutes the channels of a mute group" },
    { Kind::SoloGroup, Unit::Switch, "/group/solo/<n>", kSwitchRange, "Whether a solo group is on" },
};

Unit mainUnit(Kind kind)
{
    switch (kind) {
    case Kind::SendLevel:
    case Kind::OutputLevel:
    case Kind::DimLevel:
    case Kind::TalkbackLevel: return Unit::Position;
    case Kind::SendPan: return Unit::Pan;
    default: return Unit::Switch;
    }
}

int pairWithRole(std::string_view name, const Roles &roles)
{
    if (name == "main")
        return roles.main;
    constexpr std::string_view phones[] = { "phones1", "phones2", "phones3", "phones4" };
    for (size_t i = 0; i < std::size(phones); ++i)
        if (name == phones[i])
            return roles.phones[i];
    return -1;
}

} // namespace

std::span<const Entry> table()
{
    return kTable;
}

std::optional<Address> parseAddress(std::string_view address, const Roles &roles)
{
    const bool db = address.ends_with(kDbEnd);
    if (db)
        address.remove_suffix(kDbEnd.size());
    std::string path(address);
    if (const size_t send = path.find(kSend); send != std::string::npos) {
        const size_t start = send + kSend.size();
        const size_t length = std::min(path.find('/', start), path.size()) - start;
        if (const int pair = pairWithRole(std::string_view(path).substr(start, length), roles); pair >= 0)
            path.replace(start, length, std::to_string(pair + 1));
    }
    const std::optional<ParamId> id = fromPath(path);
    if (!id)
        return std::nullopt;
    const Unit unit = mainUnit(id->kind);
    if (db && unit != Unit::Position)
        return std::nullopt;
    return Address{ *id, db ? Unit::Db : unit };
}

std::string addressOf(const Address &target)
{
    std::string address = toPath(target.id);
    if (target.unit == Unit::Db)
        address += kDbEnd;
    return address;
}

Argument toArgument(const Address &target, double value)
{
    switch (target.unit) {
    case Unit::Position:
        return float(target.id.kind == Kind::SendLevel ? levelToPos(value) : outputToPos(value));
    case Unit::Db: return float(std::max(levelToDb(value), kOffDb));
    case Unit::Pan: return float(value);
    case Unit::Switch: break;
    }
    return int32_t(value >= 0.5);
}

std::optional<double> toValue(const Address &target, const Argument &argument)
{
    const std::optional<double> given = number(argument);
    if (!given)
        return std::nullopt;
    if (target.unit == Unit::Switch)
        return *given >= 0.5 ? 1.0 : 0.0;
    if (std::holds_alternative<bool>(argument))
        return std::nullopt; // "true" is no level, least of all the highest
    const bool send = target.id.kind == Kind::SendLevel;
    if (target.unit == Unit::Db) {
        const double top = send ? kMaxLevel : 1.0;
        if (*given > levelToDb(top) + kDbMargin)
            return std::nullopt;
        return *given <= kOffDb ? 0.0 : std::min(dbToLevel(*given), top);
    }
    if (*given < -kPositionMargin || *given > 1.0 + kPositionMargin)
        return std::nullopt;
    const double position = std::clamp(*given, 0.0, 1.0);
    return target.unit == Unit::Pan ? position : send ? posToLevel(position) : posToOutput(position);
}

} // namespace hdsp::osc
