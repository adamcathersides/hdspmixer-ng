// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/layout.h"

#include <QtTest>

#include <set>

using namespace hdsp;
using Ints = QList<int>;

Q_DECLARE_METATYPE(hdsp::CardType)
Q_DECLARE_METATYPE(hdsp::Speed)

namespace {

constexpr CardType kAllTypes[] = {
    CardType::Multiface, CardType::Digiface, CardType::Rpm,
    CardType::H9652,     CardType::H9632,    CardType::Madi,
    CardType::Aes,       CardType::RayDat,   CardType::Aio,
};
constexpr Speed kAllSpeeds[] = { Speed::Single, Speed::Double, Speed::Quad };
constexpr Expansion kAllExpansions[] = {
    { false, false }, { true, false }, { false, true }, { true, true },
};

// Calls f for every layout that exists.
template <typename F>
void forEachLayout(F f)
{
    for (CardType type : kAllTypes)
        for (Speed speed : kAllSpeeds)
            for (Expansion exp : kAllExpansions)
                if (auto layout = layoutFor(type, speed, exp))
                    f(type, speed, exp, *layout);
}

Ints hwOf(const std::vector<Channel> &row)
{
    Ints out;
    for (const Channel &c : row)
        out << c.hw;
    return out;
}

Ints meterOf(const std::vector<Channel> &row)
{
    Ints out;
    for (const Channel &c : row)
        out << c.meter;
    return out;
}

Ints leftOf(const std::vector<OutputPair> &pairs)
{
    Ints out;
    for (const OutputPair &p : pairs)
        out << p.hwLeft;
    return out;
}

QStringList namesOf(const std::vector<Channel> &row)
{
    QStringList out;
    for (const Channel &c : row)
        out << QString::fromStdString(c.name);
    return out;
}

QStringList idsOf(const std::vector<Channel> &row)
{
    QStringList out;
    for (const Channel &c : row)
        out << QString::fromStdString(c.id);
    return out;
}

} // namespace

class TestLayout : public QObject
{
    Q_OBJECT

private slots:
    // Literal values from HDSPMixerCard::adjustSettings (and, for the 9632
    // expansion boards, actualizeStrips) in the original hdspmixer.
    // inputs == 0 means the card lacks that speed.
    void channelCounts_data()
    {
        QTest::addColumn<CardType>("type");
        QTest::addColumn<Speed>("speed");
        QTest::addColumn<bool>("aebIn");
        QTest::addColumn<bool>("aebOut");
        QTest::addColumn<int>("inputs");
        QTest::addColumn<int>("playbacks");
        QTest::addColumn<int>("outputs");

        const auto row = [](const char *tag, CardType type, Speed speed, int in, int play,
                            int out, bool aebIn = false, bool aebOut = false) {
            QTest::newRow(tag) << type << speed << aebIn << aebOut << in << play << out;
        };
        using T = CardType;
        const Speed ss = Speed::Single, ds = Speed::Double, qs = Speed::Quad;

        row("multiface ss", T::Multiface, ss, 18, 18, 20);
        row("multiface ds", T::Multiface, ds, 14, 14, 16);
        row("multiface qs", T::Multiface, qs, 0, 0, 0);
        row("digiface ss", T::Digiface, ss, 26, 26, 28);
        row("digiface ds", T::Digiface, ds, 14, 14, 16);
        row("digiface qs", T::Digiface, qs, 0, 0, 0);
        row("rpm ss", T::Rpm, ss, 5, 6, 6);
        row("rpm ds", T::Rpm, ds, 5, 6, 6);
        row("rpm qs", T::Rpm, qs, 0, 0, 0);
        row("9652 ss", T::H9652, ss, 26, 26, 26);
        row("9652 ds", T::H9652, ds, 14, 14, 14);
        row("9652 qs", T::H9652, qs, 0, 0, 0);
        row("9632 ss", T::H9632, ss, 12, 12, 12);
        row("9632 ds", T::H9632, ds, 8, 8, 8);
        row("9632 qs", T::H9632, qs, 4, 4, 4);
        row("9632 ss aebi", T::H9632, ss, 16, 12, 12, true, false);
        row("9632 ds aebi", T::H9632, ds, 12, 8, 8, true, false);
        row("9632 qs aebi", T::H9632, qs, 8, 4, 4, true, false);
        row("9632 ss aebo", T::H9632, ss, 12, 16, 16, false, true);
        row("9632 ds aebo", T::H9632, ds, 8, 12, 12, false, true);
        row("9632 qs aebo", T::H9632, qs, 4, 8, 8, false, true);
        row("9632 ss both", T::H9632, ss, 16, 16, 16, true, true);
        row("9632 ds both", T::H9632, ds, 12, 12, 12, true, true);
        row("9632 qs both", T::H9632, qs, 8, 8, 8, true, true);
        row("madi ss", T::Madi, ss, 64, 64, 64);
        row("madi ds", T::Madi, ds, 32, 32, 32);
        row("madi qs", T::Madi, qs, 16, 16, 16);
        row("aes ss", T::Aes, ss, 16, 16, 16);
        row("aes ds", T::Aes, ds, 16, 16, 16);
        row("aes qs", T::Aes, qs, 16, 16, 16);
        row("raydat ss", T::RayDat, ss, 36, 36, 36);
        row("raydat ds", T::RayDat, ds, 20, 20, 20);
        row("raydat qs", T::RayDat, qs, 12, 12, 12);
        row("aio ss", T::Aio, ss, 18, 20, 20);
        row("aio ds", T::Aio, ds, 14, 16, 16);
        row("aio qs", T::Aio, qs, 12, 14, 14);
    }

