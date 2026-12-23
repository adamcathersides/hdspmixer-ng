// SPDX-License-Identifier: GPL-2.0-or-later
#include "midi/learn.h"

#include <algorithm>
#include <utility>

namespace hdsp {
namespace {

// A button's two values are at least this far apart. A knob that is turned from 64
// down is none.
constexpr int kButtonTravel = 64;

// The two halves of a 14-bit value come at most so long after each other.
constexpr qint64 kPairMs = 5;

constexpr int kMaxTurn = 15; // steps in one message
constexpr int kEnoughRepeats = 2; // to take a knob for an endless one that turns one way

// Which way of which mode the value of an endless knob can be: the number beside it that no
// such knob sends, or 63 and 65 around 64. -1 for other values.
int sideOf(int value)
{
    if (value >= 1 && value <= kMaxTurn)
        return 0;
    if (value >= 128 - kMaxTurn)
        return 128;
    if (value >= 64 - kMaxTurn && value < 64)
        return 63;
    return value > 64 && value <= 64 + kMaxTurn ? 65 : -1;
}

bool isEndlessValue(int value)
{
    return sideOf(value) >= 0;
}

// These choose what a data entry is for, and are sent before each.
bool isParameterNumber(const MidiMessage &message)
{
    return message.type == MidiMessage::ControlChange && message.number >= 98 && message.number <= 101;
}


} // namespace

int encoderSteps(Encoder encoder, int value)
{
    const auto from = [&](int zero) {
        const int steps = value - zero;
        return steps >= -kMaxTurn && steps <= kMaxTurn ? steps : 0;
    };
    const int low = value <= kMaxTurn ? value : 0; // 1 to 15
    const int high = value > 64 ? from(64) : 0;    // 65 to 79
    switch (encoder) {
    case Encoder::Absolute: break;
    case Encoder::TwosComplement: return value > 64 ? from(128) : low;
    case Encoder::Offset: return from(64);
    case Encoder::SignBit: return low - high;
    case Encoder::SignBitReversed: return high - low;
    }
    return 0;
}

std::optional<Learned> SourceFinder::hear(const MidiInput &input)
{
    if (isParameterNumber(input.message))
        return std::nullopt;
    const bool knob = shape_ == ControlShape::Level || shape_ == ControlShape::Pan;
    return knob ? hearKnob(input) : hearButton(input);
}

std::optional<Learned> SourceFinder::hearKnob(const MidiInput &input)
{
    const MidiMessage &message = input.message;
    if (message.type == MidiMessage::PitchBend) {
        const MidiSource source{ input.device, SourceType::PitchBend, message.channel, 0 };
        std::set<int> &values = heard_[source].values;
        values.insert(message.value);
        return values.size() > 1 ? std::optional(Learned{ source }) : std::nullopt;
    }
    if (message.type != MidiMessage::ControlChange)
        return std::nullopt;
    if (const std::optional<Learned> learned = hearHalf(input))
        return learned;
    const MidiSource source{ input.device, SourceType::Cc, message.channel, message.number };
    const MidiSource upper{ input.device, SourceType::Cc, message.channel, message.number - 32 };
    Heard &heard = heard_[source];
    const auto pair = heard_.find(upper);
    if (heard.paired || (message.number >= 32 && pair != heard_.end() && pair->second.paired)) {
        heard.last = message.value;
        return std::nullopt; // the other half will tell
    }
    std::set<int> &values = heard.values;
    values.insert(message.value);
    heard.repeats += message.value == heard.last;
    heard.last = message.value;

    if (std::all_of(values.begin(), values.end(), isEndlessValue)) {
        // Only what was turned both ways, by single steps, tells the mode: a wrong one could
        // raise the level whichever way the knob is turned. Until then this can also be a
        // normal knob, which soon sends other values.
        const auto turned = [&](int up, int down) {
            return heard.repeats > 0 && values.contains(up) && values.contains(down);
        };
        const auto endless = [&](Encoder encoder) { return Learned{ source, { .encoder = encoder } }; };
        if (turned(1, 127))
            return endless(Encoder::TwosComplement);
        if (turned(65, 63))
            return endless(Encoder::Offset);
        if (turned(1, 65)) // or the other way round, which cannot be told
            return endless(Encoder::SignBit);
        const auto sameSide = [&](int value) { return sideOf(value) == sideOf(*values.begin()); };
        oneWay_ |= heard.repeats >= kEnoughRepeats && std::all_of(values.begin(), values.end(), sameSide);
        return std::nullopt;
    }
    const bool likeButton =
        values.size() == 2 && *values.begin() == 0 && *values.rbegin() >= kButtonTravel;
    if (values.size() < 2 || likeButton)
        return std::nullopt;
    return Learned{ source };
}

// Decides when a lower half arrives.
std::optional<Learned> SourceFinder::hearHalf(const MidiInput &input)
{
    const MidiMessage &message = input.message;
    const std::optional<MidiInput> before = std::exchange(before_, input);
    if (message.number < 32 || message.number > 63)
        return std::nullopt;
    const int number = message.number - 32;
    const auto upper = heard_.find({ input.device, SourceType::Cc, message.channel, number });
    if (upper == heard_.end())
        return std::nullopt;
    Heard &heard = upper->second;
    heard.paired |= before && before->port == input.port && before->message.channel == message.channel
        && before->message.number == number && input.atMs - before->atMs <= kPairMs;
    if (!heard.paired)
        return std::nullopt;
    const int value = heard.last << 7 | message.value;
    if (heard.first < 0)
        heard.first = value;
    if (heard.first == value)
        return std::nullopt;
    return Learned{ { input.device, SourceType::Cc14, message.channel, number } };
}

std::optional<Learned> SourceFinder::hearButton(const MidiInput &input)
{
    const MidiMessage &message = input.message;
    const int value = message.value;
    if (message.type == MidiMessage::PitchBend)
        return std::nullopt;
    if (message.type == MidiMessage::ControlChange) {
        const MidiSource source{ input.device, SourceType::Cc, message.channel, message.number };
        std::set<int> &pressed = heard_[source].pressed;
        if (value >= 64)
            pressed.insert(value);
        else if (pressed.size() == 1 && *pressed.begin() - value >= kButtonTravel)
            return Learned{ source };
        else if (!pressed.empty())
            pressed.insert(value); // a knob on its way
        return std::nullopt;
    }
    const MidiSource source{ input.device, SourceType::Note, message.channel, message.number };
    Heard &heard = heard_[source];
    const bool down = message.type == MidiMessage::NoteOn && value > 0;
    const bool released = heard.down && !down;
    heard.down = down;
    if (shape_ == ControlShape::Hold ? released : down)
        return Learned{ source };
    return std::nullopt;
}

} // namespace hdsp
