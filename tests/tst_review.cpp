// SPDX-License-Identifier: GPL-2.0-or-later
#include "card/sim_card.h"
#include "core/control_value.h"
#include "fake_ports.h"
#include "service/control_key.h"
#include "service/midi_control.h"

#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include <cmath>
#include <memory>

using namespace hdsp;

namespace {

const QString kBox = QStringLiteral("Knob box: MIDI 1");
const ParamId kFader{ Kind::SendLevel, Row::Input, 0, 0 };
const ParamId kOther{ Kind::SendLevel, Row::Input, 1, 0 };
const ParamId kTalk{ Kind::Talkback };
const ParamId kMute{ Kind::Mute, Row::Input, 0 };
constexpr double kStep = 1.0 / 127;

MidiMessage cc(int number, int value, int channel = 0)
{
    return { MidiMessage::ControlChange, uint8_t(channel), uint8_t(number), uint16_t(value) };
}
MidiMessage noteOn(int number, int velocity = 100)
{
    return { MidiMessage::NoteOn, 0, uint8_t(number), uint16_t(velocity) };
}
MidiMessage noteOff(int number)
{
    return { MidiMessage::NoteOff, 0, uint8_t(number), 0 };
}

struct Rig {
    QTemporaryDir dir;
    SimCard card;
    Store store{ dir.path() };
    FakePorts ports;
    std::unique_ptr<Engine> engine;
    std::unique_ptr<MidiControl> midi;
    MidiSetup saved;
    bool canSave = true;
    qint64 now = 100'000;
    int box = 0;
    double longest = 0.0; // the most that MIDI has moved a level at once, in travel
    int moves = 0;        // how often it has changed something

    Rig()
    {
        start();
        box = ports.plug(kBox);
        now += 10'000;
    }
    void start()
    {
        midi.reset();
        engine.reset();
        engine = std::make_unique<Engine>(card, store, [] { return false; });
        QObject::connect(engine.get(), &Engine::changed, engine.get(),
                         [this](const std::vector<Change> &changes, int origin) {
                             if (origin != kMidiOrigin)
                                 return;
                             ++moves;
                             for (const Change &c : changes)
                                 longest = std::max(longest, std::abs(positionOf(c.id, c.value)
                                                                      - positionOf(c.id, c.before)));
                         });
        engine->start();
        midi = std::make_unique<MidiControl>(*engine, ports, saved, [this](const MidiSetup &setup) {
            saved = setup;
            return canSave;
        }, [this] { return now; });
        midi->start();
    }
    // The mapping's id
    int map(SourceType type, int number, const Target &target, MappingOptions options = {})
    {
        const int id = int(saved.mappings.size()) + 1;
        saved.mappings.push_back({ id, { kBox, type, 0, number },
                                   controlKey(engine->mixer().layout(), target), options });
        start();
        ports.devicesChanged(ports.devices);
        now += 10'000;
        return id;
    }
    void send(const MidiMessage &message, qint64 afterMs = 20)
    {
        now += afterMs;
        ports.play(box, { message }, now);
    }
    // In steps of a knob, both ends included
    void sweep(int number, int from, int to)
    {
        for (int v = from; v != to; v += from < to ? 1 : -1)
            send(cc(number, v));
        send(cc(number, to));
    }
    double at(const ParamId &id = kFader) { return positionOf(id, *engine->mixer().get(id)); }
    void put(double position, const ParamId &id = kFader)
    {
        engine->set(id, valueAt(id, position), 1);
    }
    bool is(const ParamId &id) { return engine->mixer().get(id) == 1.0; }
    void withTalk()
    {
        engine->setRole(0, Role::Main);
        engine->setRole(2, Role::Phones1);
        engine->setTalkInput(3);
    }
    void settle() { QCoreApplication::processEvents(); }
};

bool near(double a, double b, double by = kStep)
{
    return std::abs(a - b) <= by + 1e-9;
}

} // namespace

