// SPDX-License-Identifier: GPL-2.0-or-later
#include "card/sim_card.h"

#include "core/gain.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace hdsp {
namespace {

constexpr int kPlaybackOffset = 26;
constexpr int kLiveInputs = 10, kLivePlaybacks = 8;

const QStringList kLocks{ "No Lock", "Lock", "Sync" };
const QStringList kClockSources{ "AutoSync", "Internal 32.0 kHz", "Internal 44.1 kHz", "Internal 48.0 kHz",
                            "Internal 64.0 kHz", "Internal 88.2 kHz", "Internal 96.0 kHz" };
const QStringList kRates{ "32000", "44100", "48000", "64000", "88200", "96000", "None" };
constexpr int kInternal48 = 3, kInternal96 = 6, kNoRate = 6;
constexpr int kNoReference = 3;

struct Level {
    double peak, rms;
};

// A music-like signal: a decaying beat under a slow swell, different for each
// voice. Peak stays within 0.05..0.8.
Level signalAt(int voice, double seconds)
{
    const double beat = std::exp(-4.0 * std::fmod(seconds * 2.0 + voice * 0.37, 1.0));
    const double swell = 0.5 + 0.5 * std::sin(seconds * (0.3 + 0.07 * voice) + voice);
    const double peak = 0.05 + swell * (0.25 + 0.5 * beat);
    return { peak, 0.6 * peak };
}

} // namespace

SimCard::SimCard()
    // As a 9652 with something at its first ADAT input
    : controls_{
          { "Sample Clock Source", 0, true, kClockSources, kInternal48 },
          { "Preferred Sync Reference", 0, true, { "Word", "IEC958", "ADAT1", "ADAT Sync", "ADAT2", "ADAT3" }, 2 },
          { "IEC958 Input Connector", 0, true, { "Optical", "Coaxial", "Internal" }, 1 },
          { "IEC958 Output also on ADAT1", 0, true, {}, 0 },
          { "IEC958 Professional Bit", 0, true, {}, 0 },
          { "IEC958 Emphasis Bit", 0, true, {}, 0 },
          { "IEC958 Non-audio Bit", 0, true, {}, 0 },
          { "Analog Extension Board", 0, true, {}, 0 },
          { "System Clock Mode", 0, false, { "Master", "Slave" }, 0 },
          { "System Sample Rate", 0, false, {}, 48000 },
          { "AutoSync Reference", 0, false, { "Word", "ADAT Sync", "IEC958", "None", "ADAT1", "ADAT2", "ADAT3" }, 4 },
          { "External Rate", 0, false, kRates, 2 },
          { "SPDIF Sample Rate", 0, false, kRates, kNoRate },
          { "Word Clock Lock Status", 0, false, kLocks, 0 },
          { "ADAT Sync Lock Status", 0, false, kLocks, 0 },
          { "SPDIF Lock Status", 0, false, kLocks, 0 },
          { "ADAT Lock Status", 1, false, kLocks, 2 },
          { "ADAT Lock Status", 2, false, kLocks, 0 },
          { "ADAT Lock Status", 3, false, kLocks, 0 },
      }
{
    for (int ch = 0; ch < kDestinations; ++ch)
        gains_[kPlaybackOffset + ch][ch] = kHwUnity;
    timer_.start();
    clock_ = [this] { return timer_.nsecsElapsed() * 1e-9; };
}

QString SimCard::identity() const
{
    return QStringLiteral("sim-9652");
}

QString SimCard::displayName() const
{
    return QStringLiteral("Simulated HDSP 9652");
}

std::optional<int> SimCard::readGain(int src, int dst)
{
    if (!present_ || src < 0 || src >= kSources || dst < 0 || dst >= kDestinations)
        return std::nullopt;
    return gains_[src][dst];
}

bool SimCard::writeGain(int src, int dst, int value)
{
    if (failWrites_ || value < 0 || value > 65535 || !readGain(src, dst))
        return false;
    gains_[src][dst] = value;
    ++writeCount_;
    return true;
}

