// SPDX-License-Identifier: GPL-2.0-or-later
// The parts of the ALSA backend that need no card. Nothing here opens one.
#include "card/alsa_card.h"

#include <QtTest>

#include <array>
#include <cerrno>
#include <limits>

using namespace hdsp;

namespace {

constexpr uint32_t kFullPeak = 0x7fffff00;
constexpr uint64_t kFullRms = 1125899638407184ull * 8191;

Channel channel(int meter)
{
    return { 0, meter, "x.1", "x" };
}

} // namespace

class TestAlsaConvert : public QObject {
    Q_OBJECT
private slots:
    void peaks()
    {
        QCOMPARE(peakToLinear(0), 0.0f);
        QCOMPARE(peakToLinear(kFullPeak), 1.0f);
        QCOMPARE(peakToLinear(kFullPeak | 0xff), 1.0f); // the low byte is no level
        QCOMPARE(peakToLinear(0xff), 0.0f);
        QCOMPARE(peakToLinear(0x80000000), 0.0f); // nor is the top bit
        QCOMPARE(peakToLinear(0x40000000), 4194304.0f / 8388607.0f);
    }

    void overs()
    {
        QCOMPARE(overCount(0), 0);
        QCOMPARE(overCount(0x7fffff03), 3);
        QCOMPARE(overCount(0x7ffffff0), 0);
    }

    void rms()
    {
        QCOMPARE(rmsToLinear(0), 0.0f);
        QCOMPARE(rmsToLinear(kFullRms), 1.0f);
        QCOMPARE(rmsToLinear(kFullRms / 4), 0.5f);
        QCOMPARE(rmsToLinear(std::numeric_limits<uint64_t>::max()), 1.0f);
    }

    void speeds()
    {
        for (int rate : { 32000, 44100, 48000 })
            QVERIFY(speedFromRate(rate) == Speed::Single);
        for (int rate : { 48001, 64000, 96000 })
            QVERIFY(speedFromRate(rate) == Speed::Double);
        for (int rate : { 96001, 128000, 192000 })
            QVERIFY(speedFromRate(rate) == Speed::Quad);
        QVERIFY(!speedFromRate(0)); // the card has no clock
        QVERIFY(!speedFromRate(-1));
    }

    void namesAndIdentities()
    {
        const QString longName = "RME Hammerfall HDSP 9652 at 0xfc000000, irq 16";
        QCOMPARE(cardName(longName), "RME Hammerfall HDSP 9652");
        QCOMPARE(cardName("RME AIO"), "RME AIO");

        const QString path = "/sys/devices/pci0000:00/0000:00:1e.0/0000:05:00.0";
        QCOMPARE(cardIdentity(longName, path), "RME Hammerfall HDSP 9652 pci-0000:05:00.0");
        // The address and interrupt may change from boot to boot.
        QCOMPARE(cardIdentity("RME Hammerfall HDSP 9652 at 0xfd000000, irq 21", path),
                 cardIdentity(longName, path));
        QVERIFY(cardIdentity(longName, "/sys/devices/pci0000:00/0000:05:01.0")
                != cardIdentity(longName, path));
        QCOMPARE(cardIdentity(longName, ""), "RME Hammerfall HDSP 9652");
    }

    void recognisesMissingFirmware()
    {
        QVERIFY(lacksFirmware("RME Hammerfall DSP at 0xfc000000, irq 16"));
        QVERIFY(!lacksFirmware("RME Hammerfall DSP + Multiface at 0xfc000000, irq 16"));
        QVERIFY(!lacksFirmware("RME Hammerfall HDSP 9652 at 0xfc000000, irq 16"));
        QVERIFY(!lacksFirmware("HDA Intel PCH at 0xf7f10000 irq 30"));
    }

    // After any other error the card's descriptor may stay readable for ever.
    void eventErrors()
    {
        QVERIFY(!eventsAreBroken(0));
        QVERIFY(!eventsAreBroken(-EAGAIN)); // no more for now
        QVERIFY(!eventsAreBroken(-EINTR));
        QVERIFY(!eventsAreBroken(-ENODEV)); // closed at once, see lose()
        QVERIFY(eventsAreBroken(-EIO));
        QVERIFY(eventsAreBroken(-EBADFD));
    }

