// SPDX-License-Identifier: GPL-2.0-or-later
// Fader positions, levels and dB for QML. The maths is in core/gain.h.
#pragma once

#include <QObject>
#include <QString>
#include <QtQml/qqmlregistration.h>

namespace hdsp {

// maxLevel is the level at the top of the fader: 2 for sends, 1 for outputs.
class Levels : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
public:
    using QObject::QObject;

    Q_INVOKABLE static double fromPosition(double position, double maxLevel);
    Q_INVOKABLE static double toPosition(double level, double maxLevel);
    // The position some dB higher or lower. Up from off starts at -60 dB, and
    // down from there is off.
    Q_INVOKABLE static double step(double position, double db, double maxLevel);

    // "-6.0", "+3.5" or "off".
    Q_INVOKABLE static QString text(double level);
    // The level somebody typed in dB, "off" and "-inf" included, limited to
    // maxLevel. NaN if it makes no sense.
    Q_INVOKABLE static double parse(const QString &text, double maxLevel);
};

} // namespace hdsp
