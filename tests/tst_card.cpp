// SPDX-License-Identifier: GPL-2.0-or-later
#include "card/gain_writer.h"
#include "card/sim_card.h"

#include <QSignalSpy>
#include <QtTest>

#include <cmath>
#include <set>

using namespace hdsp;

namespace {

// Sizes and positions at single speed: 26 channels on each of the three rows.
constexpr int kRow = 26;
constexpr int kPlayback1 = kRow;
constexpr int kOutput1 = 2 * kRow;

const std::vector<GainWrite> kGains = { { 0, 0, 100 }, { 26, 1, 32768 }, { 51, 25, 0 } };

Layout layout(Speed speed = Speed::Single)
{
    return *layoutFor(CardType::H9652, speed);
}

Meters meters(SimCard &card, const Layout &l = layout())
{
    Meters m;
    if (!card.readMeters(l, m))
        m = {};
    return m;
}

// Takes every gain to 0, as a re-initialised card has it.
void clearGains(SimCard &card)
{
    card.setPresent(false);
    card.setPresent(true);
}

// An HDSPe's numbering is wider than the simulated 9652 accepts.
struct WideCard : SimCard {
    int writes = 0;
    bool writeGain(int, int, int) override
    {
        ++writes;
        return true;
    }
};

} // namespace

class TestCard : public QObject {
    Q_OBJECT
private slots:
    void describesItself()
    {
        SimCard card;
        QCOMPARE(card.identity(), QStringLiteral("sim-9652"));
        QCOMPARE(card.displayName(), QStringLiteral("Simulated HDSP 9652"));
        QVERIFY(card.type() == CardType::H9652);
        QVERIFY(card.speed() == Speed::Single);
        QVERIFY(!card.expansion().in && !card.expansion().out);
        QCOMPARE(card.writeCount(), 0);
    }

    void startsWithPlaybacksStraightThrough()
    {
        SimCard card;
        for (int src = 0; src < 52; ++src)
            for (int dst = 0; dst < 26; ++dst)
                QCOMPARE(card.readGain(src, dst), std::optional(src == 26 + dst ? 32768 : 0));
    }

    void storesWrites()
    {
        SimCard card;
        QVERIFY(card.writeGain(3, 4, 65535));
        QCOMPARE(card.readGain(3, 4), std::optional(65535));
        QCOMPARE(card.writeCount(), 1);
        card.resetWriteCount();
        QCOMPARE(card.writeCount(), 0);
    }

    void rejectsOutOfRange()
    {
        SimCard card;
        for (auto [src, dst] : { std::pair(-1, 0), std::pair(52, 0), std::pair(0, -1),
                                 std::pair(0, 26) }) {
            QVERIFY(!card.readGain(src, dst));
            QVERIFY(!card.writeGain(src, dst, 0));
        }
        QVERIFY(!card.writeGain(0, 0, -1));
        QVERIFY(!card.writeGain(0, 0, 65536));
        QCOMPARE(card.writeCount(), 0);
        QCOMPARE(card.readGain(0, 0), std::optional(0));
    }

    void failedWritesStoreNothing()
    {
        SimCard card;
        card.failWrites(true);
        QVERIFY(!card.writeGain(0, 0, 5));
        QCOMPARE(card.readGain(0, 0), std::optional(0));
        QCOMPARE(card.writeCount(), 0);
        card.failWrites(false);
        QVERIFY(card.writeGain(0, 0, 5));
    }

    void changesSpeed()
    {
        SimCard card;
        QSignalSpy changed(&card, &CardBackend::speedChanged);
        card.setSpeed(Speed::Single);
        QCOMPARE(changed.count(), 0);
        card.setSpeed(Speed::Double);
        QVERIFY(card.speed() == Speed::Double);
        QCOMPARE(changed.count(), 1);
        card.setSpeed(Speed::Quad); // the 9652 has none
        QVERIFY(card.speed() == Speed::Double);
        QCOMPARE(changed.count(), 1);
    }

    void disappearsAndReturnsCleared()
    {
        SimCard card;
        QSignalSpy lost(&card, &CardBackend::lost);
        QSignalSpy found(&card, &CardBackend::found);
        card.setPresent(true);
        QCOMPARE(found.count(), 0);
        QCOMPARE(card.readGain(26, 0), std::optional(32768));

        card.setPresent(false);
        QCOMPARE(lost.count(), 1);
        QVERIFY(!card.readGain(26, 0));
        QVERIFY(!card.writeGain(0, 0, 1));
        Meters m;
        QVERIFY(!card.readMeters(layout(), m));

        card.setPresent(true);
        QCOMPARE(found.count(), 1);
        QCOMPARE(card.readGain(26, 0), std::optional(0));
        QCOMPARE(card.writeCount(), 0);
    }

    void metersFollowTheLayout()
    {
        SimCard card;
        const Meters single = meters(card);
        QCOMPARE(single.peak.size(), size_t(78));
        QCOMPARE(single.rms.size(), size_t(78));
        QCOMPARE(single.over.size(), size_t(78));

        card.setSpeed(Speed::Double);
        Meters m = single;
        QVERIFY(card.readMeters(layout(Speed::Double), m));
        QCOMPARE(m.peak.size(), size_t(42));
        QCOMPARE(m.rms.size(), size_t(42));
        QCOMPARE(m.over.size(), size_t(42));
    }

