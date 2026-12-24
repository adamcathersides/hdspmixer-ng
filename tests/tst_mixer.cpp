// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/gain.h"
#include "core/mixer.h"

#include <QtTest>

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <random>
#include <set>
#include <tuple>

using namespace hdsp;
using enum Kind;
using enum Row;

namespace {

using Matrix = std::map<std::pair<int, int>, int>;

constexpr double kNan = std::numeric_limits<double>::quiet_NaN();
constexpr double kInf = std::numeric_limits<double>::infinity();

Mixer mixer(CardType type = CardType::H9652, Speed speed = Speed::Single)
{
    return Mixer(*layoutFor(type, speed));
}

Matrix matrix(const Mixer &m)
{
    Matrix out;
    for (const GainWrite &g : m.gains())
        out[{ g.src, g.dst }] = g.value;
    return out;
}

// -1 if gains() has no such crosspoint.
int gain(const Mixer &m, int src, int dst)
{
    const Matrix all = matrix(m);
    const auto it = all.find({ src, dst });
    return it == all.end() ? -1 : it->second;
}

double value(const Mixer &m, const ParamId &id)
{
    return m.get(id).value_or(kNan);
}

// Changes as path -> value, so that order does not matter.
std::map<std::string, double> byPath(const std::vector<Change> &changes)
{
    std::map<std::string, double> out;
    for (const Change &c : changes)
        out[toPath(c.id)] = c.value;
    return out;
}

using Changes = std::map<std::string, double>;

// Every reported change must be the value the model now holds.
bool changesMatchModel(const Mixer &m, const std::vector<Change> &changes)
{
    for (const Change &c : changes)
        if (m.get(c.id) != c.value)
            return false;
    return true;
}

// The condition in ORIG's HDSPMixerWindow::setMixer, with its names.
bool origSilent(bool gmute, bool gsolo, bool gsolo_active, bool mute, bool solo)
{
    return (gmute && mute && !(solo && gsolo)) || (gsolo && gsolo_active && !solo);
}

// The card of the control room tests: source 0 to Main's left, 1 to its right.
Mixer monitorMixer()
{
    Mixer m = mixer();
    m.setRoles({ 0, 1, { 12, -1, -1, -1 }, 25 });
    m.set({ SendLevel, Input, 0, 0 }, 1.0);
    m.set({ SendLevel, Input, 1, 0 }, 1.0);
    return m;
}

Mixer randomMixer(unsigned seed)
{
    std::mt19937 random(seed);
    std::uniform_real_distribution<double> unit(0.0, 1.0);
    Mixer m = mixer();
    for (const Change &c : m.all()) {
        switch (c.id.kind) {
        case SendLevel: // half of them off; loud ones could not be adopted
        case SendPan:
        case OutputLevel: m.set(c.id, unit(random) < 0.5 ? unit(random) : c.value); break;
        case Mute: m.set(c.id, unit(random) < 0.2); break;
        case Solo: m.set(c.id, unit(random) < 0.7); break;
        default: break;
        }
    }
    return m;
}

// Whether all gains to other pairs are the same. (Hardware pair n is 2n, 2n + 1.)
bool onlyPairsDiffer(const Matrix &a, const Matrix &b, const std::set<int> &pairs)
{
    return std::all_of(a.begin(), a.end(), [&](const auto &entry) {
        return pairs.contains(entry.first.second / 2) || b.at(entry.first) == entry.second;
    });
}

} // namespace

class TestMixer : public QObject
{
    Q_OBJECT

private slots:
    void muteGroups()
    {
        Mixer m = mixer();
        std::array<std::set<Strip>, kGroups> groups;
        groups[0] = { { Input, 0 }, { Playback, 3 }, { Output, 1 }, { Input, 500 } };
        groups[1] = { { Input, 0 }, { Input, 4 } };
        m.setMuteGroups(groups);
        const auto silent = [&] {
            std::string all;
            for (Row row : { Input, Playback, Output })
                for (int ch = 0; ch < 26; ++ch)
                    if (!m.audible(row, ch))
                        all += (row == Input ? "i" : row == Playback ? "p" : "o") + std::to_string(ch) + " ";
            return all;
        };
        QCOMPARE(silent(), "");
        // The members keep their own switches.
        QCOMPARE(m.set({ MuteGroup, {}, 0 }, 1.0).size(), size_t(1));
        QCOMPARE(silent(), "i0 p3 ");
        QVERIFY(m.muted(Input, 0) && !m.muted(Input, 4) && !m.muted(Output, 1) && !m.muted(Input, 500));
        QCOMPARE(value(m, { Mute, Input, 0 }), 0.0);
        m.set({ Mute, Playback, 3 }, 1.0);
        m.set({ Mute, Input, 9 }, 1.0);
        QCOMPARE(silent(), "i0 i9 p3 ");
        // Those of two groups stay until both are off, those muted by hand after that.
        m.set({ MuteGroup, {}, 1 }, 1.0);
        QCOMPARE(silent(), "i0 i4 i9 p3 ");
        m.set({ MuteGroup, {}, 0 }, 0.0);
        QCOMPARE(silent(), "i0 i4 i9 p3 ");
        m.set({ MuteGroup, {}, 1 }, 0.0);
        QCOMPARE(silent(), "i9 p3 ");
        // Linked strips are in the groups of both.
        m.set({ MuteGroup, {}, 1 }, 1.0);
        m.set({ Link, Input, 4 }, 1.0);
        QCOMPARE(silent(), "i0 i4 i5 i9 p3 ");
        // The master switches count as for any mute.
        m.set({ MuteMaster }, 0.0);
        QCOMPARE(silent(), "");
        m.set({ MuteMaster }, 1.0);
        m.set({ Solo, Input, 0 }, 1.0);
        QVERIFY(m.audible(Input, 0) && !m.audible(Input, 1));
    }

    void aMuteGroupSilencesTheCardAndAdoptionEndsIt()
    {
        Mixer m = mixer();
        m.setMuteGroups({ { { { Input, 0 } } } });
        m.set({ SendLevel, Input, 0, 0 }, 1.0);
        m.set({ SendLevel, Input, 1, 0 }, 1.0);
        m.set({ MuteGroup, {}, 0 }, 1.0);
        const std::vector<GainWrite> gains = m.gains();
        std::map<std::pair<int, int>, int> card;
        for (const GainWrite &g : gains) {
            card[{ g.src, g.dst }] = g.value;
            QVERIFY(g.src != 0 || g.value == 0);
        }
        QVERIFY(std::any_of(gains.begin(), gains.end(), [](const GainWrite &g) { return g.value > 0; }));
        card[{ 0, 0 }] = 1000; // another mixer has opened it
        const auto read = [&](int src, int dst) { return card[{ src, dst }]; };
        for (auto adopt : { &Mixer::adopt, &Mixer::adoptKeepingOutputs, &Mixer::adoptKeepingSwitches }) {
            Mixer other = m;
            (other.*adopt)(read);
            QCOMPARE(value(other, { MuteGroup, {}, 0 }), 0.0);
            for (const GainWrite &g : other.gains())
                QCOMPARE(g.value, read(g.src, g.dst));
            other.set({ MuteGroup, {}, 0 }, 1.0); // it still has its members
            QVERIFY(!other.audible(Input, 0));
        }
    }

    void paths()
    {
        QCOMPARE(toPath({ SendLevel, Input, 2, 1 }), "/input/3/send/2/level");
        QCOMPARE(toPath({ SendPan, Playback, 2, 1 }), "/playback/3/send/2/pan");
        QCOMPARE(toPath({ Mute, Input, 2 }), "/input/3/mute");
        QCOMPARE(toPath({ Solo, Playback, 2 }), "/playback/3/solo");
        QCOMPARE(toPath({ Link, Input, 2 }), "/input/3/link");
        QCOMPARE(toPath({ Link, Output, 4 }), "/output/5/link");
        QCOMPARE(toPath({ OutputLevel, Output, 4 }), "/output/5/level");
        QCOMPARE(toPath({ MuteMaster }), "/master/mute");
        QCOMPARE(toPath({ SoloMaster }), "/master/solo");
        QCOMPARE(toPath({ Dim }), "/master/dim");
        QCOMPARE(toPath({ DimLevel }), "/master/dimLevel");
        QCOMPARE(toPath({ Mono }), "/master/mono");
        QCOMPARE(toPath({ SpeakerB }), "/master/speakerB");
        QCOMPARE(toPath({ Talkback }), "/talkback/on");
        QCOMPARE(toPath({ TalkbackLevel }), "/talkback/level");
        QCOMPARE(toPath({ FaderGroup, Input, 0 }), "/group/fader/1");
        QCOMPARE(toPath({ MuteGroup, Input, 1 }), "/group/mute/2");
        QCOMPARE(toPath({ SoloGroup, Input, 3 }), "/group/solo/4");
    }

