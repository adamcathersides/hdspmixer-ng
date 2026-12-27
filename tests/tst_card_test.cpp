// SPDX-License-Identifier: GPL-2.0-or-later
#include "cardtest/card_test.h"
#include "cardtest/command.h"
#include "cardtest/sim_loop.h"

#include <QProcess>
#include <QTemporaryDir>
#include <QtTest>

#include <map>

using namespace hdsp;

namespace {

using Gains = std::map<std::pair<int, int>, int>;

Gains gainsOf(SimLoop &card)
{
    Gains gains;
    for (int src = 0; src < kMaxSources; ++src)
        for (int dst = 0; dst < kMaxDestinations; ++dst)
            if (const auto value = card.readGain(src, dst))
                gains[{ src, dst }] = *value;
    return gains;
}

CardTestResult test(SimLoop &card, int waits = -1)
{
    CardTestOptions options;
    options.rate = card.rate();
    options.wait = [&waits](int) { return waits < 0 || waits-- > 0; };
    return testCard(card, card, options);
}

QString text(const CardTestResult &result)
{
    return result.lines.join(u'\n');
}

} // namespace

class TestCardTest : public QObject {
    Q_OBJECT
private slots:
    void everyCardPasses_data()
    {
        QTest::addColumn<int>("type");
        QTest::addColumn<int>("driver");
        QTest::addColumn<QStringList>("rates");
        const QStringList two = { "48000 Hz", "96000 Hz" }, three = two + QStringList{ "192000 Hz" };
        const auto row = [](const char *name, CardType type, const QStringList &rates,
                            CardDriver driver = CardDriver::Stock) {
            QTest::newRow(name) << int(type) << int(driver) << rates;
        };
        row("Multiface", CardType::Multiface, two);
        row("Digiface", CardType::Digiface, two);
        row("RPM", CardType::Rpm, two);
        row("9652", CardType::H9652, two);
        row("9632", CardType::H9632, three);
        row("MADI", CardType::Madi, three);
        row("AES", CardType::Aes, three);
        row("RayDAT", CardType::RayDat, three);
        row("AIO", CardType::Aio, three);
        row("AIO, snd-hdspe", CardType::Aio, three, CardDriver::SndHdspe);
    }

    void everyCardPasses()
    {
        QFETCH(int, type);
        QFETCH(int, driver);
        QFETCH(QStringList, rates);
        SimLoop card(CardType(type), 48000, CardDriver(driver));
        card.writeGain(3, 2, 1234);
        const Gains before = gainsOf(card);
        const CardTestResult result = test(card);
        QVERIFY2(result.failed == 0, qPrintable(text(result)));
        QVERIFY(result.finished && result.restored);
        QVERIFY(result.passed > 20);
        QCOMPARE(result.lines.filter(QStringLiteral(" Hz")), rates);
        QCOMPARE(gainsOf(card), before);
        QCOMPARE(card.rate(), 48000);
        QVERIFY(!card.playing());
        QVERIFY(card.loudest() <= 0.01);
    }

    void goesBackToAnotherRate()
    {
        SimLoop card(CardType::H9632, 88200);
        const CardTestResult result = test(card);
        QVERIFY2(result.finished && !result.failed, qPrintable(text(result)));
        QCOMPARE(result.lines.filter(QStringLiteral(" Hz")).size(), 3);
        QCOMPARE(card.rate(), 88200);
    }

    void copesWithADriverThatOpensLoud()
    {
        SimLoop card(CardType::Aio, 48000, CardDriver::SndHdspe);
        card.opensLoud = true;
        card.writeGain(64, 0, 1234);
        const Gains before = gainsOf(card);
        const CardTestResult result = test(card);
        QVERIFY2(result.finished && !result.failed && result.restored, qPrintable(text(result)));
        QCOMPARE(gainsOf(card), before);
    }

    // As an HDSP 9652 does now and then
    void ignoresAStalePeak()
    {
        SimLoop card;
        card.staleEvery = 7;
        const CardTestResult result = test(card);
        QVERIFY2(result.finished && !result.failed, qPrintable(text(result)));
        QVERIFY(!result.measurements.filter(QStringLiteral("output 3 unsteady")).isEmpty());
        card.staleEvery = 1; // always is a fault
        QVERIFY(test(card).failed > 0);
    }

    void findsSwappedPlaybacks()
    {
        SimLoop card;
        card.wrongChannel = [](int c) { return c == 0 ? 1 : c == 1 ? 0 : c; };
        const CardTestResult result = test(card);
        QVERIFY(result.finished && result.restored && result.failed > 0);
        QVERIFY2(text(result).contains(QStringLiteral("but meter")), qPrintable(text(result)));
        const Layout layout = *layoutFor(CardType::H9652, Speed::Single);
        const QStringList first = result.measurements.filter(QStringLiteral("1 ADAT1 1 (source"));
        QVERIFY(!first.isEmpty());
        QVERIFY2(first[0].contains(QStringLiteral("| playbacks %1:-40.0 |").arg(layout.playbacks[1].meter)),
                 qPrintable(first[0]));
    }

    void findsSwappedOutputs()
    {
        SimLoop card;
        const Layout layout = *layoutFor(CardType::H9652, Speed::Single);
        const int a = layout.outputs[4].hw, b = layout.outputs[5].hw;
        card.onlyRate = 48000;
        card.wrongOutput = [a, b](int dst) { return dst == a ? b : dst == b ? a : dst; };
        const CardTestResult result = test(card);
        QCOMPARE(result.failed, 2 * 26); // both, from every playback
    }