    void channelCounts()
    {
        QFETCH(CardType, type);
        QFETCH(Speed, speed);
        QFETCH(bool, aebIn);
        QFETCH(bool, aebOut);
        QFETCH(int, inputs);
        QFETCH(int, playbacks);
        QFETCH(int, outputs);

        const auto layout = layoutFor(type, speed, { aebIn, aebOut });
        QCOMPARE(layout.has_value(), inputs != 0);
        if (!layout)
            return;
        QCOMPARE(int(layout->inputs.size()), inputs);
        QCOMPARE(int(layout->playbacks.size()), playbacks);
        QCOMPARE(int(layout->outputs.size()), outputs);
    }

    void playbackOffsets()
    {
        const auto offset = [](CardType type) {
            return layoutFor(type, Speed::Single)->playbackOffset;
        };
        QCOMPARE(offset(CardType::Multiface), 26);
        QCOMPARE(offset(CardType::Digiface), 26);
        QCOMPARE(offset(CardType::Rpm), 26);
        QCOMPARE(offset(CardType::H9652), 26);
        QCOMPARE(offset(CardType::H9632), 16);
        QCOMPARE(offset(CardType::Madi), 64);
        QCOMPARE(offset(CardType::Aes), 64);
        QCOMPARE(offset(CardType::RayDat), 64);
        QCOMPARE(offset(CardType::Aio), 64);
    }

    void invariants()
    {
        forEachLayout([](CardType type, Speed speed, Expansion, const Layout &l) {
            const QByteArray where = QByteArray("type ") + QByteArray::number(int(type))
                                     + " speed " + QByteArray::number(int(speed));
            QVERIFY2(l.pairs.size() * 2 == l.outputs.size(), where);
            for (const auto *row : { &l.inputs, &l.playbacks, &l.outputs }) {
                std::set<std::string> ids;
                for (const Channel &c : *row) {
                    QVERIFY2(c.hw >= 0 && c.meter >= 0, where);
                    QVERIFY2(!c.id.empty() && !c.name.empty(), where);
                    QVERIFY2(ids.insert(c.id).second, where + " duplicate " + c.id.c_str());
                }
            }
            for (size_t i = 0; i < l.pairs.size(); ++i) {
                QCOMPARE(l.pairs[i].hwRight, l.pairs[i].hwLeft + 1);
                QCOMPARE(l.outputs[2 * i].hw, l.pairs[i].hwLeft);
                QCOMPARE(l.outputs[2 * i + 1].hw, l.pairs[i].hwRight);
            }
        });
    }