    void pathsRoundTrip()
    {
        const std::vector<Change> all = mixer().all();
        std::set<std::string> seen;
        for (const Change &c : all) {
            const std::string path = toPath(c.id);
            QVERIFY2(fromPath(path) == c.id, path.c_str());
            QVERIFY2(seen.insert(path).second, path.c_str());
        }
        // 52 sources with 13 levels, 13 pans, mute, solo and link; 26 outputs
        // with level and link; two masters; six monitor controls and 12 groups.
        const size_t mix = 52 * 29 + 26 * 2 + 2;
        QCOMPARE(all.size(), mix + 6 + 12);
        for (size_t i = 0; i < all.size(); ++i)
            QVERIFY2(isMixControl(all[i].id.kind) == (i < mix), toPath(all[i].id).c_str());
    }

    void badPaths_data()
    {
        QTest::addColumn<QByteArray>("path");
        for (const char *path :
             { "", "/", "input/1/mute", "/input/0/mute", "/input/x/mute", "/input/-1/mute",
               "/input/+1/mute", "/input/01/mute", "/input/1x/mute", "/input//mute",
               "/input/99999999999/mute", "/input/1", "/input/1/", "/input/1/mute/",
               "/input/1/mute/x", "/input/1/level", "/input/1/pan", "/input/1/send/2",
               "/input/1/send/2/", "/input/1/send/0/level", "/input/1/send/x/level",
               "/input/1/send/2/mute", "/input/1/send/2/level/x", "/output/1/mute",
               "/output/1/solo", "/output/1/send/1/level", "/output/1/pan", "/master/link",
               "/master/1/mute", "/master", "/other/1/mute", "/Input/1/mute", " /input/1/mute",
               "/group/fader/5", "/group/fader/0", "/group/fader", "/group/fader/1/", "/group/link/1",
               "/group", "/talkback/1", "/talkback", "/talkback/on/1", "/master/dim/1",
               "/master/dimlevel", "/input/1/dim" })
            QTest::addRow("'%s'", path) << QByteArray(path);
    }
    void badPaths()
    {
        QFETCH(QByteArray, path);
        QVERIFY(!fromPath(path.toStdString()));
    }

    void invalidIds_data()
    {
        QTest::addColumn<int>("kind");
        QTest::addColumn<int>("row");
        QTest::addColumn<int>("ch");
        QTest::addColumn<int>("pair");
        const auto add = [](const char *name, ParamId id) {
            QTest::newRow(name) << int(id.kind) << int(id.row) << id.ch << id.pair;
        };
        add("input 99", { Mute, Input, 99 });
        add("first input past the end", { Mute, Input, 26 });
        add("first playback past the end", { Mute, Playback, 26 });
        add("first output past the end", { OutputLevel, Output, 26 });
        add("first pair past the end", { SendLevel, Input, 0, 13 });
        add("negative channel", { Mute, Playback, -1 });
        add("negative pair", { SendLevel, Playback, 0, -1 });
        add("link past the end", { Link, Input, 26 });
        add("output send level", { SendLevel, Output, 0, 0 });
        add("output send pan", { SendPan, Output, 0, 0 });
        add("output mute", { Mute, Output, 0 });
        add("output solo", { Solo, Output, 0 });
        add("output level on an input", { OutputLevel, Input, 0 });
        add("mute with a pair", { Mute, Input, 0, 1 });
        add("solo with a pair", { Solo, Input, 0, 1 });
        add("link with a pair", { Link, Input, 0, 1 });
        add("output level with a pair", { OutputLevel, Output, 0, 1 });
        add("master with a row", { MuteMaster, Playback });
        add("master with a channel", { SoloMaster, Input, 1 });
        add("master with a pair", { MuteMaster, Input, 0, 1 });
        add("dim with a row", { Dim, Output });
        add("talkback with a channel", { Talkback, Input, 1 });
        add("group 5", { FaderGroup, Input, 4 });
        add("group -1", { SoloGroup, Input, -1 });
        add("group with a row", { MuteGroup, Playback, 0 });
        add("group with a pair", { MuteGroup, Input, 0, 1 });
    }
    void invalidIds()
    {
        QFETCH(int, kind);
        QFETCH(int, row);
        QFETCH(int, ch);
        QFETCH(int, pair);
        const ParamId id{ Kind(kind), Row(row), ch, pair };
        Mixer m = mixer();
        const Changes before = byPath(m.all());
        QVERIFY(!m.get(id));
        QVERIFY(m.set(id, 0.5).empty());
        QVERIFY(m.set(id, 1.0).empty());
        QVERIFY(byPath(m.all()) == before);
    }

    void defaults()
    {
        const Mixer m = mixer();
        for (const Change &c : m.all()) {
            double expected = 0.0;
            if (c.id.kind == SendPan)
                expected = c.id.ch % 2;
            else if (c.id.kind == OutputLevel || c.id.kind == MuteMaster || c.id.kind == SoloMaster
                     || c.id.kind == TalkbackLevel || c.id.kind == FaderGroup || c.id.kind == SoloGroup)
                expected = 1.0;
            else if (c.id.kind == DimLevel)
                expected = 0.1;
            QVERIFY2(c.value == expected, toPath(c.id).c_str());
            QVERIFY2(m.get(c.id) == c.value, toPath(c.id).c_str());
        }
        for (const GainWrite &g : m.gains())
            QCOMPARE(g.value, 0);
    }

    void setClampsAndReports()
    {
        Mixer m = mixer();
        const ParamId level{ SendLevel, Input, 0, 0 };
        QVERIFY(byPath(m.set(level, 5.0)) == (Changes{ { "/input/1/send/1/level", 2.0 } }));
        QCOMPARE(value(m, level), 2.0);
        QVERIFY(m.set(level, 2.0).empty());
        QVERIFY(m.set(level, 7.0).empty());
        for (double bad : { kNan, kInf, -kInf }) {
            QVERIFY(m.set(level, bad).empty());
            QCOMPARE(value(m, level), 2.0);
        }
        m.set(level, -1.0);
        QCOMPARE(value(m, level), 0.0);

        const ParamId pan{ SendPan, Input, 0, 0 };
        m.set(pan, 3.0);
        QCOMPARE(value(m, pan), 1.0);
        m.set(pan, -3.0);
        QCOMPARE(value(m, pan), 0.0);

        // Outputs stop at 0 dB.
        const ParamId out{ OutputLevel, Output, 0 };
        QVERIFY(m.set(out, 5.0).empty());
        QCOMPARE(value(m, out), 1.0);

        const ParamId mute{ Mute, Input, 0 };
        m.set(mute, 127.0);
        QCOMPARE(value(m, mute), 1.0);
        m.set(mute, 0.4);
        QCOMPARE(value(m, mute), 0.0);
        m.set(mute, 0.5);
        QCOMPARE(value(m, mute), 1.0);
    }

    void routing()
    {
        Mixer m = mixer();
        m.set({ SendLevel, Playback, 0, 0 }, 1.0);
        QCOMPARE(gain(m, 26, 0), 32768);
        QCOMPARE(gain(m, 26, 1), 0);
        m.set({ SendPan, Playback, 0, 0 }, 0.5);
        QCOMPARE(gain(m, 26, 0), 16384);
        QCOMPARE(gain(m, 26, 1), 16384);
        m.set({ OutputLevel, Output, 1 }, 0.5);
        QCOMPARE(gain(m, 26, 0), 16384);
        QCOMPARE(gain(m, 26, 1), 8192);
        // cell() is before mute and output level.
        m.set({ Mute, Playback, 0 }, 1.0);
        QCOMPARE(m.cell(Playback, 0, 1), 0.5);
        QCOMPARE(gain(m, 26, 1), 0);
    }

    void gainsCoverEveryCrosspointOnce()
    {
        const std::vector<GainWrite> gains = mixer().gains();
        std::set<std::pair<int, int>> seen;
        for (const GainWrite &g : gains) {
            QVERIFY(g.src >= 0 && g.src < 52 && g.dst >= 0 && g.dst < 26);
            seen.insert({ g.src, g.dst });
        }
        QCOMPARE(gains.size(), size_t(52 * 26));
        QCOMPARE(seen.size(), size_t(52 * 26));
    }

