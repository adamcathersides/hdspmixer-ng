// SPDX-License-Identifier: GPL-2.0-or-later
#include "cardtest/card_test.h"

#include "core/gain.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace hdsp {
namespace {

constexpr double kTone = 0.01;       // -40 dB: quiet, should a loudspeaker be on
constexpr double kSilent = 1e-5;     // -100 dB
constexpr double kToleranceDb = 0.2;
constexpr double kRangeDb = 30.0;    // of the levels of the outputs
constexpr int kSettleMs = 120;       // longer than the sound waits in the card's buffer
constexpr int kLooks = 5, kLookMs = 20;
constexpr int kBusyTries = 16, kBusyMs = 500; // a sound server lets go after some seconds
constexpr int kMeters = 64;          // the most that a driver has in one row

struct Row {
    std::vector<double> peak = std::vector<double>(kMeters, 0.0);
};
struct Look {
    Row playbacks, outputs;
    QString unsteady; // meters that did not show the same each time
};

QString db(double level)
{
    return level < kSilent ? QStringLiteral("silent")
                           : QString::number(levelToDb(level), 'f', 1) + QStringLiteral(" dB");
}

bool same(double a, double b)
{
    return a >= kSilent && b >= kSilent && std::abs(levelToDb(a) - levelToDb(b)) <= kToleranceDb;
}

QString text(const std::string &s)
{
    return QString::fromStdString(s).trimmed();
}

// All meters of the card by their own number, whatever our tables make of them.
Layout everyMeter()
{
    Layout all;
    all.playbackOffset = 0;
    for (int i = 0; i < kMeters; ++i) {
        all.playbacks.push_back({ i, i, {}, {} });
        all.outputs.push_back({ i, i, {}, {} });
    }
    return all;
}

// Where else the meters of a row show this level.
QString elsewhere(const Row &row, double level, int expected)
{
    QStringList at;
    for (int i = 0; i < kMeters; ++i)
        if (i != expected && same(row.peak[i], level))
            at << QString::number(i);
    return at.isEmpty() ? QString() : QStringLiteral(", but meter %1 has it").arg(at.join(QStringLiteral(", ")));
}

// All that is not silent, as number:level.
QString shown(const Row &row)
{
    QStringList all;
    for (int i = 0; i < kMeters; ++i)
        if (row.peak[i] >= kSilent)
            all << QStringLiteral("%1:%2").arg(i).arg(levelToDb(row.peak[i]), 0, 'f', 1);
    return all.isEmpty() ? QStringLiteral("none") : all.join(u' ');
}

class Test {
public:
    Test(CardBackend &card, TestTone &tone, const CardTestOptions &options)
        : card_(card), tone_(tone), options_(options), all_(everyMeter())
    {
    }

    CardTestResult run()
    {
        if (!save()) {
            say(QStringLiteral("The levels of the card cannot be read. Nothing was changed."));
            result_.restored = true;
            return result_;
        }
        result_.finished = everySpeed();
        restore();
        return result_;
    }

private:
    struct Saved {
        int src, dst, value;
    };

    void say(const QString &line)
    {
        result_.lines << line;
        options_.progress(line);
    }

    void check(bool good, const QString &what, const QString &why = {})
    {
        ++(good ? result_.passed : result_.failed);
        if (!good)
            say(QStringLiteral("  WRONG  %1: %2").arg(what, why));
    }

    // Every crosspoint, also those that no strip uses at this speed.
    bool save()
    {
        for (int src = 0; src < kMaxSources; ++src) {
            for (int dst = 0; dst < kMaxDestinations; ++dst) {
                if (!hasCrosspoint(card_.type(), src, dst))
                    continue;
                const auto value = card_.readGain(src, dst);
                if (!value)
                    return false;
                saved_.push_back({ src, dst, *value });
            }
        }
        return !saved_.empty();
    }

    void restore()
    {
        tone_.close(); // first, so that nothing of it gets through
        QString error;
        if (rateChanged_ && !tone_.open(options_.rate, &error))
            say(QStringLiteral("The sample rate could not be set back to %1 Hz: %2")
                    .arg(options_.rate).arg(error));
        tone_.close();
        card_.refreshSpeed();
        int missing = 0;
        for (const Saved &s : saved_)
            if (card_.readGain(s.src, s.dst) != s.value && !card_.writeGain(s.src, s.dst, s.value))
                ++missing;
        result_.restored = missing == 0;
        if (missing)
            say(QStringLiteral("%1 levels could not be set back. Open the mixer and check them "
                               "before you turn your monitors on.").arg(missing));
    }

