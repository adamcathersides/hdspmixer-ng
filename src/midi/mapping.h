// SPDX-License-Identifier: GPL-2.0-or-later
// Which knob or button is for what, and that as JSON. A source can have several
// targets, and a target several sources.
#pragma once

#include <QJsonObject>
#include <QString>

#include <optional>
#include <set>
#include <vector>

namespace hdsp {

// Cc14 is a control change with its lower half at the number 32 higher.
enum class SourceType { Cc, Cc14, PitchBend, Note };
struct MidiSource {
    QString device;
    SourceType type;
    int channel; // 0..15
    int number;  // 0..127, for Cc14 0..31, for pitch bend 0
    bool operator==(const MidiSource &) const = default;
    bool operator<(const MidiSource &) const;
};

// How a knob that knows its position gets hold of a level or pan
enum class Pickup { Soft, Jump };
// What a control change says. All but the first are for endless knobs, and tell how
// far that was turned:
enum class Encoder {
    Absolute,
    TwosComplement,  // up 1, 2, ...; down 127, 126, ...
    Offset,          // up 65, 66, ...; down 63, 62, ...
    SignBit,         // up 1, 2, ...; down 65, 66, ...
    SignBitReversed, // up 65, 66, ...; down 1, 2, ...
};
// Whether a press changes a switch, or the switch is on while the button is held.
// Talkback and actions have no choice.
enum class ButtonMode { Toggle, Follow };
struct MappingOptions {
    Pickup pickup{};
    Encoder encoder{};
    ButtonMode button{};
    bool operator==(const MappingOptions &) const = default;
};

struct Mapping {
    int id; // from 1
    MidiSource source;
    QString target; // see controlKey; also actions
    MappingOptions options = {};
    bool operator==(const Mapping &) const = default;
};
struct MidiSetup {
    std::vector<Mapping> mappings;
    std::set<QString> silent = {}; // devices that get no feedback
    bool operator==(const MidiSetup &) const = default;
};

inline constexpr int kMaxMappings = 1024;
// Of a device's name and of a target, in UTF-16 units.
inline constexpr int kMaxMidiName = 256;
bool isMidiName(const QString &); // neither empty nor too long

// The same in the protocol and in the file, but for the id, which is left to them:
// {"device":"Knob box: MIDI 1","type":"cc","channel":1,"number":7,
//  "target":"/input/adat1.3/send/adat2.7/level",
//  "pickup":"soft","encoder":"absolute","button":"toggle"}
// Types: cc, cc14, pitchbend, note. Pickup: soft, jump. Encoder: absolute,
// twosComplement, offset, signBit, signBitReversed. Button: toggle, follow.
// The channel is 1-based there. Pitch bend has no number.
enum class OptionsInJson { All, NotDefault };
QJsonObject toJson(const Mapping &, OptionsInJson = OptionsInJson::All);
// Options that are missing get the default. The id is 0. nullopt if anything else is
// missing or wrong. Whether there is such a target is not looked at.
std::optional<Mapping> mappingFromJson(const QJsonObject &);

} // namespace hdsp
