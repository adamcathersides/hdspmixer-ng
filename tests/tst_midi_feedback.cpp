// SPDX-License-Identifier: GPL-2.0-or-later
#include "service/midi_feedback.h"

#include "card/sim_card.h"
#include "core/control_value.h"
#include "fake_ports.h"
#include "service/control_key.h"

#include <QTemporaryDir>
#include <QtTest>

#include <memory>

using namespace hdsp;

namespace {

const QString kBox = "Knob box: MIDI 1";
const ParamId kLevel{ Kind::SendLevel, Row::Input, 0, 0 };
const ParamId kLevel2{ Kind::SendLevel, Row::Input, 1, 0 };
const ParamId kPan{ Kind::SendPan, Row::Input, 0, 0 };
const ParamId kMute{ Kind::Mute, Row::Input, 0 };

MidiMessage cc(int number, int value)
{
    return { MidiMessage::ControlChange, 0, uint8_t(number), uint16_t(value) };
}
MidiMessage note(int number, int velocity)
{
    return { velocity ? MidiMessage::NoteOn : MidiMessage::NoteOff, 0, uint8_t(number),
             uint16_t(velocity) };
}

struct Rig {
    QTemporaryDir dir;
    SimCard card;
    Store store{ dir.path() };
    Engine engine{ card, store, [] { return false; } };
    FakePorts ports;
    qint64 now = 100'000;
    MidiFeedback feedback{ engine, ports, [this] { return now; } };
    MidiSetup setup;
    int returnsAfter = -1; // ms, everything that it gets
    std::vector<std::pair<qint64, MidiMessage>> returning;
    int real = 0; // messages that were not taken for returned ones
    std::vector<std::pair<qint64, MidiMessage>> got;

    Rig() { engine.start(); }
    void map(const Target &target, SourceType type, int number, MappingOptions options = {},
             const QString &device = kBox)
    {
        setup.mappings.push_back({ int(setup.mappings.size()) + 1, { device, type, 0, number },
                                   controlKey(engine.mixer().layout(), target), options });
    }
    void update() { feedback.set(setup, ports.devices); }
    void plug()
    {
        ports.plug(kBox);
        update();
        run(1000);
        got.clear();
        real = 0;
    }
    bool hear(const MidiMessage &message)
    {
        const bool echo = feedback.isEcho({ 1, kBox, message, now });
        real += !echo;
        return echo;
    }
    void run(int ms)
    {
        for (int i = 0; i < ms; ++i) {
            ++now;
            for (const auto &[at, message] : std::vector(returning))
                if (at <= now)
                    hear(message.type == MidiMessage::NoteOn ? note(message.number, message.value)
                                                             : message);
            std::erase_if(returning, [&](const auto &r) { return r.first <= now; });
            feedback.tick();
            for (const auto &[device, message] : std::exchange(ports.sent, {})) {
                got.push_back({ now, message });
                if (returnsAfter >= 0)
                    returning.push_back({ now + returnsAfter, message });
            }
        }
    }
    void set(const ParamId &id, double position)
    {
        engine.set(id, valueAt(id, position), 1);
    }
    std::vector<MidiMessage> take()
    {
        std::vector<MidiMessage> result;
        for (const auto &[at, message] : std::exchange(got, {}))
            result.push_back(message);
        return result;
    }
};

using Messages = std::vector<MidiMessage>;

} // namespace

class TestMidiFeedback : public QObject {
    Q_OBJECT
private slots:
    void eachInItsOwnType()
    {
        Rig rig;
        rig.set(kLevel, 1.0);
        rig.engine.set(kPan, 0.5, 1);
        rig.engine.set(kMute, 1.0, 1);
        rig.map(kLevel, SourceType::Cc, 7);
        rig.map(kLevel, SourceType::Cc14, 3);
        rig.map(kPan, SourceType::PitchBend, 0);
        rig.map(kPan, SourceType::Cc, 8);
        rig.map(kMute, SourceType::Note, 40);
        rig.map(kMute, SourceType::Cc, 41);
        rig.map(Action{ Action::Undo }, SourceType::Note, 42);
        rig.ports.plug(kBox);
        rig.update();
        rig.run(50);
        QCOMPARE(rig.take(),
                 (Messages{ cc(7, 127), cc(8, 64), cc(41, 127), cc(3, 127), cc(35, 127),
                            { MidiMessage::PitchBend, 0, 0, 8192 }, note(40, 127) }));
        rig.engine.set(kMute, 0.0, 1);
        rig.run(50);
        QCOMPARE(rig.take(),
                 (Messages{ cc(41, 0), { MidiMessage::NoteOn, 0, 40, 0 } }));
    }

