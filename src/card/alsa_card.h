// SPDX-License-Identifier: GPL-2.0-or-later
// A real card, through ALSA's control and hwdep interfaces.
#pragma once

#include "card/backend.h"

#include <QTimer>

#include <memory>
#include <span>

struct _snd_ctl;
struct _snd_hwdep;
class QSocketNotifier;

namespace hdsp {

class AlsaCard : public CardBackend {
    Q_OBJECT
public:
    // ReadOnly opens the card without write access, and writeGain always fails.
    enum class Access { ReadWrite, ReadOnly };

    // The first supported card, or null with the reason in error. If the card
    // goes away later it is looked for again until it is back; speed and
    // expansion may then differ, without speedChanged. Tests have their own sysfs.
    static std::unique_ptr<AlsaCard> openFirst(
        QString *error, Access access = Access::ReadWrite,
        const QString &sysfs = QStringLiteral("/sys/class/sound"));
    ~AlsaCard() override;

    QString identity() const override { return identity_; }
    QString displayName() const override { return name_; }
    CardType type() const override { return type_; }
    Speed speed() const override { return speed_; }
    Expansion expansion() const override { return expansion_; }
    CardDriver driver() const override { return driver_; }
    int index() const { return index_; } // ALSA's number for it, which may change
    int sampleRate() const; // the usual rate that is nearest, 48000 without a clock
    void refreshSpeed() override;
    bool hasOutputRms() const override;
    std::optional<int> readGain(int src, int dst) override;
    bool writeGain(int src, int dst, int value) override;
    bool readMeters(const Layout &, Meters &) override;
    std::vector<CardControl> controls() override;
    bool setControl(const QString &name, int value, QString *error) override;

private:
    AlsaCard(Access, CardType, const QString &name, const QString &identity,
             const QString &sysfs, CardDriver);

    // These return 0 or a negative error code, as ALSA does.
    int open(int index);
    int readSpeed();

    void findControls();
    void close();
    void poll();
    void drainEvents();
    void updateSpeed();
    void checkGone(int err);
    void lose();
    void reopen();

    const Access access_;
    const CardType type_;
    const QString name_, identity_, sysfs_;
    const CardDriver driver_;
    int index_ = -1;
    Speed speed_ = Speed::Single;
    Expansion expansion_;
    _snd_ctl *ctl_ = nullptr; // both handles are null while the card is gone
    _snd_hwdep *hwdep_ = nullptr;
    // The controls that it has, with their values left out, and ALSA's number for each
    struct Found {
        CardControl control;
        unsigned int id;
    };
    std::vector<Found> found_;
    std::unique_ptr<QSocketNotifier> events_;
    QTimer timer_; // polls the speed, or looks for a lost card
};

// Whether this result of reading events, 0 or a negative error, means that no
// more can be expected. A card that is gone is not meant.
bool eventsAreBroken(int err);

// Conversions from the driver's meter values. Levels are 0..1.
float peakToLinear(uint32_t raw);
int overCount(uint32_t raw); // from a raw peak
float rmsToLinear(uint64_t raw);

// nullopt for a rate of 0 or less: the card has no clock.
std::optional<Speed> speedFromRate(int rate);

// A card's long name without its address and interrupt.
QString cardName(const QString &longName);
// devicePath is what /sys/class/sound/cardN/device points to.
QString cardIdentity(const QString &longName, const QString &devicePath);
// An HDSP whose I/O box is unknown because hdsploader has not run.
bool lacksFirmware(const QString &longName);

// One row of the driver's meters. rms is empty if the card does not measure
// it; the peak is used instead.
struct MeterRow {
    std::span<const uint32_t> peaks;
    std::span<const unsigned long long> rms;
};
// Channels outside the driver's arrays read as silent.
void fillMeters(const Layout &, const MeterRow &inputs, const MeterRow &playbacks,
                const MeterRow &outputs, Meters &);

} // namespace hdsp