    // Strip numbers and hardware numbers differ in double speed.
    void hardwareNumbering()
    {
        Mixer m = mixer(CardType::H9652, Speed::Double);
        m.set({ SendLevel, Input, 0, 2 }, 1.0);    // input 1 is hw 1, pair 3 is 8 and 9
        m.set({ SendLevel, Playback, 1, 2 }, 0.5); // playback 2 is hw 3
        QCOMPARE(gain(m, 1, 8), 32768);
        QCOMPARE(gain(m, 26 + 3, 9), 16384);
        QCOMPARE(m.gains().size(), size_t(28 * 14));

        Mixer aio = mixer(CardType::Aio);
        aio.set({ SendLevel, Playback, 2, 7 }, 1.0); // hw 8, to the phones at 6 and 7
        QCOMPARE(gain(aio, 64 + 8, 6), 32768);
    }

    void silenceRule()
    {
        for (int bits = 0; bits < 32; ++bits) {
            const bool gmute = bits & 1, gsolo = bits & 2, mute = bits & 4, solo = bits & 8,
                       otherSolo = bits & 16;
            for (Row row : { Input, Playback }) {
                const Row otherRow = row == Input ? Playback : Input;
                Mixer m = mixer();
                m.set({ MuteMaster }, gmute);
                m.set({ SoloMaster }, gsolo);
                m.set({ Mute, row, 2 }, mute);
                m.set({ Solo, row, 2 }, solo);
                m.set({ Solo, otherRow, 5 }, otherSolo);
                m.set({ SendLevel, row, 2, 0 }, 1.0);
                const bool silent = origSilent(gmute, gsolo, solo || otherSolo, mute, solo);
                const QByteArray what = "combination " + QByteArray::number(bits);
                QVERIFY2(m.audible(row, 2) == !silent, what);
                const int src = row == Input ? 2 : 26 + 2;
                QVERIFY2(gain(m, src, 0) == (silent ? 0 : 32768), what);
            }
        }
    }

    void audibleOutsideSources()
    {
        Mixer m = mixer();
        m.set({ Solo, Input, 0 }, 1.0);
        QVERIFY(m.audible(Output, 25));
        QVERIFY(!m.audible(Output, 26));
        QVERIFY(!m.audible(Input, 26));
        QVERIFY(!m.audible(Input, -1));
    }

    void linkOnCopiesOddLevels_data()
    {
        QTest::addColumn<int>("setOn");
        QTest::newRow("odd strip") << 2;
        QTest::newRow("even strip") << 3;
    }
    void linkOnCopiesOddLevels()
    {
        QFETCH(int, setOn);
        for (Row row : { Input, Playback }) {
            const std::string prefix = row == Input ? "/input/" : "/playback/";
            Mixer m = mixer();
            m.set({ SendLevel, row, 2, 0 }, 0.5);
            m.set({ SendLevel, row, 2, 12 }, 0.25);
            m.set({ SendLevel, row, 3, 0 }, 1.5);
            m.set({ SendLevel, row, 3, 1 }, 1.0);
            const auto changes = m.set({ Link, row, setOn }, 1.0);
            QVERIFY(byPath(changes)
                    == (Changes{ { prefix + "3/link", 1.0 },
                                 { prefix + "4/link", 1.0 },
                                 { prefix + "4/send/1/level", 0.5 },
                                 { prefix + "4/send/2/level", 0.0 },
                                 { prefix + "4/send/13/level", 0.25 } }));
            QCOMPARE(changes.size(), size_t(5));
            QVERIFY(changesMatchModel(m, changes));
            QCOMPARE(value(m, { Link, row, 2 }), 1.0);
            QCOMPARE(value(m, { Link, row, 3 }), 1.0);
            QCOMPARE(value(m, { Link, row, 1 }), 0.0);
            QCOMPARE(value(m, { Link, row, 4 }), 0.0);
            QVERIFY(m.set({ Link, row, 2 }, 1.0).empty());
            QVERIFY(m.set({ Link, row, 3 }, 1.0).empty());

            // Off again: nothing but the link changes, and strips part.
            QVERIFY(byPath(m.set({ Link, row, setOn }, 0.0))
                    == (Changes{ { prefix + "3/link", 0.0 }, { prefix + "4/link", 0.0 } }));
            QCOMPARE(m.set({ SendLevel, row, 2, 0 }, 0.75).size(), size_t(1));
            QCOMPARE(value(m, { SendLevel, row, 3, 0 }), 0.5);
        }
    }

    void linkedStripsFollow()
    {
        for (int ch : { 2, 3 }) {
            const std::string own = "/input/" + std::to_string(ch + 1);
            const std::string other = "/input/" + std::to_string((ch ^ 1) + 1);
            Mixer m = mixer();
            m.set({ Link, Input, 2 }, 1.0);
            QVERIFY(byPath(m.set({ SendLevel, Input, ch, 4 }, 0.5))
                    == (Changes{ { own + "/send/5/level", 0.5 }, { other + "/send/5/level", 0.5 } }));
            QVERIFY(byPath(m.set({ SendPan, Input, ch, 4 }, 0.25))
                    == (Changes{ { own + "/send/5/pan", 0.25 }, { other + "/send/5/pan", 0.75 } }));
            QVERIFY(byPath(m.set({ Mute, Input, ch }, 1.0))
                    == (Changes{ { own + "/mute", 1.0 }, { other + "/mute", 1.0 } }));
            QVERIFY(byPath(m.set({ Solo, Input, ch }, 1.0))
                    == (Changes{ { own + "/solo", 1.0 }, { other + "/solo", 1.0 } }));
            // The same strips on the other row are not part of the pair.
            QCOMPARE(value(m, { Mute, Playback, 2 }), 0.0);
        }
    }

    // Turning link on copies levels only; the rest joins at the next edit, even
    // one that leaves the edited strip itself as it was.
    void linkedStripsThatDiffered()
    {
        Mixer m = mixer();
        m.set({ Mute, Input, 2 }, 1.0);
        m.set({ SendPan, Input, 2, 0 }, 0.5);
        QCOMPARE(m.set({ Link, Input, 2 }, 1.0).size(), size_t(2));
        QCOMPARE(value(m, { Mute, Input, 3 }), 0.0);
        QCOMPARE(value(m, { SendPan, Input, 3, 0 }), 1.0);
        QVERIFY(byPath(m.set({ Mute, Input, 2 }, 1.0)) == (Changes{ { "/input/4/mute", 1.0 } }));
        QVERIFY(byPath(m.set({ SendPan, Input, 2, 0 }, 0.5))
                == (Changes{ { "/input/4/send/1/pan", 0.5 } }));
    }

    // 1 - (1 - pan) is not always pan; that must not look like a change.
    void linkedPanIsStable()
    {
        Mixer m = mixer();
        m.set({ Link, Input, 0 }, 1.0);
        for (int i = 0; i <= 1000; ++i) {
            m.set({ SendPan, Input, 0, 0 }, i / 1000.0);
            QCOMPARE(value(m, { SendPan, Input, 0, 0 }), i / 1000.0);
            QVERIFY(m.set({ SendPan, Input, 1, 0 }, value(m, { SendPan, Input, 1, 0 })).empty());
        }
    }

    void linkedOutputs()
    {
        Mixer m = mixer();
        m.set({ OutputLevel, Output, 4 }, 0.5);
        QVERIFY(byPath(m.set({ Link, Output, 5 }, 1.0))
                == (Changes{ { "/output/5/link", 1.0 },
                             { "/output/6/link", 1.0 },
                             { "/output/6/level", 0.5 } }));
        QVERIFY(byPath(m.set({ OutputLevel, Output, 5 }, 0.25))
                == (Changes{ { "/output/5/level", 0.25 }, { "/output/6/level", 0.25 } }));
    }

    void storeMovesNothingElse()
    {
        Mixer m = mixer();
        m.set({ SendLevel, Input, 0 }, 0.5);
        m.set({ Link, Input, 0 }, 1);
        QVERIFY(m.store({ SendLevel, Input, 1 }, 0.25));
        QVERIFY(!m.store({ SendLevel, Input, 1 }, 0.25));
        QCOMPARE(value(m, { SendLevel, Input, 0 }), 0.5);
        QCOMPARE(value(m, { SendLevel, Input, 1 }), 0.25);
        QVERIFY(m.store({ Link, Input, 1 }, 0));
        QVERIFY(m.store({ Link, Input, 0 }, 1));
        QCOMPARE(value(m, { SendLevel, Input, 1 }), 0.25);
        QVERIFY(m.store({ SendLevel, Input, 0 }, 9)); // clamped like any other
        QCOMPARE(value(m, { SendLevel, Input, 0 }), 2.0);
        QVERIFY(!m.store({ SendLevel, Input, 0 }, kNan));
        QVERIFY(!m.store({ SendLevel, Input, 99 }, 1));
    }