    void metersHaveSignalOnSomeSources()
    {
        SimCard card;
        double now = 0.0;
        card.setClock([&] { return now; });
        for (int step = 0; step < 200; ++step) {
            now = step * 0.05;
            const Meters m = meters(card);
            QCOMPARE(m.peak.size(), size_t(78));
            for (int i = 0; i < 78; ++i) {
                QVERIFY(m.rms[i] >= 0.0f && m.rms[i] <= m.peak[i] && m.peak[i] <= 1.0f);
                if (i < kPlayback1) // 10 inputs
                    QCOMPARE(m.peak[i] > 0.0f, i < 10);
                else if (i < kOutput1) // 8 playbacks
                    QCOMPARE(m.peak[i] > 0.0f, i - kPlayback1 < 8);
            }
        }
    }

    // As a Digiface does: the peak where the outputs' RMS would be.
    void canLackOutputRms()
    {
        SimCard card;
        card.setClock([] { return 1.0; });
        QVERIFY(card.hasOutputRms());
        card.setOutputRms(false);
        QVERIFY(!card.hasOutputRms());
        const Meters m = meters(card);
        QVERIFY(m.peak[kOutput1] > 0.0f);
        for (int i = kOutput1; i < 78; ++i)
            QCOMPARE(m.rms[i], m.peak[i]);
        QVERIFY(m.rms[kPlayback1] < m.peak[kPlayback1]);
    }

    void metersDependOnlyOnTime()
    {
        SimCard a, b;
        double now = 1.5;
        a.setClock([&] { return now; });
        b.setClock([&] { return now; });
        const Meters first = meters(a);
        QVERIFY(meters(b).peak == first.peak);
        QVERIFY(meters(a).peak == first.peak);
        now = 1.6;
        QVERIFY(meters(a).peak != first.peak);
    }

    void outputMetersFollowGains()
    {
        SimCard card;
        card.setClock([] { return 1.0; });
        clearGains(card);
        Meters m = meters(card);
        QCOMPARE(m.peak[kOutput1], 0.0f);

        QVERIFY(card.writeGain(0, 0, 32768));
        m = meters(card);
        QCOMPARE(m.peak[kOutput1], m.peak[0]);
        QCOMPARE(m.rms[kOutput1], m.rms[0]);
        QCOMPARE(m.peak[kOutput1 + 1], 0.0f);

        QVERIFY(card.writeGain(0, 0, 16384));
        QCOMPARE(meters(card).peak[kOutput1], m.peak[0] / 2);

        // Playback sources sit 26 up, and powers add.
        QVERIFY(card.writeGain(0, 0, 32768));
        QVERIFY(card.writeGain(26, 0, 32768));
        m = meters(card);
        QCOMPARE(m.peak[kOutput1], std::hypot(m.peak[0], m.peak[kPlayback1]));
        QCOMPARE(m.rms[kOutput1], std::hypot(m.rms[0], m.rms[kPlayback1]));
        QVERIFY(!m.over[kOutput1]);
    }

    // At double speed a channel's number in the mixer is not its place in the row.
    void outputMetersFollowGainsAtDoubleSpeed()
    {
        SimCard card;
        card.setClock([] { return 1.0; });
        clearGains(card);
        card.setSpeed(Speed::Double);
        const Layout l = layout(Speed::Double);
        QCOMPARE(l.inputs[1].hw, 3);
        QCOMPARE(l.playbacks[2].hw, 5);
        QCOMPARE(l.outputs[5].hw, 9);
        const size_t outputs = l.inputs.size() + l.playbacks.size();
        const auto heard = [&](const Meters &m) {
            std::vector<size_t> out;
            for (size_t i = outputs; i < m.peak.size(); ++i)
                if (m.peak[i] > 0.0f)
                    out.push_back(i - outputs);
            return out;
        };
        QVERIFY(card.writeGain(3, 9, 32768));
        Meters m = meters(card, l);
        QCOMPARE(heard(m), std::vector<size_t>{ 5 });
        QCOMPARE(m.peak[outputs + 5], m.peak[1]);
        QVERIFY(card.writeGain(26 + 5, 24, 32768));
        m = meters(card, l);
        QCOMPARE(heard(m), std::vector<size_t>({ 5, 12 }));
        QCOMPARE(m.peak[outputs + 12], m.peak[l.inputs.size() + 2]);
        // Crosspoints without a strip are heard nowhere.
        clearGains(card);
        QVERIFY(card.writeGain(0, 9, 32768));
        QVERIFY(card.writeGain(3, 4, 32768));
        QCOMPARE(heard(meters(card, l)), std::vector<size_t>());
    }