    void note(const QString &what, const Look &seen)
    {
        result_.measurements << QStringLiteral("%1 | playbacks %2 | outputs %3")
                                    .arg(what, shown(seen.playbacks), shown(seen.outputs))
                                 + seen.unsteady;
    }

    bool silenceAll()
    {
        tone_.play(-1, 0.0);
        return std::all_of(saved_.begin(), saved_.end(),
                           [this](const Saved &s) { return card_.writeGain(s.src, s.dst, 0); });
    }

    // False if the test has to end.
    bool look(Look &seen)
    {
        seen = {};
        Meters meters;
        // The first one still has what was before.
        if (!options_.wait(kSettleMs) || !card_.readMeters(all_, meters))
            return false;
        std::array<std::array<double, kLooks>, 2 * kMeters> all{};
        for (int n = 0; n < kLooks; ++n) {
            if (!options_.wait(kLookMs) || !card_.readMeters(all_, meters) || !tone_.playing())
                return false;
            for (int i = 0; i < 2 * kMeters; ++i)
                all[i][n] = meters.peak[i];
        }
        // The one in the middle: now and then a meter still shows the peak of long before.
        for (int i = 0; i < 2 * kMeters; ++i) {
            const bool output = i >= kMeters;
            auto sorted = all[i];
            std::sort(sorted.begin(), sorted.end());
            (output ? seen.outputs : seen.playbacks).peak[i % kMeters] = sorted[kLooks / 2];
            if (sorted.back() < kSilent || same(sorted.front(), sorted.back()))
                continue;
            QStringList levels;
            for (double level : all[i])
                levels << db(level);
            seen.unsteady += QStringLiteral(" | %1 %2 unsteady: %3")
                                 .arg(output ? QStringLiteral("output") : QStringLiteral("playback"))
                                 .arg(i % kMeters).arg(levels.join(QStringLiteral(", ")));
        }
        return true;
    }

    int openTone(int rate, QString *error)
    {
        for (int n = 0;; ++n) {
            const int channels = tone_.open(rate, error);
            if (channels || n == kBusyTries || rate != options_.rate)
                return channels;
            if (!options_.wait(kBusyMs))
                return 0;
        }
    }

    bool everySpeed()
    {
        std::vector<int> rates = { options_.rate };
        const auto speedOf = [](int rate) { return rate > 96000 ? 2 : rate > 48000 ? 1 : 0; };
        for (int rate : { 48000, 96000, 192000 })
            if (options_.otherRates && speedOf(rate) != speedOf(options_.rate)
                && layoutFor(card_.type(), Speed(speedOf(rate)), card_.expansion(), card_.driver()))
                rates.push_back(rate);
        for (int rate : rates) {
            QString error;
            // The levels mean other channels at another speed, so none may be up.
            if (!silenceAll()) {
                say(QStringLiteral("The levels of the card cannot be changed."));
                return false;
            }
            const int channels = openTone(rate, &error);
            if (!channels) {
                say(QStringLiteral("%1 Hz: not tested. %2").arg(rate).arg(error));
                if (rate == options_.rate)
                    return false;
                continue;
            }
            rateChanged_ = rateChanged_ || rate != options_.rate;
            if (!oneSpeed(rate, channels, Speed(speedOf(rate)))) {
                say(QStringLiteral("The test was ended early."));
                return false;
            }
        }
        return true;
    }

    bool oneSpeed(int rate, int channels, Speed speed)
    {
        say(QStringLiteral("%1 Hz").arg(rate));
        // One version of snd-hdspe sets every playback to 0 dB when a program opens the card.
        if (!options_.wait(kSettleMs) || !silenceAll())
            return false;
        card_.refreshSpeed();
        check(card_.speed() == speed, QStringLiteral("speed"),
              QStringLiteral("the card says %1").arg(int(card_.speed())));
        const Layout layout = *layoutFor(card_.type(), speed, card_.expansion(), card_.driver());
        check(channels == int(layout.playbacks.size()), QStringLiteral("playback channels"),
              QStringLiteral("the driver has %1, expected %2").arg(channels).arg(layout.playbacks.size()));

        Look seen;
        if (!look(seen))
            return false;
        result_.measurements << QStringLiteral("%1 Hz, %2 channels").arg(rate).arg(channels);
        note(QStringLiteral("at rest"), seen);
        for (const Channel &out : layout.outputs)
            check(seen.outputs.peak[out.meter] < kSilent, text(out.name) + QStringLiteral(" at rest"),
                  db(seen.outputs.peak[out.meter]));

        const int before = result_.failed;
        const int count = std::min(channels, int(layout.playbacks.size()));
        for (int c = 0; c < count; ++c)
            if (!oneChannel(layout, c))
                return false;
        if (!levels(layout))
            return false;
        say(QStringLiteral("  %1 playback channels to %2 outputs: %3").arg(count)
                .arg(layout.outputs.size())
                .arg(result_.failed == before ? QStringLiteral("all right")
                                              : QStringLiteral("%1 wrong").arg(result_.failed - before)));
        return true;
    }

