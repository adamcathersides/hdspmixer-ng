// SPDX-License-Identifier: GPL-2.0-or-later
// Keeps the MIDI mappings of one card in a file beside that of its mix:
// {"version":1,"mappings":[...],"silentDevices":["Knob box: MIDI 1"]}
// The mappings are as in toJson, with the options that are not the default.
#pragma once

#include "midi/mapping.h"
#include "service/json_file.h"

#include <QString>

namespace hdsp {

class MappingFile {
public:
    explicit MappingFile(const QString &path);
    // Empty if there is no file or a bad one; see JsonFile::load. Ids count from 1.
    MidiSetup load(QString *warning);
    bool save(const MidiSetup &);

private:
    JsonFile file_;
};

} // namespace hdsp
