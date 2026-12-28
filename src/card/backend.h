// SPDX-License-Identifier: GPL-2.0-or-later
// The only way to a sound card's mixer and meters.
#pragma once

#include "card/controls.h"
#include "core/layout.h"

#include <QObject>
#include <QString>

#include <cstdint>
#include <optional>
#include <vector>

namespace hdsp {

// Levels are linear, 0..1. One entry per channel: all inputs, then all
// playbacks, then all outputs, each in layout order.
struct Meters {
    std::vector<float> peak, rms;
    std::vector<uint8_t> over;
};

class CardBackend : public QObject {
    Q_OBJECT
public:
    virtual QString identity() const = 0; // stable key, never the card index
    virtual QString displayName() const = 0;
    virtual CardType type() const = 0;
    virtual Speed speed() const = 0;
    virtual Expansion expansion() const = 0;
    virtual CardDriver driver() const { return CardDriver::Stock; }
    // Looks at the speed now, not at the next regular time. May emit speedChanged.
    virtual void refreshSpeed() {}
    // Sources and destinations are numbered as in Layout; values are 0..65535.
    virtual std::optional<int> readGain(int src, int dst) = 0;
    virtual bool writeGain(int src, int dst, int value) = 0;
    // Whether the outputs' RMS is measured; else the meters have the peak there.
    virtual bool hasOutputRms() const { return true; }
    // Resizes the meters to fit the layout.
    virtual bool readMeters(const Layout &, Meters &) = 0;
    // Those of the known controls that the card has, as they are now. None of an HDSPe.
    virtual std::vector<CardControl> controls() { return {}; }
    // Only a setting, and only to a value that it has. Else, or if the driver refuses,
    // false, perhaps with a reason.
    virtual bool setControl(const QString & /*name*/, int /*value*/, QString * /*error*/) { return false; }

signals:
    void speedChanged();
    void lost();
    void found();
};

} // namespace hdsp
