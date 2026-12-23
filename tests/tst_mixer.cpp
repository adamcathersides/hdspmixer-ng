// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/mixer.h"

#include <QtTest>

#include <cmath>
#include <limits>
#include <map>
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

} // namespace

class TestMixer : public QObject
{
    Q_OBJECT

private slots:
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
        // with level and link; two masters.
        QCOMPARE(all.size(), size_t(52 * 29 + 26 * 2 + 2));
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
               "/master/1/mute", "/master", "/other/1/mute", "/Input/1/mute", " /input/1/mute" })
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
            else if (c.id.kind == OutputLevel || c.id.kind == MuteMaster || c.id.kind == SoloMaster)
                expected = 1.0;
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
};

QTEST_GUILESS_MAIN(TestMixer)
#include "tst_mixer.moc"
