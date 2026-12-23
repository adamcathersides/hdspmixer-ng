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

class TestMidiControl : public QObject {
    Q_OBJECT
private slots:
    // --- Loudness

    void takesOverWhereTheControlIs()
    {
        Rig rig;
        rig.map(SourceType::Cc, 7, kFader);
        rig.put(0.5);
        rig.settle();
        rig.card.resetWriteCount();
        QSignalSpy waiting(rig.midi.get(), &MidiMappings::waiting);
        rig.sweep(7, 120, 70);
        rig.settle();
        QCOMPARE(rig.card.writeCount(), 0);
        QCOMPARE(waiting.size(), 51);
        QVERIFY(near(waiting.last()[1].toDouble(), 70.0 / 127));
        rig.sweep(7, 69, 20);
        rig.settle();
        QVERIFY(near(rig.at(), 20.0 / 127, 1e-6));
        QVERIFY(rig.card.writeCount() > 0);
        QVERIFY(rig.longest <= 2 * kStep);
        rig.engine->undo();
        QVERIFY(near(rig.at(), 0.5, 1e-9)); // one turn, one step
    }

    // After each, the knob has no effect until it is at the control again.
    void waitsAfterEverythingElse_data()
    {
        QTest::addColumn<QString>("what");
        for (const char *what : { "window", "undo", "recall", "group", "rate", "restart", "unplug", "bank" })
            QTest::newRow(what) << QString(what);
    }
    void waitsAfterEverythingElse()
    {
        QFETCH(QString, what);
        Rig rig;
        rig.map(SourceType::Cc, 7, kFader);
        rig.put(0.2);
        rig.put(0.2, kOther);
        rig.engine->storeSnapshot(0);
        rig.sweep(7, 20, 90);
        QVERIFY(near(rig.at(), 90.0 / 127, 1e-6));

        double control = 0.2;
        int knob = 90;
        if (what == "window") {
            rig.put(0.2);
        } else if (what == "undo") {
            rig.engine->undo();
        } else if (what == "recall") {
            QVERIFY(rig.engine->recallSnapshot(0));
        } else if (what == "group") {
            rig.engine->setGroupMember(GroupKind::Fader, 0, Row::Input, 0, true);
            rig.engine->setGroupMember(GroupKind::Fader, 0, Row::Input, 1, true);
            rig.put(0.05, kOther);
            control = rig.at();
        } else if (what == "rate") {
            rig.card.setSpeed(Speed::Double);
            rig.settle();
            rig.card.setSpeed(Speed::Single);
            rig.settle();
            control = rig.at();
            knob = 30;
        } else if (what == "restart") {
            rig.start();
            rig.ports.devicesChanged(rig.ports.devices);
            rig.now += 10'000;
            control = rig.at();
            knob = 30;
        } else if (what == "unplug") {
            rig.ports.unplug(rig.box);
            rig.box = rig.ports.plug(kBox);
            rig.now += 10'000;
            control = rig.at();
            knob = 30;
        } else {
            rig.now += 5000;
            control = rig.at();
            knob = 30;
        }
        QVERIFY(!near(control, knob / 127.0, 0.05));
        rig.moves = 0;
        rig.longest = 0.0;
        rig.send(cc(7, knob));
        rig.send(cc(7, knob + 1));
        QCOMPARE(rig.moves, 0);
        QVERIFY(near(rig.at(), control, 1e-9));
        const int beyond = control > knob / 127.0 ? int(control * 127) + 3 : int(control * 127) - 3;
        rig.sweep(7, knob, beyond);
        QVERIFY(rig.moves > 0);
        QVERIFY(near(rig.at(), beyond / 127.0, 1e-6));
        QVERIFY(rig.longest <= 2 * kStep);
    }

    void positionsAtPowerUpMoveNothing()
    {
        Rig rig;
        rig.map(SourceType::Cc, 7, kFader);
        rig.map(SourceType::Cc, 8, kOther);
        rig.map(SourceType::Cc, 9, kMute);
        rig.put(0.5);
        rig.put(0.3, kOther);
        const auto sendAll = [&](int value) {
            std::vector<MidiMessage> all;
            for (int number = 0; number < 128; ++number)
                all.push_back(cc(number, value));
            rig.ports.play(rig.box, all, rig.now);
        };
        rig.moves = 0;
        rig.ports.unplug(rig.box);
        rig.box = rig.ports.plug(kBox);
        for (int value : { 127, 64, 0, 38, 90 }) {
            rig.now += 100 / 5;
            sendAll(value);
        }
        QCOMPARE(rig.moves, 0);

        // Long after it was connected, as behind a serial bridge
        rig.ports.unplug(rig.box);
        rig.box = rig.ports.plug(kBox);
        rig.now += 10'000;
        sendAll(63); // not a press either
        QVERIFY(near(rig.at(), 0.5) && near(rig.at(kOther), 0.3, 1e-9) && !rig.is(kMute));
    }

