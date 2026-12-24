// SPDX-License-Identifier: GPL-2.0-or-later
// OSC addresses and values of the mixer's controls.
#pragma once

#include "core/mixer.h"
#include "core/param.h"
#include "osc/packet.h"

#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace hdsp::osc {

// How a value is given: 0..1 along the fader, in dB, 0 (left) to 1 (right), or 0 and 1.
enum class Unit { Position, Db, Pan, Switch };

// All controls of a kind. Numbers in the address are <n> and <pair>.
struct Entry {
    Kind kind;
    Unit unit;
    std::string_view address, range, text;
};
std::span<const Entry> table();

struct Address {
    ParamId id;
    Unit unit;
    auto operator<=>(const Address &) const = default;
};

// "main" and "phones1" to "phones4" can stand for the number of the pair that has
// this role. nullopt if none has, or if there is no such address.
std::optional<Address> parseAddress(std::string_view, const Roles &);
std::string addressOf(const Address &); // with the pair's number

Argument toArgument(const Address &, double value);
// For Mixer::set. nullopt for what is no number, and for what is out of range: that is
// meant for another scale, and must not become the loudest value.
std::optional<double> toValue(const Address &, const Argument &);

} // namespace hdsp::osc
