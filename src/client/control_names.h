// SPDX-License-Identifier: GPL-2.0-or-later
// What controls are called where they stand without their strip: "Vox, mix to Main".
#pragma once

#include "core/layout.h"
#include "core/target.h"

#include <QString>

#include <vector>

namespace hdsp {

// One name for two neighbours, such as "Main" for "Main L" and "Main R"
QString commonName(const QString &left, const QString &right);

// The name of a control on this strip, for a send with this output pair. Both are
// ignored where the target has none.
QString controlName(const Target &, const QString &strip, const QString &pair);
// The same from a target with channel ids, as in service/control_key.h, for one that is
// in none but these layouts. The key itself if it is in none of them.
QString controlNameFromKey(const QString &key, const std::vector<Layout> &);

} // namespace hdsp
