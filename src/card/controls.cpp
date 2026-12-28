// SPDX-License-Identifier: GPL-2.0-or-later
#include "card/controls.h"

#include <algorithm>

namespace hdsp {
namespace {

constexpr KnownControl kKnown[] = {
    { "Sample Clock Source", true },
    { "Preferred Sync Reference", true },
    { "IEC958 Input Connector", true },
    { "IEC958 Output also on ADAT1", true },
    { "IEC958 Professional Bit", true },
    { "IEC958 Emphasis Bit", true },
    { "IEC958 Non-audio Bit", true },
    { "Analog Extension Board", true },
    { "XLR Breakout Cable", true },
    { "AD Gain", true },
    { "DA Gain", true },
    { "Phones Gain", true },
    { "System Clock Mode", false },
    { "System Sample Rate", false },
    { "AutoSync Reference", false },
    { "External Rate", false },
    { "SPDIF Sample Rate", false },
    { "Word Clock Lock Status", false },
    { "ADAT Sync Lock Status", false },
    { "SPDIF Lock Status", false },
    { "ADAT Lock Status", false, 3 },
};

} // namespace

std::span<const KnownControl> knownControls()
{
    return kKnown;
}

bool isCardSetting(const QString &name)
{
    return std::ranges::any_of(kKnown, [&](const KnownControl &known) {
        return known.setting && name == QLatin1String(known.name);
    });
}

} // namespace hdsp