    void coarseStepsAndEndsThatAreNeverSent()
    {
        Rig rig;
        rig.map(SourceType::Cc, 7, kFader);
        rig.put(0.5);
        for (int value = 125; value > 50; value -= 11)
            rig.send(cc(7, value), 300);
        QVERIFY(near(rig.at(), 59.0 / 127, 1e-6)); // has passed it between two messages
        QVERIFY(rig.longest <= 0.112);

        rig.put(0.0);
        rig.now += 5000;
        rig.sweep(7, 40, 3);
        rig.sweep(7, 4, 50);
        QVERIFY(near(rig.at(), 50.0 / 127, 1e-6));
    }

    void controlThatTheLayoutLacks()
    {
        Rig rig;
        const ParamId last{ Kind::SendLevel, Row::Input, 25, 0 }; // not at 96 kHz
        rig.map(SourceType::Cc, 7, last);
        rig.card.setSpeed(Speed::Double);
        rig.settle();
        const QString key = rig.saved.mappings[0].target;
        if (const auto there = controlFor(rig.engine->mixer().layout(), key))
            QCOMPARE(controlKey(rig.engine->mixer().layout(), *there), key);
        rig.map(SourceType::Cc, 8, kFader);
        rig.saved.mappings[1].target = QStringLiteral("/input/nothing.1/send/adat1.1/level");
        rig.start();
        rig.ports.devicesChanged(rig.ports.devices);
        rig.now += 10'000;
        rig.moves = 0;
        rig.sweep(8, 0, 127);
        QCOMPARE(rig.moves, 0);
        QCOMPARE(rig.midi->setup().mappings.size(), 2u);
    }

    void severalTargetsInOneGroup()
    {
        Rig rig;
        rig.map(SourceType::Cc, 7, kFader);
        rig.map(SourceType::Cc, 7, kOther);
        const ParamId third{ Kind::SendLevel, Row::Input, 2, 0 };
        for (const ParamId &id : { kFader, kOther, third })
            rig.put(0.5, id);
        for (int ch : { 0, 1, 2 })
            rig.engine->setGroupMember(GroupKind::Fader, 0, Row::Input, ch, true);
        rig.longest = 0.0;
        rig.sweep(7, 63, 90);
        QVERIFY(near(rig.at(), 90.0 / 127, 1e-6));
        QVERIFY(near(rig.at(kOther), 90.0 / 127, 1e-6));
        QVERIFY(near(rig.at(third), 90.0 / 127, 2 * kStep)); // moved once for each step, not twice
        QVERIFY(rig.longest <= 3 * kStep);
        rig.engine->undo();
        for (const ParamId &id : { kFader, kOther, third })
            QVERIFY(near(rig.at(id), 0.5, 1e-9));
    }

    void absentCard()
    {
        Rig rig;
        rig.map(SourceType::Cc, 7, kFader);
        rig.map(SourceType::Note, 1, kMute);
        rig.put(0.5);
        rig.card.setPresent(false);
        rig.moves = 0;
        rig.sweep(7, 40, 90);
        rig.send(noteOn(1));
        QCOMPARE(rig.moves, 0);
    }

    // --- Buttons

    void buttonsToggle()
    {
        Rig rig;
        rig.map(SourceType::Note, 1, kMute);
        rig.map(SourceType::Cc, 20, kMute);
        rig.map(SourceType::Note, 1, ParamId{ Kind::Dim });
        rig.send(noteOn(1));
        rig.send(noteOff(1));
        QVERIFY(rig.is(kMute));
        QVERIFY(!rig.is({ Kind::Dim })); // there is no Main
        rig.send(cc(20, 127));
        rig.send(cc(20, 127));
        QVERIFY(!rig.is(kMute));
        rig.send(cc(20, 0));
        rig.send(cc(20, 127));
        QVERIFY(rig.is(kMute));
        rig.engine->setRole(0, Role::Main);
        rig.send(noteOn(1));
        QVERIFY(!rig.is(kMute) && rig.is({ Kind::Dim }));
    }

