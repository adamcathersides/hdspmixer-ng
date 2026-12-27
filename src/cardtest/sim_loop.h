// SPDX-License-Identifier: GPL-2.0-or-later
// A pretend card of any type with its playback: what the tone plays arrives at the meters
// through the levels, as in a real one.
#pragma once

#include "cardtest/tone.h"
#include "card/backend.h"

#include <functional>
#include <map>
#include <utility>

namespace hdsp {

class SimLoop : public CardBackend, public TestTone {
    Q_OBJECT
public:
    explicit SimLoop(CardType type = CardType::H9652, int rate = 48000,
                     CardDriver driver = CardDriver::Stock);

    QString identity() const override { return QStringLiteral("sim-loop"); }
    QString displayName() const override { return QStringLiteral("Simulated card"); }
    CardType type() const override { return type_; }
    Speed speed() const override;
    Expansion expansion() const override { return {}; }
    CardDriver driver() const override { return driver_; }
    std::optional<int> readGain(int src, int dst) override;
    bool writeGain(int src, int dst, int value) override;
    bool readMeters(const Layout &, Meters &) override;

    int open(int rate, QString *error) override;
    void play(int channel, double amplitude) override;
    bool playing() const override { return open_; }
    void close() override;

    int rate() const { return rate_; }
    double loudest() const { return loudest_; } // ever played

    // What may be wrong with a card
    std::function<int(int channel)> wrongChannel; // where a played channel ends up
    std::function<int(int dst)> wrongOutput;      // which output a level is for
    std::function<double(double level)> wrongLevel;
    int onlyRate = 0; // the clock comes from outside
    int busy = 0;     // so many times another program has the card
    bool opensLoud = false; // each time, as snd-hdspe's main branch does
    int staleEvery = 0; // so many readings, an output shows an old peak
    int writesLeft = -1; // then it fails, unless negative

private:
    void straightThrough(); // each playback to its own output at 0 dB
    Layout layout() const { return *layoutFor(type_, speed(), {}, driver_); }

    const CardType type_;
    const CardDriver driver_;
    int rate_;
    bool open_ = false;
    int channel_ = -1;
    int readings_ = 0;
    double amplitude_ = 0.0, loudest_ = 0.0;
    std::map<std::pair<int, int>, int> gains_;
};

} // namespace hdsp