    void stripWithoutPartner()
    {
        Mixer m = mixer(CardType::Rpm);
        QCOMPARE(m.layout().inputs.size(), size_t(5));
        QVERIFY(m.set({ Link, Input, 4 }, 1.0).empty());
        QCOMPARE(m.set({ SendLevel, Input, 4, 0 }, 1.0).size(), size_t(1));
        QCOMPARE(m.set({ Link, Input, 3 }, 1.0).size(), size_t(2));
        QCOMPARE(m.set({ Link, Playback, 4 }, 1.0).size(), size_t(2));
        for (const Change &c : m.all())
            QVERIFY2(m.get(c.id) == c.value, toPath(c.id).c_str());
    }

    void setCell()
    {
        Mixer m = mixer();
        QVERIFY(byPath(m.setCell(Playback, 0, 0, 1.0))
                == (Changes{ { "/playback/1/send/1/level", 1.0 } }));
        QVERIFY(byPath(m.setCell(Playback, 0, 1, 1.0))
                == (Changes{ { "/playback/1/send/1/level", 2.0 },
                             { "/playback/1/send/1/pan", 0.5 } }));
        QCOMPARE(gain(m, 26, 0), 32768);
        QCOMPARE(gain(m, 26, 1), 32768);

        // Limited by what the other side leaves.
        QVERIFY(m.setCell(Playback, 0, 1, 1.5).empty());
        QCOMPARE(m.cell(Playback, 0, 1), 1.0);

        m.setCell(Playback, 0, 0, 0.0);
        QCOMPARE(m.cell(Playback, 0, 0), 0.0);
        QCOMPARE(m.cell(Playback, 0, 1), 1.0);
        m.setCell(Playback, 0, 1, 5.0);
        QCOMPARE(m.cell(Playback, 0, 1), 2.0);
        m.setCell(Playback, 0, 1, -1.0);
        QCOMPARE(m.cell(Playback, 0, 1), 0.0);
    }

    void setCellZeroKeepsPan()
    {
        Mixer m = mixer();
        m.setCell(Input, 0, 3, 0.5); // the right side, away from the default pan
        QCOMPARE(value(m, { SendPan, Input, 0, 1 }), 1.0);
        QVERIFY(byPath(m.setCell(Input, 0, 3, 0.0))
                == (Changes{ { "/input/1/send/2/level", 0.0 } }));
        QCOMPARE(value(m, { SendPan, Input, 0, 1 }), 1.0);
        QVERIFY(m.setCell(Input, 0, 2, 0.0).empty());
        QCOMPARE(value(m, { SendPan, Input, 0, 1 }), 1.0);
    }

    // Rounding must neither report changes nor move the other side.
    void setCellIsStable()
    {
        Mixer m = mixer();
        for (int i = 1; i < 100; ++i) {
            const double left = i / 70.0, right = (100 - i) / 170.0;
            m.setCell(Input, 0, 0, 0.0);
            m.setCell(Input, 0, 1, right);
            m.setCell(Input, 0, 0, left);
            QVERIFY(std::abs(m.cell(Input, 0, 0) - left) < 1e-12);
            QVERIFY(std::abs(m.cell(Input, 0, 1) - right) < 1e-12);
            QVERIFY(m.setCell(Input, 0, 0, left).empty());
            QVERIFY(m.setCell(Input, 0, 1, right).empty());
        }
    }

    void setCellOnLinkedStrip()
    {
        Mixer m = mixer();
        m.set({ Link, Input, 0 }, 1.0);
        m.setCell(Input, 0, 0, 0.75);
        const auto changes = m.setCell(Input, 0, 1, 0.25);
        QVERIFY(byPath(changes)
                == (Changes{ { "/input/1/send/1/level", 1.0 },
                             { "/input/2/send/1/level", 1.0 },
                             { "/input/1/send/1/pan", 0.25 },
                             { "/input/2/send/1/pan", 0.75 } }));
        QCOMPARE(m.cell(Input, 1, 0), 0.25);
        QCOMPARE(m.cell(Input, 1, 1), 0.75);
    }

    // Moving a send's level alone leaves the partner's pan as it is.
    void setCellKeepsThePartnersPan()
    {
        Mixer m = mixer();
        for (int ch : { 0, 1 }) {
            m.set({ SendLevel, Input, ch, 0 }, 0.5);
            m.set({ SendPan, Input, ch, 0 }, 1.0);
        }
        m.set({ Link, Input, 0 }, 1.0);
        QVERIFY(byPath(m.setCell(Input, 0, 1, 0.75))
                == (Changes{ { "/input/1/send/1/level", 0.75 }, { "/input/2/send/1/level", 0.75 } }));
        m.setCell(Input, 0, 1, 0.0);
        QCOMPARE(value(m, { SendPan, Input, 1, 0 }), 1.0);
        // Asked for what is there already
        QVERIFY(m.setCell(Input, 0, 1, 0.0).empty());
        QCOMPARE(value(m, { SendPan, Input, 1, 0 }), 1.0);
        // A pan that does change is still mirrored.
        m.setCell(Input, 0, 0, 0.5);
        QCOMPARE(value(m, { SendPan, Input, 0, 0 }), 0.0);
        QCOMPARE(value(m, { SendPan, Input, 1, 0 }), 1.0);
    }

    void send()
    {
        Mixer m = mixer();
        m.set({ SendLevel, Playback, 3, 2 }, 0.4);
        m.set({ SendPan, Playback, 3, 2 }, 0.2);
        m.set({ SendPan, Playback, 2, 2 }, 0.3);
        QVERIFY(m.send(Playback, 3, 2) == (SendState{ 0.4, 0.2, std::nullopt }));
        m.set({ Link, Playback, 2 }, 1.0);
        m.set({ SendLevel, Playback, 2, 2 }, 0.6);
        QVERIFY(m.send(Playback, 3, 2) == (SendState{ 0.6, 0.2, 0.3 }));
        QVERIFY(m.send(Playback, 2, 2) == (SendState{ 0.6, 0.3, 0.2 }));
        for (const auto &[row, ch, pair] : { std::tuple(Output, 0, 0), std::tuple(Input, 26, 0),
                                             std::tuple(Input, -1, 0), std::tuple(Input, 0, 13),
                                             std::tuple(Input, 0, -1) }) {
            QVERIFY(!m.send(row, ch, pair));
            QVERIFY(!m.restore(row, ch, pair, { 1.0, 0.5, {} }));
        }
    }

    void restore_data()
    {
        QTest::addColumn<bool>("link");
        QTest::addColumn<double>("level");
        QTest::addColumn<double>("pan");
        QTest::addColumn<double>("partnerPan");
        QTest::newRow("not linked") << false << 0.7 << 0.2 << 0.2;
        QTest::newRow("off") << false << 0.0 << 0.5 << 0.5;
        QTest::newRow("linked, both to the left") << true << 1.0 << 0.2 << 0.2;
        QTest::newRow("linked, mirrored") << true << 1.0 << 0.2 << 0.8;
        QTest::newRow("linked, off") << true << 0.0 << 0.1 << 0.4;
    }
    void restore()
    {
        QFETCH(bool, link);
        QFETCH(double, level);
        QFETCH(double, pan);
        QFETCH(double, partnerPan);
        Mixer m = mixer();
        m.set({ SendLevel, Input, 4, 0 }, level);
        m.set({ SendPan, Input, 4, 0 }, pan);
        m.set({ SendPan, Input, 5, 0 }, partnerPan);
        m.set({ Link, Input, 4 }, link);
        const Changes before = byPath(m.all());
        for (int ch : { 4, 5 }) { // either strip
            const std::optional<SendState> saved = m.send(Input, ch, 0);
            QVERIFY(saved);
            m.setCell(Input, ch, 0, 0.3);
            m.setCell(Input, ch, 1, 1.1);
            const auto changes = m.restore(Input, ch, 0, *saved);
            QVERIFY(changes && !changes->empty());
            QVERIFY(changesMatchModel(m, *changes));
            QVERIFY(byPath(m.all()) == before);
            const auto again = m.restore(Input, ch, 0, *saved);
            QVERIFY(again && again->empty());
        }
    }

    void restoreIsRefusedAfterALinkChange()
    {
        Mixer m = mixer();
        m.set({ SendLevel, Input, 0, 0 }, 0.5);
        const SendState single = m.send(Input, 0, 0).value();
        m.set({ Link, Input, 1 }, 1.0);
        const SendState both = m.send(Input, 0, 0).value();
        m.set({ SendLevel, Input, 0, 0 }, 1.0);
        Changes before = byPath(m.all());
        QVERIFY(!m.restore(Input, 0, 0, single));
        QVERIFY(byPath(m.all()) == before);
        m.set({ Link, Input, 1 }, 0.0);
        before = byPath(m.all());
        QVERIFY(!m.restore(Input, 0, 0, both));
        QVERIFY(byPath(m.all()) == before);
    }

