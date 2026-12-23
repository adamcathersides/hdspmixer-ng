// SPDX-License-Identifier: GPL-2.0-or-later
// Names a control so that it is the same one at every sample rate: a path with
// channel ids in place of numbers, as in "/input/adat1.3/send/adat2.7/level" or
// "/master/dim". A pair goes by its left channel, a link by its first strip. An
// action has its path, such as "/snapshot/1/recall".
#pragma once

#include "core/layout.h"
#include "core/target.h"

#include <QString>

#include <optional>

namespace hdsp {

// Empty if the layout has no such control. Those that belong to no strip are in every
// layout.
QString controlKey(const Layout &, const Target &);
// nullopt if the key is wrong, or its control not in this layout. What it gives has
// exactly this key.
std::optional<Target> controlFor(const Layout &, const QString &key);

} // namespace hdsp