#include <random>
class TestReview : public QObject {
    Q_OBJECT
private slots:
    void learned_data()
    {
        QTest::addColumn<QList<int>>("learn"); // number*1000+value
        QTest::addColumn<QList<int>>("then");
        auto row = [](const char *n, QList<int> a, QList<int> b) { QTest::newRow(n) << a << b; };
        QList<int> up, down, dn;
        for (int i = 0; i < 8; ++i) up << 7001;
        for (int i = 0; i < 40; ++i) down << 7065;
        row("mackie, learned clockwise, then turned down", up, down);
        row("mackie, learned clockwise, then turned up", up, QList<int>(40, 7001));
        row("mackie, learned anticlockwise, then turned down", QList<int>(8, 7065), down);
        row("mackie, learned anticlockwise, then turned up", QList<int>(8, 7065), QList<int>(40, 7001));
        QList<int> fall;
        for (int v = 15; v > 0; --v) fall << 7000 + v;
        row("fader thrown 5 to 120, then pulled 15..1", { 7005, 7120 }, fall);
        row("fader thrown 5 to 70, then pulled 15..1", { 7005, 7070 }, fall);
        row("absolute 63 64 64 65, then 79..65 down", { 7063, 7064, 7064, 7065 }, { 7079,7078,7077,7076,7075,7074,7073,7072,7071,7070 });
        // NRPN 1/5, 7-bit data
        QList<int> n, m;
        for (int v = 60; v < 68; ++v) n << 99001 << 98005 << 6000 + v;
        for (int v = 60; v > 30; --v) m << 99001 << 98005 << 6000 + v;
        row("NRPN 1/5 7 bit, then turned down", n, m);
        n.clear(); m.clear();
        for (int v = 60; v < 68; ++v) n << 99000 << 98005 << 6000 + v;
        for (int v = 60; v > 30; --v) m << 99000 << 98005 << 6000 + v;
        row("NRPN 0/5 7 bit, then turned down", n, m);
        n.clear(); m.clear();
        for (int v = 60; v < 68; ++v) n << 99001 << 98005 << 6000 + v << 38000 + (v * 37) % 128;
        for (int v = 60; v > 30; --v) m << 99001 << 98005 << 6000 + v << 38000 + (v * 37) % 128;
        row("NRPN 1/5 14 bit, then turned down", n, m);
        for (int start : { 1, 50, 66, 114 }) {
            n.clear(); m.clear();
            for (int v = start; v < start + 9; ++v) n << 99001 << 98005 << 6000 + v;
            for (int v = 100; v > 60; --v) m << 99001 << 98005 << 6000 + v;
            row(qPrintable(QStringLiteral("NRPN 1/5 from %1, then turned down").arg(start)), n, m);
        }
    }
    void learned()
    {
        QFETCH(QList<int>, learn);
        QFETCH(QList<int>, then);
        Rig rig;
        rig.put(0.4);
        QCOMPARE(rig.midi->learn(kFader, 1), MidiMappings::Learn::Started);
        int used = 0;
        for (int m : learn) {
            if (!rig.saved.mappings.empty()) break;
            rig.send(cc(m / 1000, m % 1000), m / 1000 == 7 || m / 1000 == 99 ? 20 : 0);
            ++used;
        }
        if (rig.saved.mappings.empty()) { qDebug() << "nothing learned"; return; }
        const Mapping &map = rig.saved.mappings[0];
        rig.now += 2000;
        rig.put(0.4);
        double top = 0.4, low = 0.4;
        for (int m : then) { rig.send(cc(m / 1000, m % 1000), m / 1000 == 7 || m / 1000 == 99 ? 20 : 0); top = std::max(top, rig.at()); low = std::min(low, rig.at()); }
        qDebug() << "after" << used << "learned type" << int(map.source.type) << "number" << map.source.number << "encoder" << int(map.options.encoder)
                 << "level 0.4 ->" << rig.at() << "highest" << top << "lowest" << low;
    }
    // Two devices of one name, or two pages, on one CC
    void sameNameTwice()
    {
        Rig rig;
        rig.map(SourceType::Cc, 7, kFader);
        int second = rig.ports.plug(kBox);
        rig.now += 1000;
        rig.put(20.0 / 127);
        for (int v = 15; v < 30; ++v) rig.send(cc(7, v));
        double before = rig.at();
        rig.now += 20;
        rig.ports.play(second, { cc(7, 120) }, rig.now);
        qDebug() << "from" << before << "to" << rig.at();
    }
    void lateDump()
    {
        for (int late : { 100, 600, 2000 }) {
            Rig rig;
            rig.withTalk();
            rig.map(SourceType::Cc, 20, kTalk);
            rig.map(SourceType::Cc, 21, ParamId{ Kind::Dim });
            rig.map(SourceType::Cc, 7, kFader);
            rig.put(0.3);
            rig.engine->set({ Kind::Dim }, 1.0, 1);
            rig.ports.unplug(rig.box);
            rig.now += 1000;
            rig.box = rig.ports.plug(kBox);
            rig.now = std::max<qint64>(rig.now, rig.now) + late;
            rig.ports.play(rig.box, { cc(20, 127), cc(21, 127), cc(7, 120) }, rig.now);
            qDebug() << late << "ms: talk" << rig.is(kTalk) << "dim" << rig.is({ Kind::Dim }) << "fader" << rig.at();
        }
    }
    void mackieBothWays()
    {
        Rig rig; rig.put(0.4); rig.midi->learn(kFader, 1);
        for (int v : { 1,1,1,1,1,1,1,65 }) rig.send(cc(7, v));
        QCOMPARE(int(rig.saved.mappings.size()), 1);
        for (int i = 0; i < 20; ++i) rig.send(cc(7, 65));
        qDebug() << "encoder" << int(rig.saved.mappings[0].options.encoder) << rig.at();
    }
    void spike()
    {
        Rig rig; rig.map(SourceType::Cc, 7, kFader); rig.put(20.0 / 127);
        for (int v = 15; v < 30; ++v) rig.send(cc(7, v));
        rig.send(cc(7, 127)); const double at = rig.at(); rig.send(cc(7, 30));
        qDebug() << "one bad value 127 while turning at 29:" << at << "then" << rig.at();
    }
    void flood()
    {
        Rig rig; rig.map(SourceType::Cc, 7, kFader);
        for (int c = 0; c < 26; ++c) rig.engine->setGroupMember(GroupKind::Fader, 0, Row::Input, c, true);
        rig.put(0.0);
        QElapsedTimer t; t.start();
        for (int i = 0; i < 20000; ++i) rig.send(cc(7, std::abs(i % 254 - 127)), 1);
        qDebug() << "20000 grouped moves in ms:" << t.elapsed() << "moves" << rig.moves;
    }
    void random_data()
    {
        QTest::addColumn<int>("seed");
        for (int s = 0; s < 400; ++s) QTest::newRow(qPrintable(QString::number(s))) << s;
    }
    void random()
    {
        QFETCH(int, seed);
        std::mt19937 rng(seed);
        auto r = [&](int n) { return int(rng() % unsigned(n)); };
        Rig rig;
        rig.withTalk();
        // CC7 and 8 on the fader, 9 on the other, 7 also on the other sometimes; pitch bend and cc14 as well
        rig.map(SourceType::Cc, 7, kFader);
        rig.map(SourceType::Cc, 8, kFader);
        rig.map(SourceType::Cc14, 9, kOther);
        rig.map(SourceType::PitchBend, 0, kFader);
        if (seed % 2) rig.map(SourceType::Cc, 7, kOther);
        rig.map(SourceType::Note, 1, kTalk);
        rig.map(SourceType::Cc, 64, kTalk);
        rig.map(SourceType::Note, 2, Action{ Action::RecallSnapshot, 0 });
        rig.map(SourceType::Note, 3, Action{ Action::Undo });
        rig.map(SourceType::Note, 4, ParamId{ Kind::Dim });
        rig.map(SourceType::Note, 4, ParamId{ Kind::Link, Row::Input, 0 });
        rig.engine->storeSnapshot(0);
        if (seed % 3) for (int c : { 0, 1 }) rig.engine->setGroupMember(GroupKind::Fader, 0, Row::Input, c, true);
        int knob[3] = { 30, 60, 90 }; int bend = 8000;
        bool note = false, pedal = false; // held, as the service may know
        const ParamId ids[] = { kFader, kOther };
        std::string log;
        for (int i = 0; i < 1500; ++i) {
            const double was[2] = { rig.at(kFader), rig.at(kOther) };
            bool knobMove = false;
            const int what = r(30);
            const int gap = r(4) ? r(40) : r(3000);
            if (what < 16) {
                int k = r(3);
                knob[k] = std::clamp(knob[k] + r(17) - 8, 0, 127);
                knobMove = true;
                if (k == 2) { rig.send(cc(9, knob[k]), gap); rig.send(cc(41, r(128)), 0); }
                else rig.send(cc(7 + k, knob[k]), gap);
            } else if (what < 18) {
                bend = std::clamp(bend + r(1600) - 800, 0, 16383);
                knobMove = true;
                rig.send({ MidiMessage::PitchBend, 0, 0, uint16_t(bend) }, gap);
            } else if (what == 18) rig.put(r(101) / 100.0, ids[r(2)]);
            else if (what == 19) rig.engine->undo();
            else if (what == 20) rig.engine->redo();
            else if (what == 21) rig.send(noteOn(2));
            else if (what == 22) { rig.send(noteOn(1)); note = true; }
            else if (what == 23) { rig.send(noteOff(1)); note = false; pedal = false; } // any release counts? see below
            else if (what == 24) { rig.send(cc(64, r(2) ? 127 : 0)); }
            else if (what == 25) { rig.ports.unplug(rig.box); QVERIFY2(!rig.is(kTalk), "talk after unplug"); note = pedal = false; rig.now += r(3000); rig.box = rig.ports.plug(kBox); }
            else if (what == 26) { if (r(2)) rig.send(noteOn(4)); else rig.send(noteOn(3)); }
            else if (what == 27) { const Speed now = rig.engine->speed(); rig.card.setSpeed(now == Speed::Single ? Speed::Double : Speed::Single); rig.settle(); if (rig.engine->speed() != now) QVERIFY2(!rig.is(kTalk), "talk after rate"); else qDebug() << "speed later"; }
            else if (what == 28) { emit rig.ports.lostMessages(); QVERIFY2(!rig.is(kTalk), "talk after loss"); }
            else { rig.midi->learn(kFader, 1); QVERIFY(!rig.is(kTalk)); rig.midi->cancelLearn(1); }
            if (r(8) == 0) rig.settle();
            if (knobMove)
                for (int f = 0; f < 2; ++f) {
                    const double jump = std::abs(rig.at(ids[f]) - was[f]);
                    // knob steps are up to 8/127; a group may scale it
                    if (jump > 0.13)
                        QFAIL(qPrintable(QStringLiteral("step %1: %2 of %3 from %4 to %5").arg(i).arg(what).arg(f).arg(was[f]).arg(rig.at(ids[f]))));
                }
        }
        rig.send(noteOff(1)); rig.send(cc(64, 0));
        QVERIFY2(!rig.is(kTalk), "talk at end");
    }
    void monitors_data() { random_data(); }
    void monitors()
    {
        QFETCH(int, seed);
        std::mt19937 rng(seed + 7000);
        auto r = [&](int n) { return int(rng() % unsigned(n)); };
        Rig rig;
        rig.withTalk();
        rig.engine->setRole(1, Role::SpeakerB);
        const ParamId ids[] = { { Kind::OutputLevel, Row::Output, 0 }, { Kind::OutputLevel, Row::Output, 2 },
                                { Kind::OutputLevel, Row::Output, 4 }, { Kind::DimLevel }, { Kind::SendLevel, Row::Input, 0, 0 },
                                { Kind::SendLevel, Row::Input, 1, 0 } };
        rig.map(SourceType::Cc, 7, ids[0]);
        rig.map(SourceType::Cc, 8, ids[1]);
        rig.map(SourceType::Cc, 9, ids[3]);
        rig.map(SourceType::Cc, 10, ids[4]);
        rig.map(SourceType::Cc, 11, ids[5]);
        rig.map(SourceType::Cc, 12, ids[0], { .encoder = Encoder::TwosComplement });
        const ParamId buttons[] = { { Kind::Dim }, { Kind::SpeakerB }, { Kind::Mono }, kTalk, { Kind::Link, Row::Input, 0 }, { Kind::Link, Row::Output, 0 } };
        for (int i = 0; i < 6; ++i) rig.map(SourceType::Note, i, buttons[i]);
        if (seed % 2) for (int c : { 0, 4 }) rig.engine->setGroupMember(GroupKind::Fader, 1, Row::Output, c, true);
        int knob[5] = { 30, 60, 90, 50, 70 };
        for (int i = 0; i < 1500; ++i) {
            double was[6]; for (int k = 0; k < 6; ++k) was[k] = rig.at(ids[k]);
            const int what = r(20), gap = r(4) ? r(40) : r(3000);
            bool moved = false;
            if (what < 10) { int k = r(5); knob[k] = std::clamp(knob[k] + r(17) - 8, 0, 127); rig.send(cc(7 + k, knob[k]), gap); moved = true; }
            else if (what < 12) { rig.send(cc(12, r(2) ? 1 + r(8) : 127 - r(8)), gap); moved = true; }
            else if (what < 15) { int b = r(6); if (r(3)) rig.send(noteOn(b), gap); else rig.send(noteOff(b), gap); }
            else if (what == 15) rig.put(r(101) / 100.0, ids[r(6)]);
            else if (what == 16) rig.engine->undo();
            else if (what == 17) { rig.card.setPresent(false); rig.settle(); rig.send(cc(7, r(128))); rig.card.setPresent(true); rig.settle(); if (rig.is(kTalk)) qDebug("talk after card loss"); }
            else if (what == 18) { rig.ports.unplug(rig.box); QVERIFY(!rig.is(kTalk)); rig.now += r(900); rig.box = rig.ports.plug(kBox); }
            else rig.engine->recallSnapshot(0), rig.engine->storeSnapshot(0);
            if (moved) for (int k = 0; k < 6; ++k)
                if (std::abs(rig.at(ids[k]) - was[k]) > 0.13)
                    QFAIL(qPrintable(QStringLiteral("step %1 what %2: control %3 from %4 to %5").arg(i).arg(what).arg(k).arg(was[k]).arg(rig.at(ids[k]))));
        }
        rig.send(noteOff(3)); QVERIFY(!rig.is(kTalk));
    }
};
QTEST_GUILESS_MAIN(TestReview)
#include "tst_review.moc"
