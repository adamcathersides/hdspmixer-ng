// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/gain.h"

#include <QtTest>

#include <cmath>
#include <limits>

using namespace hdsp;

namespace {

// HDSPMixerFader::posToInt from the original hdspmixer, the reference curve.
// Its fader travel is 0..137*8 = 1096, with a detent that snaps to 0 dB.
constexpr int kOrigTop = 137 * 8;
const int kOrigZeroDb =
    static_cast<int>(8.0 * (std::log(0.5 * (std::exp(3.0) - 1) + 1) * 137.0 / 3.0));

int origPosToInt(int p)
{
    double x, y;

    if (p == kOrigZeroDb) return 32768;
    if (p == kOrigTop) return 65535;
    if (p == 0) return 0;

    x = static_cast<double>(p) / static_cast<double>(kOrigTop);
    y = 65535.0 * (std::exp(3.0 * x) - 1.0) / (std::exp(3.0) - 1.0);
    if (y > 65535.0) y = 65535.0;
    if (y < 0.0) y = 0.0;
    return static_cast<int>(y);
}

} // namespace

class TestGain : public QObject
{
    Q_OBJECT

private slots:
    void sendFaderRange()
    {
        QCOMPARE(posToLevel(0), 0.0);
        QCOMPARE(posToLevel(1), 2.0);
        QVERIFY(qAbs(posToLevel(860.0 / 1096) - 1.0) < 0.002); // original's 0 dB detent
    }

    void outputFaderRange()
    {
        QCOMPARE(posToOutput(0), 0.0);
        QCOMPARE(posToOutput(1), 1.0);
        QCOMPARE(posToOutput(0.37), posToLevel(0.37) / 2);
    }

    void matchesOriginalCurve()
    {
        QCOMPARE(kOrigZeroDb, 860);
        for (int p = 0; p <= kOrigTop; ++p) {
            if (p == kOrigZeroDb)
                continue; // the original snaps this step to exactly 32768
            const int ours = crosspoint(posToLevel(p / 1096.0), 1.0, 1.0);
            const int orig = origPosToInt(p);
            QVERIFY2(qAbs(ours - orig) <= 2,
                     qPrintable(QStringLiteral("pos %1: %2 vs %3").arg(p).arg(ours).arg(orig)));
        }
    }

    void positionsRoundTrip()
    {
        QVERIFY(qAbs(levelToPos(posToLevel(0.37)) - 0.37) < 1e-9);
        QVERIFY(qAbs(outputToPos(posToOutput(0.37)) - 0.37) < 1e-9);
    }

    void positionsAndLevelsAreClamped()
    {
        const double nan = std::numeric_limits<double>::quiet_NaN();

        QCOMPARE(posToLevel(-0.5), 0.0);
        QCOMPARE(posToLevel(1.5), 2.0);
        QCOMPARE(posToLevel(nan), 0.0);
        QCOMPARE(posToOutput(1.5), 1.0);
        QCOMPARE(levelToPos(-1), 0.0);
        QCOMPARE(levelToPos(3), 1.0);
        QCOMPARE(levelToPos(nan), 0.0);
        QCOMPARE(outputToPos(2), 1.0);
    }

    void decibels()
    {
        QVERIFY(qIsInf(levelToDb(0)));
        QVERIFY(levelToDb(0) < 0);
        QCOMPARE(levelToDb(1), 0.0);
        QVERIFY(qAbs(levelToDb(kMaxLevel) - 6.0206) < 1e-4);
        QCOMPARE(dbToLevel(0), 1.0);
        QCOMPARE(dbToLevel(-20), 0.1);
        QCOMPARE(dbToLevel(levelToDb(0)), 0.0);
    }

    void crosspointValues()
    {
        QCOMPARE(crosspoint(1, 1, 1), 32768);
        QCOMPARE(crosspoint(2, 1, 1), 65535);
        QCOMPARE(crosspoint(2, 1, .5), 32768);
        QCOMPARE(crosspoint(1, .5, .5), 8192);
    }

    void crosspointRejectsBadInput()
    {
        const double inf = std::numeric_limits<double>::infinity();

        QCOMPARE(crosspoint(-1, 1, 1), 0);
        QCOMPARE(crosspoint(NAN, 1, 1), 0);
        QCOMPARE(crosspoint(1, NAN, 1), 0);
        QCOMPARE(crosspoint(1, 1, NAN), 0);
        QCOMPARE(crosspoint(-1, -1, 1), 0);
        QCOMPARE(crosspoint(inf, 1, 1), 0);
        QCOMPARE(crosspoint(inf, 0, 1), 0);
    }
};

QTEST_GUILESS_MAIN(TestGain)
#include "tst_gain.moc"
