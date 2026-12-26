// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QSettings>
#include <QVariantMap>

namespace hdsp {

// Writes only what this window has changed since it read or saved the file: another
// window may have saved the rest meanwhile, and that stays. QSettings itself merges
// what is written with what is in the file.
inline void saveChanged(QSettings &file, QVariantMap &saved, const QVariantMap &now)
{
    for (const auto &[key, value] : now.asKeyValueRange())
        if (saved.value(key) != value)
            file.setValue(key, value);
    saved = now;
    file.sync();
}

} // namespace hdsp