    void actions()
    {
        Rig rig;
        rig.map(SourceType::Note, 1, Action{ Action::StoreSnapshot, 2 });
        rig.map(SourceType::Note, 2, Action{ Action::RecallSnapshot, 2 });
        rig.map(SourceType::Note, 3, Action{ Action::Undo });
        rig.map(SourceType::Cc, 4, Action{ Action::Redo });
        rig.map(SourceType::Cc, 7, kFader);
        const auto push = [&](int number) { rig.send(noteOn(number)), rig.send(noteOff(number)); };
        rig.put(0.3);
        push(1);
        QVERIFY(rig.engine->snapshots()[2].filled);
        rig.put(0.6);
        rig.sweep(7, 74, 80);
        push(2);
        QVERIFY(near(rig.at(), 0.3, 1e-9));
        rig.send(cc(7, 81)); // the hand is still on the knob
        QVERIFY(near(rig.at(), 0.3, 1e-9));
        push(3);
        QVERIFY(near(rig.at(), 80.0 / 127, 1e-6));
        rig.send(cc(4, 127));
        QVERIFY(near(rig.at(), 0.3, 1e-9));

        rig.midi->learn(Action{ Action::Undo }, 1);
        push(9);
        QVERIFY(near(rig.at(), 0.3, 1e-9));
        QCOMPARE(rig.saved.mappings.back().target, QStringLiteral("/undo"));
        push(9);
        QVERIFY(near(rig.at(), 80.0 / 127, 1e-6));
    }

    // --- Talk

    void talkWhileHeld_data()
    {
        QTest::addColumn<bool>("note");
        QTest::newRow("note") << true;
        QTest::newRow("cc") << false;
    }
    void talkWhileHeld()
    {
        QFETCH(bool, note);
        Rig rig;
        rig.withTalk();
        const int id = rig.map(note ? SourceType::Note : SourceType::Cc, 5, kTalk);
        const MidiMessage down = note ? noteOn(5) : cc(5, 127), up = note ? noteOff(5) : cc(5, 0);
        rig.send(down);
        QVERIFY(rig.is(kTalk));
        rig.send(up);
        QVERIFY(!rig.is(kTalk));

        const int other = rig.ports.plug(QStringLiteral("Other box: MIDI 1"));
        rig.send(down);
        rig.ports.unplug(other);
        QVERIFY(rig.is(kTalk));
        rig.ports.unplug(rig.box);
        QVERIFY(!rig.is(kTalk));
        rig.box = rig.ports.plug(kBox);
        rig.send(down); // the button's state, told by the device
        QVERIFY(!rig.is(kTalk));
        rig.send(up);
        rig.now += 10'000;
        rig.send(down);
        QVERIFY(rig.is(kTalk));

        rig.ports.lostMessages();
        QVERIFY(!rig.is(kTalk));
        rig.send(up);
        rig.send(down);
        QCOMPARE(rig.midi->learn(kFader, 1), MidiMappings::Learn::Started);
        QVERIFY(!rig.is(kTalk));
        rig.midi->cancelLearn(1);
        QVERIFY(!rig.is(kTalk));
        rig.send(up);
        rig.send(down);
        QVERIFY(rig.is(kTalk));

        rig.card.setSpeed(Speed::Double);
        rig.settle();
        QVERIFY(!rig.is(kTalk));
        rig.send(up);
        rig.send(down);
        QVERIFY(rig.is(kTalk));
        QVERIFY(rig.midi->remove(id));
        QVERIFY(!rig.is(kTalk));
        QVERIFY(!rig.midi->remove(id));
    }

    void releaseWhileSettling()
    {
        Rig rig;
        rig.withTalk();
        rig.map(SourceType::Note, 5, kTalk);
        rig.send(noteOn(5));
        // A second port of the same name; the release comes by that.
        rig.box = rig.ports.plug(kBox);
        QVERIFY(rig.is(kTalk));
        rig.send(noteOff(5));
        QVERIFY(!rig.is(kTalk));
    }

    void talkOfSomebodyElseGoesOn()
    {
        Rig rig;
        rig.withTalk();
        rig.map(SourceType::Note, 5, kTalk);
        rig.engine->holdTalk(1);
        rig.send(noteOff(5));
        rig.ports.lostMessages();
        QVERIFY(rig.is(kTalk));
    }

    // --- Learning