    // Saved channel names are keyed by id: a slower-speed id must exist at
    // single speed and carry the same label there.
    void idsAreStableAcrossSpeeds()
    {
        forEachLayout([](CardType type, Speed, Expansion exp, const Layout &l) {
            const Layout single = *layoutFor(type, Speed::Single, exp);
            const auto check = [](const std::vector<Channel> &row,
                                  const std::vector<Channel> &reference) {
                for (const Channel &c : row) {
                    const int at = idsOf(reference).indexOf(QString::fromStdString(c.id));
                    QVERIFY2(at >= 0, c.id.c_str());
                    QCOMPARE(c.name, reference[at].name);
                }
            };
            check(l.inputs, single.inputs);
            check(l.playbacks, single.playbacks);
            check(l.outputs, single.outputs);
        });
    }

    void h9652Single()
    {
        const Layout l = *layoutFor(CardType::H9652, Speed::Single);
        const QStringList names = {
            "ADAT1 1", "ADAT1 2", "ADAT1 3", "ADAT1 4", "ADAT1 5", "ADAT1 6", "ADAT1 7", "ADAT1 8",
            "ADAT2 1", "ADAT2 2", "ADAT2 3", "ADAT2 4", "ADAT2 5", "ADAT2 6", "ADAT2 7", "ADAT2 8",
            "ADAT3 1", "ADAT3 2", "ADAT3 3", "ADAT3 4", "ADAT3 5", "ADAT3 6", "ADAT3 7", "ADAT3 8",
            "SPDIF L", "SPDIF R",
        };
        const Ints hw = { 0,  1,  2,  3,  4,  5,  6,  7,  8,  9,  10, 11, 12,
                          13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25 };
        for (const auto *row : { &l.inputs, &l.playbacks, &l.outputs }) {
            QCOMPARE(namesOf(*row), names);
            QCOMPARE(hwOf(*row), hw);
            QCOMPARE(meterOf(*row), hw);
        }
        QCOMPARE(leftOf(l.pairs), Ints({ 0, 2, 4, 6, 8, 10, 12, 14, 16, 18, 20, 22, 24 }));
        QCOMPARE(idsOf(l.inputs).at(2), "adat1.3");
    }

    void h9652Double()
    {
        const Layout l = *layoutFor(CardType::H9652, Speed::Double);
        const Ints sources = { 1, 3, 5, 7, 9, 11, 13, 15, 17, 19, 21, 23, 24, 25 };
        const Ints meters = { 0, 1, 2, 3, 8, 9, 10, 11, 16, 17, 18, 19, 24, 25 };

        QCOMPARE(hwOf(l.inputs), sources);
        QCOMPARE(hwOf(l.playbacks), sources);
        QCOMPARE(hwOf(l.outputs), meters);
        QCOMPARE(leftOf(l.pairs), Ints({ 0, 2, 8, 10, 16, 18, 24 }));
        QCOMPARE(meterOf(l.inputs), meters);
        QCOMPARE(meterOf(l.playbacks), meters);
        QCOMPARE(meterOf(l.outputs), meters);
        QCOMPARE(idsOf(l.inputs).at(2), "adat1.3");
        QCOMPARE(namesOf(l.inputs).at(4), "ADAT2 1");
    }

    void headphoneOutputs()
    {
        const Layout mf = *layoutFor(CardType::Multiface, Speed::Single);
        QCOMPARE(hwOf(mf.outputs).mid(18), Ints({ 26, 27 }));
        QCOMPARE(meterOf(mf.outputs).mid(18), Ints({ 26, 27 }));
        QCOMPARE(idsOf(mf.outputs).mid(18), QStringList({ "phones.1", "phones.2" }));
        QCOMPARE(hwOf(mf.inputs).at(8), 16); // ADAT follows the eight analog channels

        const Layout df = *layoutFor(CardType::Digiface, Speed::Single);
        QCOMPARE(hwOf(df.outputs).mid(26), Ints({ 26, 27 }));
        QCOMPARE(meterOf(df.outputs).mid(26), Ints({ 26, 27 }));
        QCOMPARE(idsOf(df.outputs).mid(26), QStringList({ "phones.1", "phones.2" }));
    }

