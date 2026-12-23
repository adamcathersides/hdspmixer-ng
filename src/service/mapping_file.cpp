// SPDX-License-Identifier: GPL-2.0-or-later
#include "service/mapping_file.h"

namespace hdsp {
namespace {

constexpr int kVersion = 1;

} // namespace

MappingFile::MappingFile(const QString &path)
    : file_(path, kVersion, [](const QJsonObject &) { return true; })
{
}

MidiSetup MappingFile::load(QString *)
{
    return {};
}

bool MappingFile::save(const MidiSetup &)
{
    return false;
}

} // namespace hdsp
