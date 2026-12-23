// SPDX-License-Identifier: GPL-2.0-or-later
#include "midi/mapping.h"

#include <cmath>
#include <tuple>

namespace hdsp {
namespace {

template<typename T>
struct Named {
    T value;
    const char *name;
};

constexpr Named<SourceType> kTypes[] = {
    { SourceType::Cc, "cc" },
    { SourceType::Cc14, "cc14" },
    { SourceType::PitchBend, "pitchbend" },
    { SourceType::Note, "note" },
};
constexpr Named<Pickup> kPickups[] = {
    { Pickup::Soft, "soft" },
    { Pickup::Jump, "jump" },
};
constexpr Named<Encoder> kEncoders[] = {
    { Encoder::Absolute, "absolute" },
    { Encoder::TwosComplement, "twosComplement" },
    { Encoder::Offset, "offset" },
    { Encoder::SignBit, "signBit" },
    { Encoder::SignBitReversed, "signBitReversed" },
};
constexpr Named<ButtonMode> kButtons[] = {
    { ButtonMode::Toggle, "toggle" },
    { ButtonMode::Follow, "follow" },
};

template<typename T, size_t N>
QString nameOf(const Named<T> (&table)[N], T value)
{
    for (const Named<T> &entry : table)
        if (entry.value == value)
            return QLatin1String(entry.name);
    return {};
}

template<typename T, size_t N>
std::optional<T> valueOf(const Named<T> (&table)[N], const QJsonValue &name)
{
    for (const Named<T> &entry : table)
        if (name.isString() && name.toString() == QLatin1String(entry.name))
            return entry.value;
    return std::nullopt;
}

// Leaves the option alone if there is none. False if it is wrong.
template<typename T, size_t N>
bool readOption(const Named<T> (&table)[N], const QJsonValue &name, T &option)
{
    const std::optional<T> value = valueOf(table, name);
    option = value.value_or(option);
    return value || name.isUndefined();
}

std::optional<int> wholeNumber(const QJsonValue &value, int lowest, int highest)
{
    const double number = value.toDouble(-1.0);
    if (!(number >= lowest && number <= highest) || number != std::trunc(number))
        return std::nullopt;
    return int(number);
}

} // namespace

bool MidiSource::operator<(const MidiSource &other) const
{
    return std::tie(device, type, channel, number)
        < std::tie(other.device, other.type, other.channel, other.number);
}

bool isMidiName(const QString &name)
{
    return !name.isEmpty() && name.size() <= kMaxMidiName;
}

QJsonObject toJson(const Mapping &mapping, OptionsInJson which)
{
    const MidiSource &source = mapping.source;
    QJsonObject json{ { QLatin1String("device"), source.device },
                      { QLatin1String("type"), nameOf(kTypes, source.type) },
                      { QLatin1String("channel"), source.channel + 1 },
                      { QLatin1String("target"), mapping.target } };
    if (source.type != SourceType::PitchBend)
        json[QLatin1String("number")] = source.number;

    const MappingOptions &options = mapping.options;
    const bool all = which == OptionsInJson::All;
    if (all || options.pickup != Pickup{})
        json[QLatin1String("pickup")] = nameOf(kPickups, options.pickup);
    if (all || options.encoder != Encoder{})
        json[QLatin1String("encoder")] = nameOf(kEncoders, options.encoder);
    if (all || options.button != ButtonMode{})
        json[QLatin1String("button")] = nameOf(kButtons, options.button);
    return json;
}

std::optional<Mapping> mappingFromJson(const QJsonObject &json)
{
    const QString device = json[QLatin1String("device")].toString();
    const QString target = json[QLatin1String("target")].toString();
    const auto type = valueOf(kTypes, json[QLatin1String("type")]);
    const auto channel = wholeNumber(json[QLatin1String("channel")], 1, 16);
    const auto number = type == SourceType::PitchBend
        ? std::optional(0)
        : wholeNumber(json[QLatin1String("number")], 0, type == SourceType::Cc14 ? 31 : 127);
    MappingOptions options;
    if (!isMidiName(device) || !isMidiName(target) || !type || !channel || !number
        || !readOption(kPickups, json[QLatin1String("pickup")], options.pickup)
        || !readOption(kEncoders, json[QLatin1String("encoder")], options.encoder)
        || !readOption(kButtons, json[QLatin1String("button")], options.button))
        return std::nullopt;
    return Mapping{ 0, { device, *type, *channel - 1, *number }, target, options };
}

} // namespace hdsp