    void h9632Expansion()
    {
        const Layout in = *layoutFor(CardType::H9632, Speed::Single, { true, false });
        QCOMPARE(idsOf(in.inputs).mid(10),
                 QStringList({ "an.1", "an.2", "an.3", "an.4", "an.5", "an.6" }));
        QCOMPARE(idsOf(in.outputs).mid(10), QStringList({ "an.1", "an.2" }));

        const Layout out = *layoutFor(CardType::H9632, Speed::Quad, { false, true });
        QCOMPARE(namesOf(out.inputs), QStringList({ "SPDIF L", "SPDIF R", "AN 1", "AN 2" }));
        QCOMPARE(hwOf(out.outputs), Ints({ 8, 9, 10, 11, 12, 13, 14, 15 }));
        QCOMPARE(leftOf(out.pairs), Ints({ 8, 10, 12, 14 }));
    }

    void rpmRows()
    {
        const Layout l = *layoutFor(CardType::Rpm, Speed::Single);
        QCOMPARE(namesOf(l.inputs), QStringList({ "Phono 1 L", "Phono 1 R", "Phono 2 L",
                                                  "Phono 2 R", "Mic" }));
        QCOMPARE(namesOf(l.outputs),
                 QStringList({ "Main L", "Main R", "Mon L", "Mon R", "PH L", "PH R" }));
    }

    void raydatOrder()
    {
        const Layout l = *layoutFor(CardType::RayDat, Speed::Quad);
        QCOMPARE(hwOf(l.inputs), Ints({ 4, 5, 6, 7, 8, 9, 10, 11, 0, 1, 2, 3 }));
        QCOMPARE(leftOf(l.pairs), Ints({ 4, 6, 8, 10, 0, 2 }));
        QCOMPARE(idsOf(l.inputs).mid(6),
                 QStringList({ "adat4.1", "adat4.2", "aes.1", "aes.2", "spdif.1", "spdif.2" }));
    }

    // The numbers are ported as the original has them, including the doubtful ones.
    void aioNumbersAsOriginal()
    {
        const Layout l = *layoutFor(CardType::Aio, Speed::Double);
        QCOMPARE(hwOf(l.playbacks),
                 Ints({ 0, 1, 8, 9, 10, 11, 12, 14, 16, 18, 6, 7, 2, 3, 4, 5 }));
        QCOMPARE(hwOf(l.outputs),
                 Ints({ 0, 1, 8, 9, 10, 11, 12, 13, 16, 17, 6, 7, 2, 3, 4, 5 }));
        QCOMPARE(meterOf(l.outputs), hwOf(l.playbacks));
    }

    // With snd-hdspe, as in its hdspe_raio.c. Only the AIO's ADAT above 48 kHz differs.
    void sndHdspeNumbers()
    {
        const auto with = CardDriver::SndHdspe;
        const Layout ds = *layoutFor(CardType::Aio, Speed::Double, {}, with);
        QCOMPARE(hwOf(ds.inputs), Ints({ 0, 1, 8, 9, 10, 11, 12, 13, 14, 15, 2, 3, 4, 5 }));
        const Ints dsOut = { 0, 1, 8, 9, 10, 11, 12, 13, 14, 15, 6, 7, 2, 3, 4, 5 };
        const Layout qs = *layoutFor(CardType::Aio, Speed::Quad, {}, with);
        QCOMPARE(hwOf(qs.inputs), Ints({ 0, 1, 8, 9, 10, 11, 12, 13, 2, 3, 4, 5 }));
        const Ints qsOut = { 0, 1, 8, 9, 10, 11, 12, 13, 6, 7, 2, 3, 4, 5 };
        for (const auto &[l, out] : { std::pair(ds, dsOut), std::pair(qs, qsOut) }) {
            QCOMPARE(meterOf(l.inputs), hwOf(l.inputs));
            for (const auto *row : { &l.playbacks, &l.outputs }) {
                QCOMPARE(hwOf(*row), out);
                QCOMPARE(meterOf(*row), out);
            }
        }

        for (CardType type : { CardType::Madi, CardType::Aes, CardType::RayDat, CardType::Aio }) {
            for (Speed speed : { Speed::Single, Speed::Double, Speed::Quad }) {
                const Layout stock = *layoutFor(type, speed), other = *layoutFor(type, speed, {}, with);
                for (auto row : { &Layout::inputs, &Layout::playbacks, &Layout::outputs }) {
                    QCOMPARE(idsOf(other.*row), idsOf(stock.*row));
                    QCOMPARE(namesOf(other.*row), namesOf(stock.*row));
                    if (type != CardType::Aio || speed == Speed::Single) {
                        QCOMPARE(hwOf(other.*row), hwOf(stock.*row));
                        QCOMPARE(meterOf(other.*row), meterOf(stock.*row));
                    }
                }
            }
        }
    }