    void restoreTakesOnlyWhatIsPossible()
    {
        Mixer m = mixer();
        m.set({ Link, Input, 0 }, 1.0);
        const Changes before = byPath(m.all());
        for (double bad : { kNan, kInf, -kInf }) {
            QVERIFY(!m.restore(Input, 0, 0, { bad, 0.5, 0.5 }));
            QVERIFY(!m.restore(Input, 0, 0, { 1.0, bad, 0.5 }));
            QVERIFY(!m.restore(Input, 0, 0, { 1.0, 0.5, bad }));
        }
        QVERIFY(byPath(m.all()) == before);
        QVERIFY(m.restore(Input, 0, 0, { 99.0, -1.0, 2.0 }));
        QVERIFY(m.send(Input, 0, 0) == (SendState{ 2.0, 0.0, 1.0 }));
        QCOMPARE(value(m, { SendLevel, Input, 1, 0 }), 2.0);
    }

    void noSuchCell()
    {
        Mixer m = mixer();
        m.setCell(Input, 0, 0, 0.5);
        const Changes before = byPath(m.all());
        for (double bad : { kNan, kInf, -kInf })
            QVERIFY(m.setCell(Input, 0, 0, bad).empty());
        struct { Row row; int ch, outCh; } cells[] = {
            { Output, 0, 0 },  { Input, 26, 0 }, { Input, -1, 0 },
            { Input, 0, 26 },  { Input, 0, -1 }, { Playback, 26, 0 },
        };
        for (const auto &c : cells) {
            QVERIFY(m.setCell(c.row, c.ch, c.outCh, 1.0).empty());
            QCOMPARE(m.cell(c.row, c.ch, c.outCh), 0.0);
        }
        QVERIFY(byPath(m.all()) == before);
    }

    void adoptReproducesGains()
    {
        const Matrix card = { { { 7, 0 }, 326 },    { { 7, 1 }, 326 },
                              { { 26, 0 }, 352 },   { { 26, 6 }, 29323 },
                              { { 26, 24 }, 32768 }, { { 27, 1 }, 352 },
                              { { 27, 7 }, 29323 }, { { 27, 25 }, 32768 } };
        Mixer m = mixer();
        m.adopt([&](int src, int dst) {
            const auto it = card.find({ src, dst });
            return it == card.end() ? 0 : it->second;
        });
        for (const GainWrite &g : m.gains()) {
            const auto it = card.find({ g.src, g.dst });
            const int expected = it == card.end() ? 0 : it->second;
            QVERIFY2(std::abs(g.value - expected) <= 1, qPrintable(QString("%1 to %2: %3")
                         .arg(g.src).arg(g.dst).arg(g.value)));
        }
        QCOMPARE(value(m, { SendPan, Input, 7, 0 }), 0.5);
        QCOMPARE(value(m, { SendPan, Input, 7, 1 }), 1.0); // silent: the default
    }

    void adoptReplacesEverything()
    {
        Mixer m = mixer();
        m.set({ Link, Input, 0 }, 1.0);
        m.set({ Link, Output, 0 }, 1.0);
        m.set({ SendLevel, Input, 0, 0 }, 1.0);
        m.set({ SendPan, Input, 0, 0 }, 0.3);
        m.set({ Mute, Input, 0 }, 1.0);
        m.set({ Solo, Playback, 0 }, 1.0);
        m.set({ OutputLevel, Output, 0 }, 0.3);
        m.set({ MuteMaster }, 0.0);
        m.set({ SoloMaster }, 0.0);
        m.adopt([](int, int) { return 0; });
        QVERIFY(byPath(m.all()) == byPath(mixer().all()));
    }

    void adoptLimitsLevel()
    {
        Mixer m = mixer();
        m.adopt([](int src, int dst) {
            if (src != 0)
                return 0;
            return dst == 0 ? 65535 : dst == 1 ? 21845 : dst == 2 ? 65535 : 0;
        });
        QCOMPARE(value(m, { SendLevel, Input, 0, 0 }), 2.0);
        QCOMPARE(value(m, { SendPan, Input, 0, 0 }), 0.25);
        // One side at the hardware maximum fits and comes back unchanged.
        QCOMPARE(gain(m, 0, 2), 65535);
    }

    void adoptUsesHardwareNumbering()
    {
        Mixer m = mixer(CardType::H9652, Speed::Double);
        m.adopt([](int src, int dst) { return src == 26 + 3 && dst == 9 ? 16384 : 0; });
        QCOMPARE(value(m, { SendLevel, Playback, 1, 2 }), 0.5);
        QCOMPARE(gain(m, 26 + 3, 9), 16384);
    }

    // --- Old values

    void changesHoldTheValueBefore()
    {
        Mixer m = mixer();
        std::map<std::string, double> model = byPath(m.all());
        // Follows the changes: each must start from the value we know.
        const auto follow = [&](const std::vector<Change> &changes, size_t count) {
            if (changes.size() != count)
                return false;
            for (const Change &c : changes) {
                if (model.at(toPath(c.id)) != c.before || c.before == c.value)
                    return false;
                model[toPath(c.id)] = c.value;
            }
            return model == byPath(m.all());
        };
        QVERIFY(follow(m.set({ SendLevel, Input, 2, 0 }, 0.5), 1));
        QVERIFY(follow(m.set({ SendLevel, Input, 2, 0 }, 0.75), 1));
        QVERIFY(follow(m.set({ SendLevel, Input, 3, 0 }, 0.25), 1));
        QVERIFY(follow(m.set({ OutputLevel, Output, 2 }, 0.5), 1));
        QVERIFY(follow(m.set({ Dim }, 1.0), 1));
        QVERIFY(follow(m.set({ DimLevel }, 0.3), 1));
        QVERIFY(follow(m.set({ FaderGroup, Input, 1 }, 0.0), 1));
        QVERIFY(follow(m.set({ Link, Input, 3 }, 1.0), 3));
        QVERIFY(follow(m.set({ Link, Output, 3 }, 1.0), 3));
        QVERIFY(follow(m.set({ SendLevel, Input, 3, 0 }, 1.0), 2));
        QVERIFY(follow(m.set({ SendPan, Input, 2, 0 }, 0.25), 2));
        QVERIFY(follow(m.set({ Mute, Input, 2 }, 1.0), 2));
        const SendState saved = m.send(Input, 2, 0).value();
        QVERIFY(follow(m.setCell(Input, 2, 0, 0.1), 4));
        QVERIFY(follow(m.restore(Input, 2, 0, saved).value(), 4));
        QVERIFY(follow(m.set({ Link, Input, 2 }, 0.0), 2));
    }

    // --- Roles and monitor switches

    void monitorControls()
    {
        for (const Layout &layout : { *layoutFor(CardType::H9652, Speed::Single), Layout{} }) {
            Mixer m(layout);
            // Not mistaken for a control of the first strips.
            m.set({ Link, Input, 0 }, 1.0);
            for (Kind kind : { Dim, Mono, SpeakerB, Talkback }) {
                QCOMPARE(m.set({ kind }, 0.7).size(), size_t(1));
                QCOMPARE(value(m, { kind }), 1.0);
            }
            for (Kind kind : { DimLevel, TalkbackLevel }) {
                QCOMPARE(m.set({ kind }, 0.25).size(), size_t(1));
                QCOMPARE(value(m, { kind }), 0.25);
                m.set({ kind }, 5.0);
                QCOMPARE(value(m, { kind }), 1.0);
                m.set({ kind }, -5.0);
                QCOMPARE(value(m, { kind }), 0.0);
                QVERIFY(m.set({ kind }, kNan).empty());
            }
            for (Kind kind : { FaderGroup, MuteGroup, SoloGroup }) {
                const double before = kind == MuteGroup ? 0.0 : 1.0;
                for (int group = 0; group < 4; ++group) {
                    QCOMPARE(m.set({ kind, Input, group }, 1.0 - before).size(), size_t(1));
                    for (int other = 0; other < 4; ++other)
                        QCOMPARE(value(m, { kind, Input, other }), other > group ? before : 1.0 - before);
                }
            }
            QVERIFY(m.store({ Dim }, 0.0));
            QCOMPARE(value(m, { Dim }), 0.0);
        }
        QCOMPARE(Mixer(Layout{}).all().size(), size_t(2 + 6 + 12));
    }