    void outputMetersClampAndFlagOver()
    {
        SimCard card;
        card.setClock([] { return 1.0; });
        for (int ch = 0; ch < 10; ++ch) {
            QVERIFY(card.writeGain(ch, 0, 65535));
            QVERIFY(card.writeGain(26 + ch, 0, 65535));
        }
        const Meters m = meters(card);
        QCOMPARE(m.peak[kOutput1], 1.0f);
        QVERIFY(m.rms[kOutput1] <= 1.0f);
        QVERIFY(m.over[kOutput1]);
        QVERIFY(!m.over[0]);
        QVERIFY(!m.over[kOutput1 + 2]);
    }

    // So that every threshold can be tried.
    void overCountsVary()
    {
        SimCard card;
        double now = 0;
        card.setClock([&] { return now; });
        clearGains(card);
        QVERIFY(card.writeGain(26, 0, 65535));
        std::set<int> counts;
        for (; now < 60; now += 0.02)
            counts.insert(meters(card).over[kOutput1]);
        QCOMPARE(*counts.begin(), 0);
        QVERIFY(counts.contains(1) && counts.contains(3) && *counts.rbegin() >= 10);
        QVERIFY(card.writeGain(27, 0, 65535));
        QVERIFY(card.writeGain(28, 0, 65535));
        for (; now < 120; now += 0.02)
            counts.insert(meters(card).over[kOutput1]);
        QCOMPARE(*counts.rbegin(), 15);
    }

    void seededGainsAreNotRewritten()
    {
        SimCard card;
        GainWriter writer(card);
        writer.seed(kGains);
        QCOMPARE(writer.flush(kGains), 0);
        QCOMPARE(card.writeCount(), 0);

        std::vector<GainWrite> wanted = kGains;
        wanted[1].value = 200;
        QCOMPARE(writer.flush(wanted), 1);
        QCOMPARE(card.writeCount(), 1);
        QCOMPARE(card.readGain(26, 1), std::optional(200));
        QCOMPARE(writer.flush(wanted), 0);
    }

    void unseededWritesEverything()
    {
        SimCard card;
        GainWriter writer(card);
        QCOMPARE(writer.flush(kGains), 3);
        QCOMPARE(card.writeCount(), 3);
    }

    void seedReplacesWhatWasKnown()
    {
        SimCard card;
        GainWriter writer(card);
        QCOMPARE(writer.flush(kGains), 3);
        writer.seed({ kGains[0] });
        QCOMPARE(writer.flush(kGains), 2);
    }

    void tiedCrosspointsAreWrittenTogether()
    {
        SimCard card;
        GainWriter writer(card);
        std::vector<GainWrite> wanted = { { 0, 0, 100 }, { 0, 1, 0 }, { 26, 1, 32768 } };
        writer.seed(wanted);
        writer.tie(0, 0, 1);
        QCOMPARE(writer.flush(wanted), 0);
        wanted[2].value = 5; // another source
        QCOMPARE(writer.flush(wanted), 1);

        wanted[1].value = 7;
        card.failWrites(true);
        QCOMPARE(writer.flush(wanted), 0);
        card.failWrites(false);
        QCOMPARE(writer.flush(wanted), 2); // still both after a failure
        QCOMPARE(card.readGain(0, 0), std::optional(100));
        wanted[1].value = 8;
        QCOMPARE(writer.flush(wanted), 1); // no longer tied

        writer.tie(0, 0, 1);
        writer.seed(wanted); // forgets the tie
        wanted[1].value = 9;
        QCOMPARE(writer.flush(wanted), 1);
    }

    void failedWriteIsRetried()
    {
        SimCard card;
        GainWriter writer(card);
        card.failWrites(true);
        QCOMPARE(writer.flush(kGains), 0);
        QVERIFY(!writer.holds(kGains));
        card.failWrites(false);
        QCOMPARE(writer.flush(kGains), 3);
        QVERIFY(writer.holds(kGains));
        QCOMPARE(card.readGain(26, 1), std::optional(32768));
    }

    // After a failure nobody knows what the card holds, so even the old value
    // must be written again.
    void failedWriteForgetsTheOldValue()
    {
        SimCard card;
        GainWriter writer(card);
        writer.seed({ { 0, 0, 100 } });
        card.failWrites(true);
        QCOMPARE(writer.flush({ { 0, 0, 200 } }), 0);
        card.failWrites(false);
        QCOMPARE(writer.flush({ { 0, 0, 100 } }), 1);
        QCOMPARE(card.readGain(0, 0), std::optional(100));
        QCOMPARE(writer.flush({ { 0, 0, 100 } }), 0);
    }

    void writerCoversHdspeNumbering()
    {
        WideCard card;
        GainWriter writer(card);
        const std::vector<GainWrite> wanted = { { 127, 63, 1 }, { 64, 0, 2 }, { 63, 63, 3 } };
        QCOMPARE(writer.flush(wanted), 3);
        QCOMPARE(writer.flush(wanted), 0);
        // No card has these; they must not alias another crosspoint.
        QCOMPARE(writer.flush({ { 128, 0, 1 }, { 0, 64, 1 }, { -1, 0, 1 }, { 0, -1, 1 } }), 0);
        QCOMPARE(card.writes, 3);
    }
};

QTEST_GUILESS_MAIN(TestCard)
#include "tst_card.moc"