    // Not those of the original's strips, which are partly those of other channels.
    void aioNames()
    {
        const QStringList firstIds = { "an.1", "an.2", "aes.1", "aes.2", "spdif.1", "spdif.2" };
        const QStringList first = { "AN 1", "AN 2", "AES L", "AES R", "SPDIF L", "SPDIF R" };
        const QStringList phoneIds = { "phones.1", "phones.2" }, phones = { "PH L", "PH R" };
        const QStringList lastIds = { "aeb.1", "aeb.2", "aeb.3", "aeb.4" };
        const QStringList last = { "AEB 1", "AEB 2", "AEB 3", "AEB 4" };
        for (auto [speed, count] : { std::pair(Speed::Single, 8), std::pair(Speed::Double, 4),
                                     std::pair(Speed::Quad, 2) }) {
            QStringList adatIds, adat;
            for (int n = 1; n <= count; ++n) {
                adatIds << QStringLiteral("adat.%1").arg(n);
                adat << QStringLiteral("ADAT %1").arg(n);
            }
            const Layout l = *layoutFor(CardType::Aio, speed);
            QCOMPARE(idsOf(l.inputs), firstIds + adatIds + lastIds);
            QCOMPARE(namesOf(l.inputs), first + adat + last);
            for (const auto *row : { &l.playbacks, &l.outputs }) {
                QCOMPARE(idsOf(*row), firstIds + adatIds + phoneIds + lastIds);
                QCOMPARE(namesOf(*row), first + adat + phones + last);
            }
            // Where the driver has them, whatever the speed
            for (const auto *row : { &l.inputs, &l.playbacks, &l.outputs }) {
                QCOMPARE(hwOf(*row).mid(0, 6), Ints({ 0, 1, 8, 9, 10, 11 }));
                QCOMPARE(hwOf(*row).last(4), Ints({ 2, 3, 4, 5 }));
            }
            QCOMPARE(hwOf(l.outputs).mid(6 + count, 2), Ints({ 6, 7 }));
        }
    }

    void cardNames_data()
    {
        QTest::addColumn<QByteArray>("longName");
        QTest::addColumn<CardType>("type");

        const auto row = [](const char *name, CardType type) {
            QTest::newRow(name) << QByteArray(name) << type;
        };
        row("RME Hammerfall DSP + Multiface at 0xfc000000, irq 16", CardType::Multiface);
        row("RME Hammerfall DSP + Digiface at 0xfc000000, irq 16", CardType::Digiface);
        row("RME Hammerfall DSP + RPM at 0xfc000000, irq 16", CardType::Rpm);
        row("RME Hammerfall HDSP 9652 at 0xfc000000, irq 16", CardType::H9652);
        row("RME Hammerfall HDSP 9632 at 0xfc000000, irq 16", CardType::H9632);
        row("RME MADIface", CardType::Madi);
        row("RME MADI", CardType::Madi);
        row("RME AES32", CardType::Aes);
        row("RME RayDAT", CardType::RayDat);
        row("RME AIO", CardType::Aio);
    }

    void cardNames()
    {
        QFETCH(QByteArray, longName);
        QFETCH(CardType, type);
        const auto got = cardTypeFromLongName(longName.toStdString());
        QVERIFY(got.has_value());
        QCOMPARE(*got, type);
    }

    void unknownCardNames()
    {
        // No I/O box detected: the firmware is not loaded.
        QVERIFY(!cardTypeFromLongName("RME Hammerfall DSP"));
        QVERIFY(!cardTypeFromLongName("RME Hammerfall DSP at 0xfc000000, irq 16"));
        QVERIFY(!cardTypeFromLongName("HDA Intel PCH at 0xfc000000, irq 16"));
        QVERIFY(!cardTypeFromLongName(""));
    }
};

QTEST_GUILESS_MAIN(TestLayout)
#include "tst_layout.moc"