    void rolesAreChecked()
    {
        Mixer m = mixer();
        QVERIFY(m.roles() == Roles{});
        QVERIFY(!m.setRoles({}));
        QVERIFY(m.setRoles({ 0, 12, { 1, 2, 3, 4 }, 25 }));
        QVERIFY(m.roles() == (Roles{ 0, 12, { 1, 2, 3, 4 }, 25 }));
        QVERIFY(!m.setRoles({ 0, 12, { 1, 2, 3, 4 }, 25 }));
        QVERIFY(m.setRoles({ 13, -2, { 13, 99, 5, -7 }, 26 }));
        QVERIFY(m.roles() == (Roles{ -1, -1, { -1, -1, 5, -1 }, -1 }));
        // The first one wins. An input may have the number of a pair.
        QVERIFY(m.setRoles({ 3, 3, { 3, 5, 5, 6 }, 3 }));
        QVERIFY(m.roles() == (Roles{ 3, -1, { -1, 5, -1, 6 }, 3 }));
        QVERIFY(!m.setRoles({ 3, 3, { 3, 5, 5, 6 }, 3 }));
        Mixer none{ Layout{} };
        QVERIFY(!none.setRoles({ 0, 1, { 2, 3, 4, 5 }, 0 }));
        QVERIFY(none.roles() == Roles{});
    }

    void mono()
    {
        Mixer m = monitorMixer();
        m.set({ SendLevel, Input, 2, 0 }, 0.8);
        m.set({ SendPan, Input, 2, 0 }, 0.5);
        m.set({ SendLevel, Input, 2, 5 }, 1.0);
        const Matrix before = matrix(m);
        QCOMPARE(gain(m, 0, 0), 32768);
        QCOMPARE(gain(m, 0, 1), 0);
        QCOMPARE(gain(m, 1, 0), 0);
        QCOMPARE(gain(m, 1, 1), 32768);
        m.set({ Mono }, 1.0);
        for (int src : { 0, 1 })
            for (int dst : { 0, 1 })
                QCOMPARE(gain(m, src, dst), 16384);
        QCOMPARE(gain(m, 2, 0), before.at({ 2, 0 })); // centred: as it was
        QCOMPARE(gain(m, 2, 1), before.at({ 2, 1 }));
        QVERIFY(onlyPairsDiffer(before, matrix(m), { 0 }));
        // Each side keeps its own output level.
        m.set({ OutputLevel, Output, 1 }, 0.5);
        QCOMPARE(gain(m, 0, 0), 16384);
        QCOMPARE(gain(m, 0, 1), 8192);
        m.set({ Mute, Input, 0 }, 1.0);
        QCOMPARE(gain(m, 0, 0), 0);
    }

    void dim()
    {
        Mixer m = monitorMixer();
        m.set({ SendLevel, Input, 0, 5 }, 1.0);
        const Matrix before = matrix(m);
        m.set({ Dim }, 1.0);
        QCOMPARE(gain(m, 0, 0), 3277);
        QCOMPARE(gain(m, 1, 1), 3277);
        QVERIFY(onlyPairsDiffer(before, matrix(m), { 0 }));
        m.set({ Talkback }, 1.0);
        QCOMPARE(gain(m, 0, 0), 3277); // not twice
        m.set({ Dim }, 0.0);
        QCOMPARE(gain(m, 0, 0), 3277);
        m.set({ DimLevel }, 0.5);
        QCOMPARE(gain(m, 0, 0), 16384);
        m.set({ OutputLevel, Output, 0 }, 0.5);
        QCOMPARE(gain(m, 0, 0), 8192);
        m.set({ Mono }, 1.0);
        QCOMPARE(gain(m, 0, 0), 4096);
        m.set({ DimLevel }, 0.0);
        QCOMPARE(gain(m, 0, 0), 0);
        m.set({ Mono }, 0.0);
        m.set({ Talkback }, 0.0);
        QCOMPARE(gain(m, 0, 0), 16384);
    }

    void speakerB()
    {
        Mixer m = monitorMixer();
        m.set({ SendLevel, Input, 0, 1 }, 1.0); // to B itself: never heard
        m.set({ SendLevel, Input, 5, 1 }, 2.0);
        m.set({ SendLevel, Input, 0, 5 }, 1.0);
        for (int src = 0; src < 52; ++src)
            for (int dst : { 2, 3 })
                QCOMPARE(gain(m, src, dst), 0);
        QCOMPARE(gain(m, 0, 0), 32768);
        const Matrix toMain = matrix(m);

        m.set({ SpeakerB }, 1.0);
        for (int src = 0; src < 52; ++src)
            for (int dst : { 0, 1 }) {
                QCOMPARE(gain(m, src, dst), 0);
                QCOMPARE(gain(m, src, 2 + dst), toMain.at({ src, dst }));
            }
        QVERIFY(onlyPairsDiffer(toMain, matrix(m), { 0, 1 }));
        m.set({ OutputLevel, Output, 0 }, 0.25); // Main's own does not count
        m.set({ OutputLevel, Output, 2 }, 0.5);
        QCOMPARE(gain(m, 0, 2), 16384);
        QCOMPARE(gain(m, 1, 3), 32768);
        m.set({ Dim }, 1.0);
        QCOMPARE(gain(m, 0, 2), 1638);
        QCOMPARE(gain(m, 1, 3), 3277);
        m.set({ Dim }, 0.0);
        m.set({ Talkback }, 1.0); // dims it, too
        QCOMPARE(gain(m, 0, 2), 1638);
        QCOMPARE(gain(m, 1, 3), 3277);
        m.set({ Talkback }, 0.0);
        m.set({ Dim }, 1.0);
        m.set({ Mono }, 1.0);
        QCOMPARE(gain(m, 0, 2), 819);
        QCOMPARE(gain(m, 0, 3), 1638);
        QCOMPARE(gain(m, 0, 0), 0);
        m.set({ Mute, Input, 0 }, 1.0);
        QCOMPARE(gain(m, 0, 2), 0);
    }

    void speakerBNeedsBothPairs()
    {
        Mixer m = monitorMixer();
        m.set({ SendLevel, Input, 0, 1 }, 1.0);
        m.setRoles({ .main = 0 });
        const Matrix plain = matrix(m);
        QCOMPARE(gain(m, 0, 2), 32768);
        m.set({ SpeakerB }, 1.0);
        QVERIFY(matrix(m) == plain); // Main plays on
        m.setRoles({ .speakerB = 1 });
        m.set({ Dim }, 1.0);
        m.set({ Mono }, 1.0);
        QVERIFY(matrix(m) == plain);
        m.set({ SpeakerB }, 0.0);
        QVERIFY(matrix(m) == plain);
    }

    void talkback()
    {
        Mixer m = monitorMixer();
        m.setRoles({ 0, 1, { 12, 7, -1, -1 }, 25 });
        m.set({ SendLevel, Input, 25, 0 }, 1.0);
        m.set({ SendLevel, Input, 24, 12 }, 1.0);
        m.set({ SendLevel, Input, 25, 5 }, 1.0);
        const Matrix off = matrix(m);
        QCOMPARE(gain(m, 25, 24), 0);
        m.set({ Talkback }, 1.0);
        for (int dst : { 24, 25, 14, 15 })
            QCOMPARE(gain(m, 25, dst), 32768);
        QCOMPARE(gain(m, 25, 1), 3277); // as any other source to Main
        QCOMPARE(gain(m, 25, 11), 32768);
        QCOMPARE(gain(m, 24, 24), 32768); // the phones' own mix goes on
        QVERIFY(onlyPairsDiffer(off, matrix(m), { 0, 7, 12 }));

        m.set({ OutputLevel, Output, 24 }, 0.5);
        m.set({ TalkbackLevel }, 0.5);
        QCOMPARE(gain(m, 25, 24), 8192);
        QCOMPARE(gain(m, 25, 25), 16384);
        // Its own gain counts where it is larger, on each side.
        m.set({ SendLevel, Input, 25, 12 }, 0.75);
        QCOMPARE(gain(m, 25, 24), 8192);
        QCOMPARE(gain(m, 25, 25), 24576);

        // Mute and solo silence its own gains, not the talkback.
        m.set({ Mute, Input, 25 }, 1.0);
        QCOMPARE(gain(m, 25, 24), 8192);
        QCOMPARE(gain(m, 25, 25), 16384);
        QCOMPARE(gain(m, 25, 1), 0);
        QCOMPARE(gain(m, 25, 11), 0);
        m.set({ Mute, Input, 25 }, 0.0);
        m.set({ Solo, Playback, 0 }, 1.0);
        QCOMPARE(gain(m, 25, 25), 16384);
        QCOMPARE(gain(m, 24, 24), 0);
        QCOMPARE(gain(m, 25, 1), 0);

        // Without Main there is no dim, without an input nobody talks.
        m.set({ Solo, Playback, 0 }, 0.0);
        m.setRoles({ .phones = { 12, -1, -1, -1 }, .talkInput = 25 });
        QCOMPARE(gain(m, 25, 24), 8192);
        QCOMPARE(gain(m, 0, 0), 32768);
        m.setRoles({ .main = 0, .phones = { 12, -1, -1, -1 } });
        QCOMPARE(gain(m, 25, 24), 0);
        QCOMPARE(gain(m, 0, 0), 3277);
    }