    void crosspointLimits()
    {
        const auto limits = [](CardType type, int sources, int destinations) {
            return hasCrosspoint(type, 0, 0) && hasCrosspoint(type, sources - 1, destinations - 1)
                   && !hasCrosspoint(type, sources, 0) && !hasCrosspoint(type, 0, destinations)
                   && !hasCrosspoint(type, -1, 0) && !hasCrosspoint(type, 0, -1);
        };
        QVERIFY(limits(CardType::H9652, 52, 26));
        QVERIFY(limits(CardType::H9632, 32, 16));
        QVERIFY(limits(CardType::Digiface, 52, 28)); // two more for the phones
        QVERIFY(limits(CardType::Multiface, 52, 28));
        QVERIFY(limits(CardType::Madi, 128, 64));
    }

    // Every channel of every layout must be reachable.
    void crosspointsCoverTheLayouts()
    {
        for (int t = int(CardType::Multiface); t <= int(CardType::Aio); ++t) {
            for (Speed speed : { Speed::Single, Speed::Double, Speed::Quad }) {
                const auto type = CardType(t);
                const auto l = layoutFor(type, speed, { true, true });
                if (!l)
                    continue;
                for (const Channel &out : l->outputs) {
                    for (const Channel &in : l->inputs)
                        QVERIFY(hasCrosspoint(type, in.hw, out.hw));
                    for (const Channel &play : l->playbacks)
                        QVERIFY(hasCrosspoint(type, play.hw + l->playbackOffset, out.hw));
                }
            }
        }
    }

    void metersFollowTheLayoutOrder()
    {
        Layout l;
        l.inputs = { channel(2), channel(0) };
        l.playbacks = { channel(1) };
        l.outputs = { channel(0), channel(2) };
        const std::array<uint32_t, 3> peaks = { 0, 0x40000000, kFullPeak | 2 };
        const std::array<unsigned long long, 3> rms = { kFullRms / 4, kFullRms, 0 };
        const MeterRow row{ peaks, rms };

        Meters m;
        m.peak.assign(99, 7.0f); // left over from another layout
        fillMeters(l, row, row, row, m);
        const float half = peakToLinear(0x40000000);
        QCOMPARE(m.peak, std::vector<float>({ 1.0f, 0.0f, half, 0.0f, 1.0f }));
        QCOMPARE(m.rms, std::vector<float>({ 0.0f, 0.5f, 1.0f, 0.5f, 0.0f }));
        QCOMPARE(m.over, std::vector<uint8_t>({ 2, 0, 0, 0, 2 }));
    }

    // At double speed neither a strip's place nor its number in the mixer says
    // where the driver has its level.
    void metersOfThe9652AtDoubleSpeed()
    {
        const Layout l = *layoutFor(CardType::H9652, Speed::Double);
        QCOMPARE(l.inputs[5].hw, 11);
        QCOMPARE(l.outputs[5].hw, 9);
        std::array<uint32_t, 26> peaks{};
        std::array<unsigned long long, 26> rms{};
        peaks[9] = kFullPeak;
        rms[9] = kFullRms;
        const MeterRow row{ peaks, rms };
        Meters m;
        fillMeters(l, row, row, row, m);
        QCOMPARE(m.peak.size(), size_t(42));
        for (size_t i = 0; i < 42; ++i) {
            QCOMPARE(m.peak[i], i % 14 == 5 ? 1.0f : 0.0f);
            QCOMPARE(m.rms[i], i % 14 == 5 ? 1.0f : 0.0f);
        }
    }

    // Multiface, Digiface and RPM report no output RMS.
    void rowWithoutRmsUsesThePeak()
    {
        Layout l;
        l.outputs = { channel(0) };
        const std::array<uint32_t, 1> peaks = { kFullPeak };
        Meters m;
        fillMeters(l, {}, {}, { peaks, {} }, m);
        QCOMPARE(m.rms, std::vector<float>({ 1.0f }));
    }

    void metersOutsideTheArraysAreSilent()
    {
        Layout l;
        l.inputs = { channel(1), channel(2), channel(-1) };
        const std::array<uint32_t, 2> peaks = { kFullPeak, kFullPeak };
        const std::array<unsigned long long, 1> rms = { kFullRms };
        Meters m;
        fillMeters(l, { peaks, rms }, {}, {}, m);
        QCOMPARE(m.peak, std::vector<float>({ 1.0f, 0.0f, 0.0f }));
        QCOMPARE(m.rms, std::vector<float>({ 0.0f, 0.0f, 0.0f }));
    }
};

QTEST_GUILESS_MAIN(TestAlsaConvert)
#include "tst_alsa_convert.moc"
