// SPDX-License-Identifier: GPL-2.0-or-later
// The card's own settings and states, which hdspconf shows as well. They have the names
// that ALSA's driver snd-hdsp gives them.
#pragma once

#include <QString>
#include <QStringList>

#include <span>
#include <vector>

namespace hdsp {

struct CardControl {
    QString name;
    int index = 0; // of several with this name: the ADAT inputs of a card with three
    bool writable = false;
    QStringList items; // to choose from; without any it is a switch, or a number to read
    int value = 0;     // the item's place in items, 0 or 1, or the number
    bool operator==(const CardControl &) const = default;
};

struct KnownControl {
    const char *name;
    bool setting; // else only a state
    int lastIndex = 0;
};
// All that may be read and set here. A card has some of them.
std::span<const KnownControl> knownControls();
bool isCardSetting(const QString &name);

inline const CardControl *findControl(const std::vector<CardControl> &controls, const QString &name, int index = 0)
{
    for (const CardControl &control : controls)
        if (control.name == name && control.index == index)
            return &control;
    return nullptr;
}

} // namespace hdsp