    void learnsAKnob()
    {
        Rig rig;
        QSignalSpy ended(rig.midi.get(), &MidiMappings::learnEnded);
        rig.put(0.5);
        rig.moves = 0;
        QCOMPARE(rig.midi->learn(kFader, 1), MidiMappings::Learn::Started);
        QVERIFY(rig.ports.wantsAll);
        for (int number = 0; number < 128; ++number)
            rig.send(cc(number, 100), 0); // tells where its knobs are
        rig.send(noteOn(7)); // a hand on the fader
        rig.send(cc(31, 0, 1)); // a button
        rig.send(cc(31, 127, 1));
        QCOMPARE(ended.size(), 0);
        rig.send(cc(7, 101));
        QCOMPARE(ended.size(), 1);
        const auto result = ended[0][1].value<LearnResult>();
        QCOMPARE(result.how, LearnResult::Learned);
        QCOMPARE(result.mapping, 1);
        QVERIFY(!rig.ports.wantsAll);
        QCOMPARE(rig.ports.wanted, QStringList{ kBox });
        QCOMPARE(rig.saved.mappings.size(), 1u);
        QCOMPARE(rig.saved.mappings[0].source, (MidiSource{ kBox, SourceType::Cc, 0, 7 }));
        QCOMPARE(rig.moves, 0);
        rig.sweep(7, 102, 50);
        QVERIFY(near(rig.at(), 50.0 / 127, 1e-6));

        // The same again replaces it, another control is added.
        rig.midi->learn(kFader, 1);
        rig.sweep(7, 50, 40);
        QCOMPARE(rig.saved.mappings.size(), 1u);
        rig.midi->learn(kOther, 1);
        rig.sweep(7, 50, 40);
        QCOMPARE(rig.saved.mappings.size(), 2u);
        QCOMPARE(rig.saved.mappings[1].id, 2);
    }

    void aKnobIsNoButton()
    {
        Rig rig;
        QSignalSpy ended(rig.midi.get(), &MidiMappings::learnEnded);
        rig.midi->learn(kMute, 1);
        rig.sweep(7, 70, 0);
        rig.sweep(8, 64, 0);
        QCOMPARE(ended.size(), 0);
        rig.send(cc(20, 0));
        rig.send(cc(20, 127));
        QCOMPARE(ended.size(), 0);
        rig.send(cc(20, 0));
        QCOMPARE(ended.size(), 1);
        QVERIFY(!rig.is(kMute));
        QCOMPARE(rig.saved.mappings[0].source.number, 20);
        rig.midi->learn(kMute, 1);
        rig.send(noteOn(3));
        QCOMPARE(ended.size(), 2);

        rig.withTalk();
        rig.midi->learn(kTalk, 1);
        rig.send(noteOn(4));
        QCOMPARE(ended.size(), 2);
        rig.send(noteOff(4));
        QCOMPARE(ended.size(), 3);
        QVERIFY(!rig.is(kTalk));
    }

    void learningEnds()
    {
        Rig rig;
        QSignalSpy ended(rig.midi.get(), &MidiMappings::learnEnded);
        const auto how = [&] { return ended.takeLast()[1].value<LearnResult>().how; };
        rig.midi->learn(kFader, 1);
        QCOMPARE(rig.midi->learn(kFader, 2), MidiMappings::Learn::Busy);
        rig.midi->cancelLearn(2);
        QCOMPARE(ended.size(), 0);
        rig.midi->cancelLearn(1);
        QCOMPARE(how(), LearnResult::Cancelled);
        rig.midi->learn(kFader, 2);
        rig.now += 30'000;
        QTRY_COMPARE(ended.size(), 1);
        QCOMPARE(how(), LearnResult::TimedOut);
        rig.midi->learn(kFader, 1);
        rig.card.setSpeed(Speed::Double);
        rig.settle();
        QCOMPARE(how(), LearnResult::Cancelled);
        QCOMPARE(rig.midi->learn(ParamId{ Kind::SendLevel, Row::Input, 99, 0 }, 1),
                 MidiMappings::Learn::NoSuchControl);
        QVERIFY(rig.saved.mappings.empty());
    }

    void linkedStripsAreLearnedAsTheFirst()
    {
        Rig rig;
        rig.engine->set({ Kind::Link, Row::Input, 0 }, 1.0, 1);
        rig.midi->learn(kOther, 1);
        rig.sweep(7, 10, 20);
        QCOMPARE(rig.saved.mappings[0].target, controlKey(rig.engine->mixer().layout(), kFader));
    }

    // --- Endless knobs

