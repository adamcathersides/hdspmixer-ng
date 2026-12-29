// SPDX-License-Identifier: GPL-2.0-or-later
// Names every mixer control: as a ParamId in code, as a path elsewhere.
#pragma once

#include <compare>
#include <optional>
#include <string>
#include <string_view>

namespace hdsp {

enum class Row { Input, Playback, Output };
enum class Kind { SendLevel, SendPan, Mute, Solo, Link, OutputLevel, MuteMaster, SoloMaster,
                  Dim, DimLevel, Mono, SpeakerB, Talkback, TalkbackLevel,
                  FaderGroup, MuteGroup, SoloGroup };

std::string_view rowName(Row); // as in paths: "input", "playback" or "output"
std::optional<Row> parseRow(std::string_view);

inline constexpr int kGroups = 4; // of each kind

// Whether a saved mix or a snapshot holds it. The others are about listening
// and working, whatever the mix.
bool isMixControl(Kind);
// Whether it belongs to a strip. The others exist without strips, too.
bool isStripControl(Kind);

// ch is the strip and pair the output pair, both 0-based (1-based in paths).
// For a group switch ch is the group.
// Fields a kind does not use stay 0.
struct ParamId {
    Kind kind;
    Row row{};
    int ch = 0;
    int pair = 0;
    auto operator<=>(const ParamId &) const = default;
};

// Whether some card could have this control: the kind exists on that row and
// unused fields are 0. Upper limits depend on the card; see Mixer::get.
bool isValid(const ParamId &);

// E.g. "/input/3/send/2/level". Empty for an invalid id.
std::string toPath(const ParamId &);
// Exact inverse of toPath; nullopt for anything toPath does not produce.
std::optional<ParamId> fromPath(std::string_view);
// Removes and returns the text up to the next '/'; the '/' goes too.
std::string_view takeSegment(std::string_view &rest);

} // namespace hdsp