bool SimCard::readMeters(const Layout &layout, Meters &meters)
{
    if (!present_)
        return false;

    const size_t inputs = layout.inputs.size(), playbacks = layout.playbacks.size();
    const size_t total = inputs + playbacks + layout.outputs.size();
    meters.peak.assign(total, 0.0f);
    meters.rms.assign(total, 0.0f);
    meters.over.assign(total, 0);

    const double now = clock_();
    for (size_t i = 0; i < inputs + playbacks; ++i) {
        const bool input = i < inputs;
        const int ch = int(input ? i : i - inputs);
        if (ch >= (input ? kLiveInputs : kLivePlaybacks))
            continue;
        const Level level = signalAt(input ? ch : kLiveInputs + ch, now);
        meters.peak[i] = float(level.peak);
        meters.rms[i] = float(level.rms);
    }

    // Each output is the power sum of what the gain table sends to it.
    for (size_t o = 0; o < layout.outputs.size(); ++o) {
        const int dst = layout.outputs[o].hw;
        double peak = 0.0, rms = 0.0;
        for (size_t i = 0; i < inputs + playbacks; ++i) {
            const int src = i < inputs ? layout.inputs[i].hw
                                       : layout.playbacks[i - inputs].hw + layout.playbackOffset;
            const double gain = readGain(src, dst).value_or(0) / double(kHwUnity);
            peak += std::pow(meters.peak[i] * gain, 2);
            rms += std::pow(meters.rms[i] * gain, 2);
        }
        const size_t at = inputs + playbacks + o;
        // The louder, the longer: up to 15 samples in a row, as the card counts them.
        meters.over[at] = uint8_t(std::clamp(std::ceil((std::sqrt(peak) - 1.0) * 20.0), 0.0, 15.0));
        meters.peak[at] = float(std::min(std::sqrt(peak), 1.0));
        meters.rms[at] = outputRms_ ? float(std::min(std::sqrt(rms), 1.0)) : meters.peak[at];
    }
    return true;
}

std::vector<CardControl> SimCard::controls()
{
    return present_ ? controls_ : std::vector<CardControl>();
}

bool SimCard::setControl(const QString &name, int value, QString *error)
{
    const CardControl *const control = findControl(controls_, name);
    if (!present_ || !control || !control->writable || value < 0
        || value >= (control->items.isEmpty() ? 2 : control->items.size()))
        return false;
    if (refuseControls_) {
        if (error)
            *error = QStringLiteral("Other programs are using the card.");
        return false;
    }
    putControl(name, value);
    return true;
}

void SimCard::putControl(const QString &name, int value, int index)
{
    const auto put = [this](const char *which, int to, int at = 0) {
        for (CardControl &control : controls_)
            if (control.name == QLatin1String(which) && control.index == at)
                control.value = to;
    };
    put(name.toLatin1().constData(), value, index);
    const int source = findControl(controls_, "Sample Clock Source")->value;
    const int outside = findControl(controls_, "External Rate")->value;
    const bool follows = source == 0 && outside != kNoRate
        && findControl(controls_, "AutoSync Reference")->value != kNoReference;
    put("System Clock Mode", follows);
    if (source > 0 || follows) { // else the last rate stays
        const int rate = kRates[source > 0 ? source - 1 : outside].toInt();
        put("System Sample Rate", rate);
        if (const Speed speed = rate > 48000 ? Speed::Double : Speed::Single; std::exchange(speed_, speed) != speed)
            emit speedChanged();
    }
}

void SimCard::addAnalogControls()
{
    controls_.push_back({ "XLR Breakout Cable", 0, true, {}, 0 });
    controls_.push_back({ "AD Gain", 0, true, { "-10 dBV", "+4 dBu", "Lo Gain" }, 1 });
    controls_.push_back({ "DA Gain", 0, true, { "Hi Gain", "+4 dBu", "-10 dBV" }, 1 });
    controls_.push_back({ "Phones Gain", 0, true, { "0 dB", "-6 dB", "-12 dB" }, 1 });
}

void SimCard::setSpeed(Speed speed)
{
    if (speed == Speed::Quad || speed == speed_)
        return;
    for (CardControl &control : controls_) {
        if (control.name == QLatin1String("Sample Clock Source"))
            control.value = speed == Speed::Double ? kInternal96 : kInternal48;
        else if (control.name == QLatin1String("System Sample Rate"))
            control.value = speed == Speed::Double ? 96000 : 48000;
    }
    speed_ = speed;
    emit speedChanged();
}

void SimCard::setPresent(bool present)
{
    if (present == present_)
        return;
    present_ = present;
    if (!present) {
        emit lost();
        return;
    }
    gains_ = {};
    emit found();
}

} // namespace hdsp
