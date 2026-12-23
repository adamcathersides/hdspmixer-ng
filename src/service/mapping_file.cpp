// SPDX-License-Identifier: GPL-2.0-or-later
#include "service/mapping_file.h"

#include <QJsonArray>

#include <optional>

namespace hdsp {
namespace {

constexpr int kVersion = 1;
constexpr QLatin1String kMappings("mappings"), kSilent("silentDevices");

// nullopt if anything is wrong. A target that the mixer does not know is not: a later
// version or another sample rate may have it.
std::optional<MidiSetup> setupFrom(const QJsonObject &json)
{
    const QJsonValue mappings = json[kMappings], silent = json[kSilent];
    if (!(mappings.isArray() || mappings.isUndefined())
        || !(silent.isArray() || silent.isUndefined())
        || mappings.toArray().size() > kMaxMappings)
        return std::nullopt;
    MidiSetup setup;
    for (const QJsonValue &entry : mappings.toArray()) {
        std::optional<Mapping> mapping = mappingFromJson(entry.toObject());
        if (!mapping)
            return std::nullopt;
        mapping->id = int(setup.mappings.size()) + 1;
        setup.mappings.push_back(*mapping);
    }
    for (const QJsonValue &name : silent.toArray()) {
        if (!isMidiName(name.toString()))
            return std::nullopt;
        setup.silent.insert(name.toString());
    }
    return setup;
}

} // namespace

MappingFile::MappingFile(const QString &path)
    : file_(path, kVersion, [](const QJsonObject &json) { return setupFrom(json).has_value(); })
{
}

MidiSetup MappingFile::load(QString *warning)
{
    const std::optional<QJsonObject> json = file_.load(warning);
    return json ? setupFrom(*json).value_or(MidiSetup{}) : MidiSetup{};
}

bool MappingFile::save(const MidiSetup &setup)
{
    QJsonArray mappings, silent;
    for (const Mapping &mapping : setup.mappings)
        mappings.append(toJson(mapping, OptionsInJson::NotDefault));
    for (const QString &name : setup.silent)
        silent.append(name);
    const QJsonObject json{ { kMappings, mappings }, { kSilent, silent } };
    return setupFrom(json) && file_.save(json); // never one that load would refuse
}

} // namespace hdsp
