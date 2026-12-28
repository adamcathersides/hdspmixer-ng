// SPDX-License-Identifier: GPL-2.0-or-later
// A pretend HDSP 9652, so that everything runs without hardware.
#pragma once

#include "card/backend.h"

#include <QElapsedTimer>

#include <array>
#include <functional>

namespace hdsp {

class SimCard : public CardBackend {
    Q_OBJECT
public:
    // Starts with each playback pair routed straight to its output pair.
    SimCard();

    QString identity() const override;
    QString displayName() const override;
    CardType type() const override { return CardType::H9652; }
    Speed speed() const override { return speed_; }
    Expansion expansion() const override { return {}; }
    bool hasOutputRms() const override { return outputRms_; }
    std::optional<int> readGain(int src, int dst) override;
    bool writeGain(int src, int dst, int value) override;
    bool readMeters(const Layout &, Meters &) override;

    std::vector<CardControl> controls() override;
    bool setControl(const QString &name, int value, QString *error) override;

    // Test hooks.
    void putControl(const QString &name, int value, int index = 0); // as another program, or the world outside
    void refuseControls(bool refuse) { refuseControls_ = refuse; }
    void addAnalogControls(); // those of a 9632
    int writeCount() const { return writeCount_; } // successful writes
    void resetWriteCount() { writeCount_ = 0; }
    void setSpeed(Speed); // Quad is ignored: the 9652 has none
    void setPresent(bool); // a card that returns has all gains at 0
    void failWrites(bool fail) { failWrites_ = fail; }
    void setOutputRms(bool has) { outputRms_ = has; } // without, like a Digiface
    // Seconds that drive the meter signal; real time unless replaced.
    void setClock(std::function<double()> clock) { clock_ = std::move(clock); }

private:
    static constexpr int kSources = 52, kDestinations = 26;

    std::array<std::array<int, kDestinations>, kSources> gains_{};
    Speed speed_ = Speed::Single;
    bool present_ = true;
    bool failWrites_ = false;
    bool refuseControls_ = false;
    std::vector<CardControl> controls_;
    bool outputRms_ = true;
    int writeCount_ = 0;
    QElapsedTimer timer_;
    std::function<double()> clock_;
};

} // namespace hdsp