    // Strip and pair numbers are not the card's.
    void talkbackUsesHardwareNumbering()
    {
        Mixer m = mixer(CardType::Aio);
        m.setRoles({ .phones = { 7, -1, -1, -1 }, .talkInput = 2 });
        m.set({ Talkback }, 1.0);
        const int src = m.layout().inputs[2].hw;
        const OutputPair phones = m.layout().pairs[7];
        for (const GainWrite &g : m.gains())
            QCOMPARE(g.value, g.src == src && (g.dst == phones.hwLeft || g.dst == phones.hwRight) ? 32768 : 0);
    }

    // The rules of gains() without roles, written out once more.
    void switchesDoNothingWithoutRoles()
    {
        Mixer m = randomMixer(1);
        for (Kind kind : { Dim, Mono, SpeakerB, Talkback })
            m.set({ kind }, 1.0);
        const Matrix gains = matrix(m);
        for (Row row : { Input, Playback })
            for (int ch = 0; ch < 26; ++ch)
                for (int out = 0; out < 26; ++out) {
                    const double level = m.audible(row, ch)
                        ? m.cell(row, ch, out) * value(m, { OutputLevel, Output, out }) : 0.0;
                    const int src = (row == Playback ? 26 : 0) + ch;
                    QVERIFY(std::abs(gains.at({ src, out }) - std::min(level * 32768, 65535.0)) <= 0.5001);
                }
    }

    void adoptWithRoles_data()
    {
        QTest::addColumn<bool>("playingB");
        QTest::newRow("B plays") << true;
        QTest::newRow("B is silent") << false;
    }
    void adoptWithRoles()
    {
        QFETCH(bool, playingB);
        Mixer m = randomMixer(2);
        const Roles roles{ 0, 1, { 12, -1, -1, -1 }, 25 };
        m.setRoles(roles);
        for (Kind kind : { Dim, Mono, Talkback })
            m.set({ kind }, 1.0);
        m.set({ SpeakerB }, playingB);
        m.set({ DimLevel }, 0.3);
        m.set({ TalkbackLevel }, 0.6);
        m.set({ MuteGroup, Input, 2 }, 1.0);
        m.set({ SoloGroup, Input, 2 }, 0.0);
        const Matrix card = matrix(m);

        m.set({ SpeakerB }, 1.0); // whatever it says itself
        m.adopt([&](int src, int dst) { return card.at({ src, dst }); });
        const Matrix now = matrix(m);
        for (const auto &[cell, gain] : card)
            QVERIFY2(std::abs(now.at(cell) - gain) <= 1,
                     qPrintable(QString("%1 to %2").arg(cell.first).arg(cell.second)));
        for (Kind kind : { Dim, Mono, SpeakerB, Talkback })
            QCOMPARE(value(m, { kind }), 0.0);
        QCOMPARE(value(m, { DimLevel }), 0.3);
        QCOMPARE(value(m, { TalkbackLevel }), 0.6);
        QCOMPARE(value(m, { MuteGroup, Input, 2 }), 0.0);
        QCOMPARE(value(m, { SoloGroup, Input, 2 }), 0.0);
        QCOMPARE(value(m, { SoloGroup, Input, 1 }), 1.0);
        Roles expected = roles;
        if (playingB)
            expected.speakerB = -1;
        QVERIFY(m.roles() == expected);
    }

    void adoptKeepingSwitches_data()
    {
        QTest::addColumn<bool>("dim");
        QTest::addColumn<bool>("mono");
        QTest::addColumn<bool>("speakerB");
        QTest::addColumn<bool>("faders"); // the outputs are not at 1
        for (int i = 0; i < 16; ++i)
            QTest::addRow("%s%s%s%s", i & 1 ? "dim " : "", i & 2 ? "mono " : "", i & 4 ? "B " : "",
                          i & 8 ? "faders" : "")
                << bool(i & 1) << bool(i & 2) << bool(i & 4) << bool(i & 8);
    }
    void adoptKeepingSwitches()
    {
        QFETCH(bool, dim);
        QFETCH(bool, mono);
        QFETCH(bool, speakerB);
        QFETCH(bool, faders);
        const Roles roles{ 3, 1, { 12, -1, -1, -1 }, 25 };
        const std::map<int, double> outputs{ { 2, faders ? 0.5 : 1.0 }, { 3, faders ? 0.25 : 1.0 },
                                             { 6, faders ? 0.1 : 1.0 }, { 7, faders ? 0.8 : 1.0 } };
        Mixer before = randomMixer(3);
        before.setRoles(roles);
        for (const auto &[out, level] : outputs)
            before.set({ OutputLevel, Output, out }, level);
        const Matrix plain = matrix(before);
        before.set({ DimLevel }, 0.05);
        before.set({ Dim }, dim);
        before.set({ Mono }, mono);
        before.set({ SpeakerB }, speakerB);
        const Matrix card = matrix(before);

        // Nothing else that it held before matters.
        Mixer m = randomMixer(4);
        m.setRoles(roles);
        for (int out = 0; out < 26; ++out)
            m.set({ OutputLevel, Output, out }, value(before, { OutputLevel, Output, out }));
        for (Kind kind : { Dim, DimLevel, Mono, SpeakerB })
            m.set({ kind }, value(before, { kind }));
        m.set({ Talkback }, 1.0);
        int reads = 0;
        m.adoptKeepingSwitches([&](int src, int dst) {
            ++reads;
            return card.at({ src, dst });
        });
        QCOMPARE(reads, 52 * 26);
        for (const auto &[cell, gain] : matrix(m))
            QVERIFY(std::abs(card.at(cell) - gain) <= 1);
        QVERIFY(m.roles() == roles);
        for (Kind kind : { Dim, DimLevel, Mono, SpeakerB })
            QCOMPARE(value(m, { kind }), value(before, { kind }));
        QCOMPARE(value(m, { Talkback }), 0.0);
        for (int out = 0; out < 26; ++out)
            QCOMPARE(value(m, { OutputLevel, Output, out }), value(before, { OutputLevel, Output, out }));

        // Without them Main plays what it did, but for the pan that mono takes.
        for (Kind kind : { Dim, Mono, SpeakerB })
            m.set({ kind }, 0.0);
        const Matrix now = matrix(m);
        for (int src = 0; src < 52; ++src) {
            double left = plain.at({ src, 6 }) / outputs.at(6), right = plain.at({ src, 7 }) / outputs.at(7);
            if (mono)
                left = right = (left + right) / 2;
            // Rounding at the card, made larger by dim and faders
            const double tolerance = (dim ? 21 : 2) * (faders ? 10 : 1);
            QVERIFY(std::abs(now.at({ src, 6 }) - left * outputs.at(6)) <= tolerance);
            QVERIFY(std::abs(now.at({ src, 7 }) - right * outputs.at(7)) <= tolerance);
            QCOMPARE(now.at({ src, 2 }), 0);
            QCOMPARE(now.at({ src, 3 }), 0);
        }
    }

    // Then the output faders go to 1, but the switches stay.
    void adoptCannotKeepOutputLevels_data()
    {
        QTest::addColumn<double>("left");
        QTest::addColumn<double>("right");
        QTest::newRow("level over the limit") << 0.1 << 0.1;
        QTest::newRow("on one side") << 1.0 << 0.1;
        QTest::newRow("off, but the card plays") << 0.0 << 1.0;
        QTest::newRow("nearly off") << 1.0 << 0.0005;
    }
    void adoptCannotKeepOutputLevels()
    {
        QFETCH(double, left);
        QFETCH(double, right);
        Mixer m = mixer();
        m.setRoles({ .main = 0, .speakerB = 1 });
        m.set({ Dim }, 1.0);
        m.set({ SpeakerB }, 1.0);
        m.set({ OutputLevel, Output, 0 }, 0.3);
        m.set({ OutputLevel, Output, 2 }, left);
        m.set({ OutputLevel, Output, 3 }, right);
        Matrix card = matrix(mixer());
        card[{ 5, 2 }] = card[{ 5, 3 }] = 3000;
        m.adoptKeepingSwitches([&](int src, int dst) { return card.at({ src, dst }); });
        QVERIFY(matrix(m) == card);
        QCOMPARE(value(m, { Dim }), 1.0);
        QCOMPARE(value(m, { SpeakerB }), 1.0);
        for (int out : { 0, 2, 3 })
            QCOMPARE(value(m, { OutputLevel, Output, out }), 1.0);
    }

