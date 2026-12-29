// SPDX-License-Identifier: GPL-2.0-or-later
#include "osc/address.h"

#include "core/control_value.h"
#include "core/gain.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace hdsp::osc {
namespace {

constexpr double kOffDb = -144.0;
constexpr double kPositionMargin = 0.001, kDbMargin = 0.05; // for rounding
constexpr std::string_view kDbEnd = "/db", kSend = "/send/";

Unit mainUnit(Kind kind)
{
    const ControlShape shape = shapeOf(kind);
    return shape == ControlShape::Level ? Unit::Position : shape == ControlShape::Pan ? Unit::Pan : Unit::Switch;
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
    case Unit::Position: return float(positionOf(target.id, value));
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