    // One tone to all outputs at once. Each has its own level, so that it is known by it.
    bool oneChannel(const Layout &layout, int channel)
    {
        const Channel &from = layout.playbacks[channel];
        const int src = from.hw + layout.playbackOffset;
        const double step = kRangeDb / double(layout.outputs.size());
        // Another order for each channel: a level of the one before must not pass.
        const auto gainOf = [&](size_t output) {
            const size_t place = (output + size_t(channel)) % layout.outputs.size();
            return int(std::lround(kHwUnity * dbToLevel(-step * double(place))));
        };
        for (size_t o = 0; o < layout.outputs.size(); ++o)
            if (!card_.writeGain(src, layout.outputs[o].hw, gainOf(o)))
                return false;
        tone_.play(channel, kTone);
        Look seen;
        const bool looked = look(seen);
        tone_.play(-1, 0.0);
        for (const Channel &out : layout.outputs)
            if (!card_.writeGain(src, out.hw, 0))
                return false;
        if (!looked)
            return false;

        const QString name = QStringLiteral("playback ") + text(from.name);
        note(QStringLiteral("%1 %2 (source %3)").arg(channel + 1).arg(text(from.name)).arg(src), seen);
        for (const Channel &other : layout.playbacks) {
            const double level = seen.playbacks.peak[other.meter];
            if (&other == &from)
                check(same(level, kTone), name,
                      QStringLiteral("meter %1 shows %2, expected %3%4").arg(other.meter)
                          .arg(db(level), db(kTone), elsewhere(seen.playbacks, kTone, other.meter)));
            else
                check(level < kSilent, name,
                      QStringLiteral("%1 shows %2 too").arg(text(other.name), db(level)));
        }
        for (size_t o = 0; o < layout.outputs.size(); ++o) {
            const Channel &out = layout.outputs[o];
            const double level = seen.outputs.peak[out.meter];
            const double expected = kTone * gainOf(o) / kHwUnity;
            check(same(level, expected), name + QStringLiteral(" to ") + text(out.name),
                  QStringLiteral("meter %1 shows %2, expected %3%4").arg(out.meter)
                      .arg(db(level), db(expected), elsewhere(seen.outputs, expected, out.meter)));
        }
        return true;
    }

    // The levels of a fader from the top to off, on the first channel and output.
    bool levels(const Layout &layout)
    {
        const Channel &out = layout.outputs.front();
        const int src = layout.playbacks.front().hw + layout.playbackOffset;
        tone_.play(0, kTone);
        for (int value : { 65535, kHwUnity, kHwUnity / 2, kHwUnity / 10, kHwUnity / 100, 0 }) {
            Look seen;
            if (!card_.writeGain(src, out.hw, value) || !look(seen))
                return false;
            const double level = seen.outputs.peak[out.meter], expected = kTone * value / kHwUnity;
            note(QStringLiteral("level %1").arg(value), seen);
            check(value ? same(level, expected) : level < kSilent,
                  QStringLiteral("level %1").arg(db(double(value) / kHwUnity)),
                  QStringLiteral("%1, expected %2").arg(db(level), db(expected)));
        }
        tone_.play(-1, 0.0);
        return true;
    }

    CardBackend &card_;
    TestTone &tone_;
    const CardTestOptions &options_;
    const Layout all_;
    std::vector<Saved> saved_;
    bool rateChanged_ = false;
    CardTestResult result_;
};

} // namespace

CardTestResult testCard(CardBackend &card, TestTone &tone, const CardTestOptions &options)
{
    return Test(card, tone, options).run();
}

} // namespace hdsp