    void whatIsSentMeansTheSamePosition()
    {
        Rig rig;
        rig.map(kLevel, SourceType::Cc, 7);
        rig.map(kPan, SourceType::Cc, 8);
        rig.plug();
        for (int value = 0; value <= 127; ++value) {
            rig.set(kLevel, midiPosition(kLevel, value, 127));
            rig.engine.set(kPan, midiPosition(kPan, value, 127), 1);
            rig.run(25);
        }
        for (const MidiMessage &last : { cc(7, 127), cc(8, 127) })
            QCOMPARE(std::count_if(rig.got.begin(), rig.got.end(),
                                   [&](const auto &g) { return g.second == last; }), 1);
        int expected[2] = { 0, 0 };
        for (const Messages sent = rig.take(); const MidiMessage &message : sent) {
            int &next = expected[message.number - 7];
            QVERIFY(message.value == next || message.value == next + 1); // the first may be there
            next = message.value;
        }
    }

    void theLatestAtMostEvery20Ms()
    {
        Rig rig;
        rig.map(kLevel, SourceType::Cc, 7);
        rig.plug();
        for (int i = 0; i <= 1000; ++i) {
            rig.set(kLevel, i / 1000.0);
            rig.run(1);
        }
        rig.run(100);
        QVERIFY(rig.got.size() >= 40 && rig.got.size() <= 52);
        for (size_t i = 1; i < rig.got.size(); ++i)
            QVERIFY(rig.got[i].first - rig.got[i - 1].first >= 20);
        QCOMPARE(rig.got.back().second, cc(7, 127));
    }

    void manyAtOnceDoNotFillACable()
    {
        Rig rig;
        for (int i = 0; i < 100; ++i)
            rig.map(kLevel, SourceType::Cc, i);
        rig.plug();
        for (int i = 0; i <= 50; ++i) {
            rig.set(kLevel, 0.5 + i / 100.0);
            rig.run(20);
        }
        QVERIFY(rig.got.size() <= 52 * size_t(MidiFeedback::kAtOnce));
        rig.run(200);
        std::map<int, int> last;
        for (const MidiMessage &message : rig.take())
            last[message.number] = message.value;
        QCOMPARE(last.size(), size_t(100));
        for (const auto &[number, value] : last)
            QCOMPARE(value, 127);
    }

    void aMovingKnobIsLeftAlone()
    {
        Rig rig;
        rig.map(kLevel, SourceType::Cc, 7);
        rig.plug();
        for (int i = 0; i < 40; ++i) { // the window moves it, too
            QVERIFY(!rig.hear(cc(7, i)));
            rig.set(kLevel, 0.5 + i / 100.0);
            rig.run(20);
        }
        QCOMPARE(rig.take(), Messages());
        rig.run(270);
        QCOMPARE(rig.take(), Messages());
        rig.run(60);
        QCOMPARE(rig.take(), (Messages{ cc(7, 113) }));

        rig.hear(cc(7, 100)); // the mixer follows: it is there already
        rig.set(kLevel, midiPosition(kLevel, 100, 127));
        rig.run(1000);
        QCOMPARE(rig.take(), Messages());
    }

