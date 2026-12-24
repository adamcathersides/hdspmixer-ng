// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/param.h"

#include <charconv>
#include <utility>

namespace hdsp {
namespace {

// The controls that there is only one of.
constexpr std::pair<Kind, std::string_view> kSingles[] = {
    { Kind::MuteMaster, "/master/mute" },   { Kind::SoloMaster, "/master/solo" },
    { Kind::Dim, "/master/dim" },           { Kind::DimLevel, "/master/dimLevel" },
    { Kind::Mono, "/master/mono" },         { Kind::SpeakerB, "/master/speakerB" },
    { Kind::Talkback, "/talkback/on" },     { Kind::TalkbackLevel, "/talkback/level" },
};
// The group's number follows.
constexpr std::pair<Kind, std::string_view> kGroupPaths[] = {
    { Kind::FaderGroup, "/group/fader/" },
    { Kind::MuteGroup, "/group/mute/" },
    { Kind::SoloGroup, "/group/solo/" },
};

constexpr std::string_view rowName(Row row)
{
    switch (row) {
    case Row::Input: return "input";
    case Row::Playback: return "playback";
    case Row::Output: return "output";
    }
    return {};
}

// Removes and returns the text up to the next '/'; the '/' goes too.
std::string_view takeSegment(std::string_view &rest)
{
    const size_t slash = rest.find('/');
    const std::string_view segment = rest.substr(0, slash);
    rest = slash == std::string_view::npos ? std::string_view() : rest.substr(slash + 1);
    return segment;
}

// "1" gives 0. Signs, leading zeros and trailing text are errors.
std::optional<int> parseIndex(std::string_view text)
{
    if (text.empty() || text.front() < '1' || text.front() > '9')
        return std::nullopt;
    int number = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), number);
    if (error != std::errc() || end != text.data() + text.size())
        return std::nullopt;
    return number - 1;
}

std::optional<Row> parseRow(std::string_view text)
{
    for (Row row : { Row::Input, Row::Playback, Row::Output })
        if (text == rowName(row))
            return row;
    return std::nullopt;
}

} // namespace

bool isMixControl(Kind kind)
{
    return isStripControl(kind) || kind == Kind::MuteMaster || kind == Kind::SoloMaster;
}

bool isStripControl(Kind kind)
{
    switch (kind) {
    case Kind::SendLevel:
    case Kind::SendPan:
    case Kind::Mute:
    case Kind::Solo:
    case Kind::Link:
    case Kind::OutputLevel: return true;
    case Kind::MuteMaster:
    case Kind::SoloMaster:
    case Kind::Dim:
    case Kind::DimLevel:
    case Kind::Mono:
    case Kind::SpeakerB:
    case Kind::Talkback:
    case Kind::TalkbackLevel:
    case Kind::FaderGroup:
    case Kind::MuteGroup:
    case Kind::SoloGroup: break;
    }
    return false;
}

bool isValid(const ParamId &id)
{
    if (id.ch < 0 || id.pair < 0)
        return false;
    switch (id.kind) {
    case Kind::SendLevel:
    case Kind::SendPan: return id.row != Row::Output;
    case Kind::Mute:
    case Kind::Solo: return id.row != Row::Output && id.pair == 0;
    case Kind::Link: return id.pair == 0;
    case Kind::OutputLevel: return id.row == Row::Output && id.pair == 0;
    case Kind::MuteMaster:
    case Kind::SoloMaster:
    case Kind::Dim:
    case Kind::DimLevel:
    case Kind::Mono:
    case Kind::SpeakerB:
    case Kind::Talkback:
    case Kind::TalkbackLevel: return id == ParamId{ id.kind };
    case Kind::FaderGroup:
    case Kind::MuteGroup:
    case Kind::SoloGroup: return id.ch < kGroups && id == ParamId{ id.kind, {}, id.ch };
    }
    return false;
}

std::string toPath(const ParamId &id)
{
    if (!isValid(id))
        return {};
    for (const auto &[kind, path] : kSingles)
        if (id.kind == kind)
            return std::string(path);
    for (const auto &[kind, path] : kGroupPaths)
        if (id.kind == kind)
            return std::string(path) + std::to_string(id.ch + 1);

    std::string path = "/";
    path += rowName(id.row);
    path += '/';
    path += std::to_string(id.ch + 1);
    if (id.kind == Kind::SendLevel || id.kind == Kind::SendPan) {
        path += "/send/";
        path += std::to_string(id.pair + 1);
    }
    switch (id.kind) {
    case Kind::SendLevel:
    case Kind::OutputLevel: path += "/level"; break;
    case Kind::SendPan: path += "/pan"; break;
    case Kind::Mute: path += "/mute"; break;
    case Kind::Solo: path += "/solo"; break;
    case Kind::Link: path += "/link"; break;
    default: break; // handled above
    }
    return path;
}

std::optional<ParamId> fromPath(std::string_view path)
{
    for (const auto &[kind, single] : kSingles)
        if (path == single)
            return ParamId{ kind };
    for (const auto &[kind, prefix] : kGroupPaths) {
        if (!path.starts_with(prefix))
            continue;
        const std::optional<int> group = parseIndex(path.substr(prefix.size()));
        return group && *group < kGroups ? std::optional(ParamId{ kind, {}, *group }) : std::nullopt;
    }

    if (!path.starts_with('/'))
        return std::nullopt;
    path.remove_prefix(1);
    const std::optional<Row> row = parseRow(takeSegment(path));
    const std::optional<int> ch = parseIndex(takeSegment(path));
    if (!row || !ch)
        return std::nullopt;

    ParamId id{ Kind::Mute, *row, *ch };
    if (path.starts_with("send/")) {
        takeSegment(path);
        const std::optional<int> pair = parseIndex(takeSegment(path));
        if (!pair)
            return std::nullopt;
        id.pair = *pair;
        if (path == "level")
            id.kind = Kind::SendLevel;
        else if (path == "pan")
            id.kind = Kind::SendPan;
        else
            return std::nullopt;
    } else if (path == "mute") {
        id.kind = Kind::Mute;
    } else if (path == "solo") {
        id.kind = Kind::Solo;
    } else if (path == "link") {
        id.kind = Kind::Link;
    } else if (path == "level") {
        id.kind = Kind::OutputLevel;
    } else {
        return std::nullopt;
    }
    return isValid(id) ? std::optional(id) : std::nullopt;
}

} // namespace hdsp