    void endlessKnobs_data()
    {
        QTest::addColumn<Encoder>("sent");
        QTest::addColumn<Encoder>("mapped");
        for (int sent = 1; sent < 5; ++sent)
            for (int mapped = 1; mapped < 5; ++mapped)
                QTest::addRow("%d as %d", sent, mapped) << Encoder(sent) << Encoder(mapped);
    }
    void endlessKnobs()
    {
        QFETCH(Encoder, sent);
        QFETCH(Encoder, mapped);
        const auto value = [&](int steps) { // of the knob
            switch (sent) {
            case Encoder::TwosComplement: return steps & 127;
            case Encoder::Offset: return 64 + steps;
            case Encoder::SignBit: return steps > 0 ? steps : 64 - steps;
            default: return steps > 0 ? 64 + steps : -steps;
            }
        };
        Rig rig;
        rig.map(SourceType::Cc, 7, kFader, { .encoder = mapped });
        rig.put(0.3);
        rig.moves = 0;
        for (int steps : { 1, 3, 1, -2, 5 })
            rig.send(cc(7, value(steps)));
        QVERIFY(rig.longest <= 5 * kStep + 1e-6); // whatever the mode
        if (sent == mapped)
            QVERIFY(near(rig.at(), 0.3 + 8 * kStep, 1e-6));
        for (int nothing : { 0, 64, 30, 100 })
            rig.send(cc(7, nothing));
        if (sent == mapped) {
            QVERIFY(near(rig.at(), 0.3 + 8 * kStep, 1e-6));
            rig.engine->undo();
            QVERIFY(near(rig.at(), 0.3, 1e-9));
        }
    }

    void endlessKnobAtTheEndsAndAtZero()
    {
        Rig rig;
        rig.map(SourceType::Cc, 7, kFader, { .encoder = Encoder::TwosComplement });
        const double unity = positionOf(kFader, 1.0);
        rig.put(unity - 1.3 * kStep);
        rig.send(cc(7, 1));
        QCOMPARE(*rig.engine->mixer().get(kFader), 1.0);
        rig.send(cc(7, 1));
        QVERIFY(near(rig.at(), unity + kStep, 1e-6));
        for (int i = 0; i < 20; ++i)
            rig.send(cc(7, 15));
        QCOMPARE(rig.at(), 1.0);
        for (int i = 0; i < 20; ++i)
            rig.send(cc(7, 113));
        QCOMPARE(rig.at(), 0.0);
    }

    void endlessKnobMovesTheGroupAfterUndo()
    {
        Rig rig;
        rig.map(SourceType::Cc, 7, kFader, { .encoder = Encoder::TwosComplement });
        rig.put(0.3);
        rig.put(0.3, kOther);
        for (int ch : { 0, 1 })
            rig.engine->setGroupMember(GroupKind::Fader, 0, Row::Input, ch, true);
        rig.send(cc(7, 5));
        rig.engine->undo();
        rig.send(cc(7, 5));
        QVERIFY(near(rig.at(kOther), 0.3 + 5 * kStep, 0.5 * kStep));
    }

    void learnsEndlessKnobs_data()
    {
        QTest::addColumn<std::vector<int>>("values");
        QTest::addColumn<Encoder>("encoder");
        const auto row = [](const char *name, std::vector<int> values, Encoder encoder) {
            QTest::newRow(name) << values << encoder;
        };
        row("two's complement", { 1, 1, 2, 127 }, Encoder::TwosComplement);
        row("one way", { 1, 1, 1, 2, 1, 1 }, Encoder::TwosComplement);
        row("down", { 127, 127, 127, 126, 127, 127 }, Encoder::TwosComplement);
        row("offset", { 65, 65, 63 }, Encoder::Offset);
        row("offset, one way", { 65, 65, 65, 66, 65, 65 }, Encoder::Offset);
        row("sign bit", { 1, 1, 65 }, Encoder::SignBit);
        row("normal near 64", { 61, 62, 63, 65, 66, 67 }, Encoder::Absolute);
        row("normal near 0", { 1, 2, 3, 4, 5, 6 }, Encoder::Absolute);
        row("normal, to 0", { 3, 2, 0 }, Encoder::Absolute);
    }
    void learnsEndlessKnobs()
    {
        QFETCH(std::vector<int>, values);
        QFETCH(Encoder, encoder);
        Rig rig;
        rig.midi->learn(kFader, 1);
        for (int value : values) {
            QVERIFY(rig.saved.mappings.empty());
            rig.send(cc(7, value));
        }
        QCOMPARE(rig.saved.mappings.size(), 1u);
        QCOMPARE(rig.saved.mappings[0].options.encoder, encoder);
    }

    // --- 14 bit