    void noLoop_data()
    {
        QTest::addColumn<int>("delay");
        for (int delay : { 1, 15, 200, 450 })
            QTest::addRow("%d ms", delay) << delay;
    }
    // With a device that returns everything
    void noLoop()
    {
        QFETCH(int, delay);
        Rig rig;
        rig.returnsAfter = delay;
        rig.map(kLevel, SourceType::Cc, 7);
        rig.map(kLevel2, SourceType::Cc14, 3);
        rig.map(kPan, SourceType::PitchBend, 0);
        rig.map(kMute, SourceType::Note, 40);
        rig.map(kMute, SourceType::Cc, 41);
        rig.plug();
        for (int i = 0; i <= 200; ++i) { // to and fro
            const double position = 0.5 + 0.4 * std::sin(i / 15.0);
            rig.set(kLevel, position);
            rig.set(kLevel2, position);
            rig.engine.set(kPan, position, 1);
            if (i % 20 == 0)
                rig.engine.set(kMute, i % 40 ? 0.0 : 1.0, 1);
            rig.run(10);
        }
        rig.run(1000);
        QCOMPARE(rig.real, 0);
        rig.got.clear();
        rig.run(3000);
        QCOMPARE(rig.take(), Messages());
    }

    // One whose motor stops a step beside, and says so
    void inexactDeviceComesToRest()
    {
        Rig rig;
        rig.map(kLevel, SourceType::PitchBend, 0);
        rig.plug();
        rig.set(kLevel, 0.6);
        int answers = 0;
        for (int i = 0; i < 5000; ++i) {
            rig.run(1);
            for (MidiMessage message : rig.take()) {
                ++message.value;
                ++answers;
                if (!rig.hear(message))
                    rig.set(kLevel, midiPosition(kLevel, message.value, 16383));
            }
        }
        QCOMPARE(answers, 1);
    }

    void buttonPressedTwice()
    {
        for (const bool returns : { false, true }) {
            Rig rig;
            rig.returnsAfter = returns ? 5 : -1;
            rig.map(kMute, SourceType::Note, 40);
            rig.plug();
            for (int i = 0; i < 4; ++i) {
                const bool counts = !rig.hear(note(40, 127));
                QVERIFY(counts || returns);
                if (counts)
                    rig.engine.set(kMute, i % 2 ? 0.0 : 1.0, kMidiOrigin);
                rig.run(50);
                QVERIFY(!counts || !rig.hear(note(40, 0))); // or talkback would stay on
                rig.run(100);
            }
            QVERIFY(!rig.take().empty()); // the light does not wait for the hand to rest
            rig.run(1000);
            rig.take();
            // A light that the device has changed by itself is set right.
            rig.hear(note(40, 100));
            rig.hear(note(40, 0));
            rig.run(400);
            QCOMPARE(rig.take().size(), size_t(1));
        }
    }

    void deviceComesBack()
    {
        Rig rig;
        rig.map(kLevel, SourceType::Cc, 7);
        rig.map(kLevel, SourceType::Cc, 7, {}, "Mute box");
        rig.setup.silent = { "Mute box" };
        rig.ports.plug("Mute box");
        rig.plug();
        rig.set(kLevel, 0.25);
        rig.run(50);
        QCOMPARE(rig.take(), (Messages{ cc(7, 32) }));
        rig.update(); // nothing is new
        rig.run(50);
        QCOMPARE(rig.take(), Messages());
        rig.ports.unplug(2);
        rig.update();
        rig.set(kLevel, 1.0);
        rig.run(50);
        QCOMPARE(rig.take(), Messages());
        rig.ports.plug(kBox);
        rig.update();
        rig.run(50);
        QCOMPARE(rig.take(), (Messages{ cc(7, 127) }));
        rig.setup.silent.clear();
        rig.update();
        rig.run(50);
        QCOMPARE(rig.take(), (Messages{ cc(7, 127) })); // the other one
    }

    void newLayoutSendsEverything()
    {
        Rig rig;
        rig.map(kLevel, SourceType::Cc, 7);
        rig.map(ParamId{ Kind::SendLevel, Row::Input, 25, 0 }, SourceType::Cc, 8);
        rig.plug();
        rig.card.setSpeed(Speed::Double);
        rig.run(50);
        const Messages sent = rig.take();
        QCOMPARE(std::count_if(sent.begin(), sent.end(),
                               [](const MidiMessage &m) { return m.number == 7; }), 1);
    }
};

QTEST_GUILESS_MAIN(TestMidiFeedback)
#include "tst_midi_feedback.moc"
