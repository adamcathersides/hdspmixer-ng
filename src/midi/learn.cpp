// SPDX-License-Identifier: GPL-2.0-or-later
#include "midi/learn.h"

namespace hdsp {

std::optional<Learned> SourceFinder::hear(const MidiInput &)
{
    return std::nullopt;
}

} // namespace hdsp