    // Main's level goes into the sends, which Speaker B plays, too. So it has to stay as
    // much below Main as it was, or its switch would be a jump up.
    void adoptKeepsSpeakerBsDistance_data()
    {
        QTest::addColumn<double>("main");
        QTest::addColumn<double>("b");
        QTest::addColumn<double>("expected");
        QTest::newRow("Main at the top") << 1.0 << 0.1 << 0.1;
        QTest::newRow("Main lower") << 0.5 << 0.1 << 0.2;
        QTest::newRow("B above Main") << 0.1 << 0.5 << 1.0;
        QTest::newRow("Main off") << 0.0 << 0.1 << 0.1;
    }
    void adoptKeepsSpeakerBsDistance()
    {
        QFETCH(double, main);
        QFETCH(double, b);
        QFETCH(double, expected);
        Mixer m = mixer();
        m.setRoles({ .main = 0, .speakerB = 1 });
        for (int side : { 0, 1 }) {
            m.set({ OutputLevel, Output, side }, main);
            m.set({ OutputLevel, Output, 2 + side }, b);
        }
        Matrix card = matrix(mixer());
        card[{ 5, 0 }] = card[{ 5, 1 }] = 3000;
        m.adoptKeepingOutputs([&](int src, int dst) { return card.at({ src, dst }); });
        QVERIFY(matrix(m) == card);
        for (int side : { 0, 1 }) {
            QCOMPARE(value(m, { OutputLevel, Output, side }), 1.0);
            QCOMPARE(value(m, { OutputLevel, Output, 2 + side }), expected);
        }
    }

    // What is off stays off, also Main while Speaker B plays.
    void adoptKeepsOutputsThatAreOff()
    {
        for (bool mono : { false, true }) {
            Mixer m = mixer();
            m.setRoles({ .main = 0, .speakerB = 1 });
            m.set({ Mono }, mono);
            m.set({ SpeakerB }, 1.0);
            for (int out : { 0, 1, 2 })
                m.set({ OutputLevel, Output, out }, 0.0);
            Matrix card = matrix(mixer());
            card[{ 5, 3 }] = 3000;
            m.adoptKeepingSwitches([&](int src, int dst) { return card.at({ src, dst }); });
            QVERIFY(matrix(m) == card);
            for (int out : { 0, 1, 2 })
                QCOMPARE(value(m, { OutputLevel, Output, out }), 0.0);
            QCOMPARE(value(m, { SpeakerB }), 1.0);
            m.set({ OutputLevel, Output, 2 }, 1.0);
            QCOMPARE(gain(m, 5, 2), mono ? 3000 : 0);
        }
    }

    // All of it is plain adoption then.
    void adoptCannotKeepSwitches_data()
    {
        QTest::addColumn<QString>("why");
        for (const char *why : { "Main plays beside B", "B plays while off", "mono, but sides differ",
                                 "too loud for dim", "dim level 0", "dim level nearly 0", "no Main" })
            QTest::newRow(why) << QString(why);
    }
    void adoptCannotKeepSwitches()
    {
        QFETCH(QString, why);
        Mixer m = mixer();
        m.setRoles({ why == "no Main" ? -1 : 0, 1, {}, -1 });
        m.set({ Dim }, 1.0);
        m.set({ Mono }, why.startsWith("mono"));
        m.set({ SpeakerB }, why == "Main plays beside B");
        if (why.startsWith("dim level"))
            m.set({ DimLevel }, why == "dim level 0" ? 0.0 : 0.0005);
        Matrix card = matrix(mixer());
        card[{ 3, 9 }] = 5000;
        card[{ 0, 0 }] = why == "too loud for dim" ? 32768 : 10;
        card[{ 0, 1 }] = why.startsWith("mono") ? 20 : 10;
        if (why == "Main plays beside B" || why == "B plays while off")
            card[{ 1, 2 }] = 100;
        const auto read = [&](int src, int dst) { return card.at({ src, dst }); };
        Mixer plain = m;
        plain.adopt(read);
        m.adoptKeepingSwitches(read);
        QVERIFY(m.roles() == plain.roles());
        for (const Change &c : plain.all())
            QCOMPARE(value(m, c.id), c.value);
        QCOMPARE(value(m, { Dim }), 0.0);
        QVERIFY(matrix(m) == card);
    }

    // One send cannot hold what talkback and the strip's own send make together.
    void adoptLimitsTheTalkInput()
    {
        Mixer m = monitorMixer();
        m.set({ SendLevel, Input, 25, 12 }, 2.0);
        m.set({ SendPan, Input, 25, 12 }, 0.0);
        m.set({ Talkback }, 1.0);
        const Matrix card = matrix(m);
        QCOMPARE(gain(m, 25, 24), 65535);
        QCOMPARE(gain(m, 25, 25), 32768);
        m.adopt([&](int src, int dst) { return card.at({ src, dst }); });
        for (const auto &[cell, value] : matrix(m))
            QVERIFY(value <= card.at(cell) + 1);
        QVERIFY(std::abs(gain(m, 25, 24) - 43690) <= 1);
        QVERIFY(std::abs(gain(m, 25, 25) - 21845) <= 1);
    }

    // One side of one source is enough to be heard.
    void adoptLooksAtAllOfSpeakerB()
    {
        for (const auto &[playing, src] : { std::pair(2, 0), std::pair(3, 51) }) {
            Mixer m = monitorMixer();
            m.adopt([&](int s, int dst) { return s == src && dst == playing ? 1 : 0; });
            QCOMPARE(m.roles().speakerB, -1);
            QCOMPARE(gain(m, src, playing), 1);
        }
    }

    // The outputs that are neither Main nor Speaker B, without a Main as well
    void adoptKeepsOtherOutputLevels_data()
    {
        QTest::addColumn<int>("main");
        QTest::addColumn<bool>("phones");
        QTest::addColumn<double>("left");
        QTest::addColumn<double>("right");
        QTest::addColumn<int>("card"); // on both sides
        QTest::addColumn<bool>("keeps");
        for (int main : { -1, 0 }) {
            const char *with = main < 0 ? "no Main" : "Main";
            QTest::addRow("phones, %s", with) << main << true << 0.05 << 0.05 << 1638 << true;
            QTest::addRow("other output, %s", with) << main << false << 0.05 << 0.05 << 1638 << true;
            QTest::addRow("sides differ, %s", with) << main << true << 0.9 << 0.3 << 8000 << true;
            QTest::addRow("phones, too loud, %s", with) << main << true << 0.05 << 0.05 << 32768 << true;
            QTest::addRow("other output, too loud, %s", with) << main << false << 0.05 << 0.05 << 32768 << false;
            QTest::addRow("phones off, but the card plays, %s", with) << main << true << 0.0 << 0.0 << 3000 << true;
            QTest::addRow("phones nearly off, %s", with) << main << true << 0.0001 << 0.0001 << 2 << true;
        }
    }
    void adoptKeepsOtherOutputLevels()
    {
        QFETCH(int, main);
        QFETCH(bool, phones);
        QFETCH(double, left);
        QFETCH(double, right);
        QFETCH(int, card);
        QFETCH(bool, keeps);
        Mixer m = mixer();
        m.setRoles({ main, -1, { phones ? 12 : -1, -1, -1, -1 }, 25 });
        m.set({ OutputLevel, Output, 24 }, left);
        m.set({ OutputLevel, Output, 25 }, right);
        Matrix atCard = matrix(mixer());
        atCard[{ 5, 24 }] = atCard[{ 5, 25 }] = card;
        m.adoptKeepingSwitches([&](int src, int dst) { return atCard.at({ src, dst }); });
        QCOMPARE(value(m, { OutputLevel, Output, 24 }), keeps ? left : 1.0);
        QCOMPARE(value(m, { OutputLevel, Output, 25 }), keeps ? right : 1.0);
        const double level = value(m, { SendLevel, Input, 5, 12 }), side = value(m, { SendPan, Input, 5, 12 });
        QVERIFY(level > 0.0 && level <= kMaxLevel && side >= 0.0 && side <= 1.0);
        // Never louder than the card; the same if a send can make it.
        const bool same = !keeps || (card <= 2 * left * 32768 * 0.5 + 1 && left > 0.0);
        for (const auto &[cell, gain] : matrix(m)) {
            QVERIFY(gain <= atCard.at(cell) + 1);
            QVERIFY(!same || std::abs(gain - atCard.at(cell)) <= 1);
        }
        m.set({ TalkbackLevel }, 1.0);
        m.set({ Talkback }, 1.0);
        if (phones)
            QCOMPARE(gain(m, 25, 24), int(std::lround(left * 32768)));
    }
};

QTEST_GUILESS_MAIN(TestMixer)
#include "tst_mixer.moc"
