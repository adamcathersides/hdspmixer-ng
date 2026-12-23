// SPDX-License-Identifier: GPL-2.0-or-later
// The parts of a theme that the meters and the matrix draw with.
#pragma once

#include <QColor>
#include <QList>
#include <QObject>
#include <QtQml/qqmlregistration.h>

namespace hdsp {

class MeterColors : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QColor well MEMBER well NOTIFY changed REQUIRED)
    Q_PROPERTY(QColor unlit MEMBER unlit NOTIFY changed REQUIRED) // a segment
    // The bar's, from the bottom up: mid from 0.62 of the length, high from 0.82,
    // top from 0.97.
    Q_PROPERTY(QColor low MEMBER low NOTIFY changed REQUIRED)
    Q_PROPERTY(QColor mid MEMBER mid NOTIFY changed REQUIRED)
    Q_PROPERTY(QColor high MEMBER high NOTIFY changed REQUIRED)
    Q_PROPERTY(QColor top MEMBER top NOTIFY changed REQUIRED)
    Q_PROPERTY(bool bands MEMBER bands NOTIFY changed REQUIRED) // instead of one running into the next
    Q_PROPERTY(QColor line MEMBER line NOTIFY changed REQUIRED) // the held peak
    Q_PROPERTY(QColor over MEMBER over NOTIFY changed REQUIRED)
    // Only for meters of another shape:
    Q_PROPERTY(int frame MEMBER frame NOTIFY changed) // of the well around the bar; also makes it square
    // How dark the lower half of a segment is, 0..1. Then there are no gaps. 0: gaps.
    Q_PROPERTY(double shaded MEMBER shaded NOTIFY changed)
    // Instead of low to top: colours from the bottom up, and the parts of the length
    // where they are, from 0 to 1.
    Q_PROPERTY(QList<QColor> ramp MEMBER ramp NOTIFY changed)
    Q_PROPERTY(QList<double> rampAt MEMBER rampAt NOTIFY changed)
    Q_PROPERTY(QList<QColor> lineRows MEMBER lineRows NOTIFY changed) // of the held peak, from the top down
public:
    using QObject::QObject;
    QColor well, unlit, low, mid, high, top, line, over;
    bool bands = false;
    int frame = 0;
    double shaded = 0.0;
    QList<QColor> ramp, lineRows;
    QList<double> rampAt;
signals:
    void changed();
};

class MatrixColors : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QColor empty MEMBER empty NOTIFY changed REQUIRED) // a cell that is off
    // The weakest cell that is on is of this colour, with a part of the output's hue.
    // The rest of that comes with the level.
    Q_PROPERTY(QColor weak MEMBER weak NOTIFY changed REQUIRED)
    Q_PROPERTY(double weakest MEMBER weakest NOTIFY changed REQUIRED)
    Q_PROPERTY(QColor ink MEMBER ink NOTIFY changed REQUIRED)
    // Silenced cells: hatched, and a shade behind the level that is put on six
    // times, each a little smaller.
    Q_PROPERTY(QColor silencedInk MEMBER silencedInk NOTIFY changed REQUIRED)
    Q_PROPERTY(QColor hatch MEMBER hatch NOTIFY changed REQUIRED)
    Q_PROPERTY(QColor shade MEMBER shade NOTIFY changed REQUIRED)
public:
    using QObject::QObject;
    QColor empty, weak, ink, silencedInk, hatch, shade;
    double weakest = 0.0;
signals:
    void changed();
};

} // namespace hdsp