    void fourteenBits_data()
    {
        QTest::addColumn<bool>("together"); // or the lower half after a while
        QTest::newRow("together") << true;
        QTest::newRow("apart") << false;
    }
    void fourteenBits()
    {
        QFETCH(bool, together);
        Rig rig;
        rig.map(SourceType::Cc14, 7, kFader);
        rig.put(3000 / 16383.0);
        std::vector<double> seen;
        connect(rig.engine.get(), &Engine::changed, rig.engine.get(), [&] { seen.push_back(rig.at()); });
        const auto send = [&](int value) {
            rig.send(cc(7, value >> 7), 5);
            if (!together)
                QTest::qWait(6);
            rig.send(cc(39, value & 127), 0);
        };
        for (int value = 3000; value <= 3400; value += 9)
            send(value);
        QVERIFY(seen.size() > 40);
        QVERIFY(std::is_sorted(seen.begin(), seen.end()));
        seen.clear();
        for (int value = 3400; value >= 3000; value -= 9)
            send(value);
        QVERIFY(seen.size() > 40);
        QVERIFY(std::is_sorted(seen.rbegin(), seen.rend()));
        send(3001);
        QVERIFY(near(rig.at(), 3001 / 16383.0, 1e-6));
        QVERIFY(rig.longest <= 0.012);
        // An upper half alone is not lost.
        rig.send(cc(7, 24));
        QTRY_VERIFY(near(rig.at(), 24 * 128 / 16383.0, 1e-6));
    }

    void upperHalfOnly()
    {
        Rig rig;
        rig.map(SourceType::Cc14, 7, kFader);
        rig.put(0.5);
        rig.sweep(7, 60, 100);
        rig.sweep(7, 101, 127);
        QTRY_COMPARE(rig.at(), 1.0);
    }

    void pitchBend()
    {
        Rig rig;
        rig.map(SourceType::PitchBend, 0, kFader);
        rig.put(0.5);
        for (int value = 9000; value >= 4000; value -= 100)
            rig.send({ MidiMessage::PitchBend, 0, 0, uint16_t(value) });
        QVERIFY(near(rig.at(), 4000 / 16383.0, 1e-6));
        QVERIFY(rig.longest <= 0.02);
    }

    void learnsFourteenBits()
    {
        Rig rig;
        rig.midi->learn(kFader, 1);
        for (int number = 0; number < 128; ++number)
            rig.send(cc(number, 100), 0); // no pairs
        rig.send(cc(9, 101));
        QCOMPARE(rig.saved.mappings.at(0).source.type, SourceType::Cc);

        for (const bool repeatsUpper : { true, false }) {
            rig.midi->learn(kFader, 1);
            rig.send(cc(7, 20));
            rig.send(cc(39, 5), 0);
            if (repeatsUpper)
                rig.send(cc(7, 20));
            rig.send(cc(39, 60), 0);
            QCOMPARE(rig.saved.mappings.size(), 2u);
            QCOMPARE(rig.saved.mappings[1].source, (MidiSource{ kBox, SourceType::Cc14, 0, 7 }));
        }

        rig.midi->learn(kFader, 1);
        rig.send({ MidiMessage::PitchBend, 3, 0, 8192 });
        rig.send({ MidiMessage::PitchBend, 3, 0, 8200 });
        QCOMPARE(rig.saved.mappings.at(2).source, (MidiSource{ kBox, SourceType::PitchBend, 3, 0 }));
    }

    void failedSaveIsAProblem()
    {
        Rig rig;
        rig.map(SourceType::Note, 1, kMute);
        rig.canSave = false;
        rig.midi->setFeedback(kBox, false);
        QVERIFY(!rig.midi->problem().isEmpty());
        rig.canSave = true;
        rig.midi->setFeedback(kBox, true);
        QVERIFY(rig.midi->problem().isEmpty());
        QVERIFY(rig.saved.silent.empty());
    }

    void editing()
    {
        Rig rig;
        const int id = rig.map(SourceType::Cc, 7, kFader);
        rig.map(SourceType::Cc, 8, kFader);
        Mapping wanted = rig.midi->setup().mappings[0];
        wanted.source.number = 8; // now both are the same
        QVERIFY(rig.midi->edit(wanted));
        QCOMPARE(rig.saved.mappings, std::vector{ wanted });
        wanted.id = id + 10;
        QVERIFY(!rig.midi->edit(wanted));
    }
};

QTEST_GUILESS_MAIN(TestMidiControl)
#include "tst_midi_control.moc"