    void findsWrongLevels()
    {
        SimLoop card;
        card.wrongLevel = [](double level) { return level * 0.9; };
        QVERIFY(test(card).failed > 0);
        card.wrongLevel = [](double level) { return std::min(level, 1.0); }; // nothing above 0 dB
        card.onlyRate = 48000;
        QCOMPARE(test(card).failed, 1);
        card.wrongLevel = [](double level) { return level + 0.01; }; // never silent
        QVERIFY(test(card).failed > 26);
    }

    void saysWhatTheClockForbids()
    {
        SimLoop card;
        card.onlyRate = 48000;
        const CardTestResult result = test(card);
        QVERIFY(result.finished && !result.failed && result.restored);
        QVERIFY(text(result).contains(QStringLiteral("96000 Hz: not tested")));
    }

    void waitsForAnotherProgram()
    {
        SimLoop card;
        card.busy = 5;
        QVERIFY(test(card).finished);
        card.busy = 1000;
        const Gains before = gainsOf(card);
        const CardTestResult result = test(card);
        QVERIFY(!result.finished && result.restored);
        QVERIFY(text(result).contains(QStringLiteral("Another program")));
        QCOMPARE(gainsOf(card), before);
    }

    // Wherever it is interrupted
    void restoresWhenInterrupted()
    {
        int all = 0; // waits of a whole test
        {
            SimLoop card;
            CardTestOptions options;
            options.wait = [&all](int) { return ++all > 0; };
            QVERIFY(testCard(card, card, options).finished);
        }
        QVERIFY(all > 100);
        for (int waits = 0; waits < all; ++waits) {
            SimLoop card;
            card.writeGain(3, 2, 1234);
            const Gains before = gainsOf(card);
            const CardTestResult result = test(card, waits);
            QVERIFY(!result.finished && result.restored);
            QCOMPARE(gainsOf(card), before);
            QCOMPARE(card.rate(), 48000);
            QVERIFY(!card.playing());
        }
    }

    void saysWhenItCannotRestore()
    {
        SimLoop card;
        card.writesLeft = 2000;
        const CardTestResult result = test(card);
        QVERIFY(!result.finished && !result.restored);
        QVERIFY(text(result).contains(QStringLiteral("could not be set back")));
    }

    void driverStatusHasNoSerialNumber()
    {
        QTemporaryDir dir;
        const auto put = [&dir](const char *name, const char *content) {
            QFile file(dir.filePath(name));
            QVERIFY(file.open(QIODevice::WriteOnly) && file.write(content) > 0);
        };
        put("hdspm", "RME HDSPe\nHW Serial: 12345\n\nClock: Master\n");
        put("ports.out", "1=AES.L\n");
        put("id", "DSP\n");
        QCOMPARE(driverStatus(dir.path()),
                 QStringList({ "Driver's file hdspm:", "  RME HDSPe", "  Clock: Master",
                               "Driver's file ports.out:", "  1=AES.L" }));
        QVERIFY(driverStatus(dir.filePath("none")).isEmpty());
    }

    void command_data()
    {
        QTest::addColumn<QByteArray>("answer");
        QTest::addColumn<QStringList>("more");
        QTest::addColumn<int>("exitCode");
        QTest::addColumn<int>("reports");
        QTest::newRow("yes") << QByteArray("yes\n") << QStringList() << 0 << 1;
        QTest::newRow("yes, this rate") << QByteArray("yes\n") << QStringList("--current-rate") << 0 << 1;
        QTest::newRow("no") << QByteArray("no\n") << QStringList() << 1 << 0;
        QTest::newRow("nothing") << QByteArray() << QStringList() << 1 << 0;
    }

    void command()
    {
        QFETCH(QByteArray, answer);
        QFETCH(QStringList, more);
        QFETCH(int, exitCode);
        QFETCH(int, reports);
        QTemporaryDir dir;
        QProcess program;
        program.setWorkingDirectory(dir.path());
        program.start(QStringLiteral(HDSPMIXERD_PATH),
                      QStringList{ "--test-card", "--sim", "--socket", dir.filePath("socket") } + more);
        QVERIFY(program.waitForStarted());
        program.write(answer);
        program.closeWriteChannel();
        QVERIFY(program.waitForFinished());
        QCOMPARE(program.exitCode(), exitCode);
        const QStringList files = QDir(dir.path()).entryList({ "hdspmixer-ng-card-test-*.txt" });
        QCOMPARE(files.size(), reports);
        if (!reports)
            return;
        QFile file(dir.filePath(files.first()));
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QByteArray report = file.readAll();
        QVERIFY(report.contains("48000 Hz"));
        QCOMPARE(report.contains("96000 Hz"), more.isEmpty());
        QVERIFY(program.readAllStandardOutput().contains("TURN OFF YOUR SPEAKERS"));
        QVERIFY2(report.contains("All right") && report.contains("Levels set back: yes"), report);
        QVERIFY2(report.contains("| playbacks 0:-40.0 | outputs 0:"), report);
        QVERIFY(!report.contains(QSysInfo::machineHostName().toUtf8()));
    }
};

QTEST_GUILESS_MAIN(TestCardTest)
#include "tst_card_test.moc"
