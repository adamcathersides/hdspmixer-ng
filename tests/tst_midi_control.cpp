// SPDX-License-Identifier: GPL-2.0-or-later
#include "card/sim_card.h"
#include "core/control_value.h"
#include "fake_ports.h"
#include "service/control_key.h"
#include "service/mapping_file.h"
#include "service/midi_control.h"

#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include <cmath>
#include <memory>
#include <random>
#include <set>
#include <utility>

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

    // Without feedback a press can come at any time.
    explicit Rig(bool feedback = false)
    {
        if (!feedback)
            saved.silent = { kBox };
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
                                 if (shapeOf(c.id.kind) == ControlShape::Level || c.id.kind == Kind::SendPan)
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

    void jumps()
    {
        Rig rig;
        rig.map(SourceType::Cc, 7, kFader, { .pickup = Pickup::Jump });
        rig.put(0.2);
        rig.put(0.2, kOther);
        for (int ch : { 0, 1 })
            rig.engine->setGroupMember(GroupKind::Fader, 0, Row::Input, ch, true);
        rig.send(cc(7, 90)); // may be the device that tells where the knob is
        rig.send(cc(7, 90));
        QCOMPARE(rig.moves, 0);
        rig.send(cc(7, 89));
        QVERIFY(near(rig.at(), 89.0 / 127, 1e-6));
        QVERIFY(near(rig.at(kOther), 0.2, 1e-9)); // alone
        rig.sweep(7, 88, 80);
        QVERIFY(near(rig.at(), 80.0 / 127, 1e-6));
        QVERIFY(rig.at(kOther) < 0.2 - 2 * kStep); // together
        rig.engine->undo();
        QVERIFY(near(rig.at(), 0.2, 1e-9) && near(rig.at(kOther), 0.2, 1e-9));
        rig.send(cc(7, 80)); // repeated
        QVERIFY(near(rig.at(), 0.2, 1e-9));
    }

    void onWhileHeld()
    {
        Rig rig;
        rig.withTalk();
        const MappingOptions held{ .button = ButtonMode::Follow };
        rig.map(SourceType::Note, 1, kMute, held);
        rig.map(SourceType::Cc, 2, kMute, held);
        rig.map(SourceType::Note, 5, kTalk, held);
        rig.send(noteOff(1));
        rig.send(noteOn(1));
        rig.send(cc(2, 127));
        rig.send(noteOff(1));
        QVERIFY(rig.is(kMute)); // the other button still holds it
        rig.send(cc(2, 0));
        QVERIFY(!rig.is(kMute));
        rig.engine->set(kMute, 1.0, 1);
        rig.send(cc(2, 0)); // told by the device, not let go
        QVERIFY(rig.is(kMute));
        rig.send(noteOn(1));
        QVERIFY(rig.is(kMute)); // on, not toggled
        rig.send(noteOff(1));
        QVERIFY(!rig.is(kMute));

        rig.send(noteOn(1));
        rig.send(noteOn(5));
        QVERIFY(rig.is(kTalk));
        rig.ports.unplug(rig.box);
        QVERIFY(!rig.is(kTalk) && rig.is(kMute));
    }

    // The switch cannot follow while the layout lacks it, but does once it is back.
    void letGoAtAnotherRate_data()
    {
        QTest::addColumn<QString>("what");
        for (const char *what : { "note", "cc", "still held", "pressed again", "other button", "removed", "unplugged" })
            QTest::newRow(what) << QString(what);
    }
    void letGoAtAnotherRate()
    {
        QFETCH(QString, what);
        Rig rig;
        const ParamId last{ Kind::Mute, Row::Input, 4 }; // not at 96 kHz
        const MappingOptions held{ .button = ButtonMode::Follow };
        const bool isCc = what == "cc";
        const int id = rig.map(isCc ? SourceType::Cc : SourceType::Note, 1, last, held);
        rig.map(SourceType::Note, 2, last, held);
        const MidiMessage down = isCc ? cc(1, 127) : noteOn(1), up = isCc ? cc(1, 0) : noteOff(1);
        rig.send(down);
        if (what == "other button")
            rig.send(noteOn(2));
        QVERIFY(rig.is(last));

        rig.card.setSpeed(Speed::Double);
        rig.settle();
        QVERIFY(!controlFor(rig.engine->mixer().layout(), rig.saved.mappings[0].target));
        if (what != "still held")
            rig.send(up);
        if (what == "pressed again")
            rig.send(down);
        if (what == "removed")
            QVERIFY(rig.midi->remove(id));
        if (what == "unplugged")
            rig.ports.unplug(rig.box);
        rig.card.setSpeed(Speed::Single);
        rig.settle();

        if (what == "still held" || what == "pressed again") {
            QVERIFY(rig.is(last));
            rig.send(up);
        } else if (what == "other button") {
            QVERIFY(rig.is(last));
            rig.send(noteOff(2));
        } else if (what == "removed") {
            QVERIFY(rig.is(last)); // nothing has a say in it any more
            return;
        }
        QVERIFY(!rig.is(last));
        if (what == "unplugged")
            return;
        // Nothing is left of it that would keep another button from working.
        rig.send(noteOn(2));
        QVERIFY(rig.is(last));
        rig.send(noteOff(2));
        QVERIFY(!rig.is(last));
    }

    // --- Feedback

    // Everything that was sent to the box comes back at once.
    void returned(Rig &rig)
    {
        for (const auto &[device, message] : std::exchange(rig.ports.sent, {}))
            if (device == kBox)
                rig.send(message, 5);
    }

    void tellsTheDevice()
    {
        Rig rig(true);
        rig.map(SourceType::Cc, 7, kFader);
        rig.map(SourceType::Cc, 20, kMute);
        rig.ports.unplug(rig.box);
        rig.ports.sent.clear();
        rig.now += 1000;
        rig.box = rig.ports.plug(kBox);
        QCOMPARE(rig.ports.sent.size(), 2u); // a new device gets everything
        rig.now += 1000;
        rig.ports.sent.clear();
        rig.put(90.0 / 127);
        QVERIFY(std::find(rig.ports.sent.begin(), rig.ports.sent.end(), std::pair(kBox, cc(7, 90)))
                != rig.ports.sent.end());
        rig.midi->setFeedback(kBox, false);
        rig.now += 1000;
        rig.ports.sent.clear();
        rig.put(0.1);
        QVERIFY(rig.ports.sent.empty());
    }

    void returnedMessagesDoNothing()
    {
        Rig rig(true);
        rig.map(SourceType::Cc, 7, kFader);
        rig.map(SourceType::Cc14, 3, kOther);
        rig.map(SourceType::Cc, 20, kMute);
        returned(rig);
        rig.now += 1000;

        rig.put(0.7);
        rig.put(0.4, kOther);
        rig.engine->set(kMute, 1.0, 1);
        rig.moves = 0;
        for (int i = 0; i < 5; ++i) {
            rig.now += 30;
            QTest::qWait(30);
            returned(rig);
        }
        QTest::qWait(10); // for lower halves that do not come
        QCOMPARE(rig.moves, 0);
        QVERIFY(near(rig.at(), 0.7, 1e-9) && near(rig.at(kOther), 0.4, 1e-9) && rig.is(kMute));

        // The returned 127 was no press, so the first one works.
        rig.now += 1000;
        rig.send(cc(20, 127));
        QVERIFY(!rig.is(kMute));

        // Nor is a returned value a knob that somebody turns.
        rig.midi->learn(ParamId{ Kind::SendLevel, Row::Input, 2, 0 }, 1);
        for (double position : { 0.2, 0.3 }) {
            rig.now += 1000;
            rig.ports.sent.clear();
            rig.put(position);
            QTest::qWait(30);
            returned(rig);
        }
        QCOMPARE(rig.midi->setup().mappings.size(), 3u);
    }

    void returnedWhenAnotherOfThatNameAppears()
    {
        Rig rig(true);
        rig.withTalk();
        rig.map(SourceType::Note, 5, kTalk);
        rig.now += 1000;
        rig.ports.sent.clear();
        rig.engine->holdTalk(1);
        QCOMPARE(rig.ports.sent.size(), 1u);
        rig.ports.plug(kBox);
        rig.send(noteOn(5, 127)); // it comes back
        rig.engine->releaseTalk(1);
        QVERIFY(!rig.is(kTalk));
    }

    void handPassesWhatWasJustSent()
    {
        Rig rig(true);
        rig.map(SourceType::Cc, 7, kFader);
        rig.put(0.2);
        rig.sweep(7, 20, 90);
        QVERIFY(near(rig.at(), 90.0 / 127, 1e-6));
    }

    // The box returns nothing. Its knob goes back to what it was just sent.
    void knobStopsAtWhatWasJustSent()
    {
        Rig rig(true);
        rig.map(SourceType::Cc, 7, kFader);
        rig.put(0.1);
        rig.send(cc(7, 10), 1000); // so it has not returned that
        rig.now += 1000;
        rig.put(64.0 / 127);
        for (int value : { 63, 60, 56, 64 })
            rig.send(cc(7, value));
        QVERIFY(near(rig.at(), 64.0 / 127, 1e-6));
    }

    void endlessKnobSendsWhatItWasJustSent()
    {
        Rig rig(true);
        rig.map(SourceType::Cc, 7, kFader, { .encoder = Encoder::Offset });
        rig.put(0.1);
        rig.send(cc(7, 65), 1000); // so it has not returned that
        rig.now += 1000;
        rig.put(65.0 / 127);
        for (int i = 0; i < 10; ++i)
            rig.send(cc(7, 65));
        QVERIFY(near(rig.at(), 75.0 / 127, 1e-6));
    }

    // The release has the value that the level was just sent.
    void talkEndsAlsoIfALevelSharesItsButton_data()
    {
        QTest::addColumn<bool>("echoes");
        QTest::newRow("returns nothing") << false;
        QTest::newRow("returns everything") << true;
    }
    void talkEndsAlsoIfALevelSharesItsButton()
    {
        QFETCH(bool, echoes);
        Rig rig(true);
        rig.withTalk();
        rig.map(SourceType::Cc, 5, kFader);
        rig.map(SourceType::Cc, 5, kTalk);
        rig.now += 1000;
        rig.ports.sent.clear();
        rig.put(0.5);
        if (echoes)
            returned(rig);
        else
            rig.send(cc(5, 0), 1000);
        for (int i = 0; i < 2; ++i) { // the next press works, too
            rig.now += 1000;
            rig.put(0.5);
            rig.now += 1000;
            rig.put(0.0);
            rig.send(cc(5, 127));
            QVERIFY(rig.is(kTalk));
            rig.send(cc(5, 0), 200);
            QVERIFY(!rig.is(kTalk));
        }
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
        row("offset", { 65, 65, 63 }, Encoder::Offset);
        row("sign bit", { 1, 1, 65 }, Encoder::SignBit);
        row("normal near 64", { 61, 62, 63, 65, 66, 63, 48 }, Encoder::Absolute);
        row("normal near 0", { 5, 5, 4, 3, 2, 1, 2, 3, 15, 16 }, Encoder::Absolute);
        row("normal, thrown", { 5, 120, 120, 15, 14, 100 }, Encoder::Absolute);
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

    // Hands on several controllers and in the window, at random, while devices, the card
    // and its rate come and go.
    void neverJumpsNorLeavesTalkOn_data()
    {
        QTest::addColumn<int>("seed");
        for (int seed = 1; seed <= 40; ++seed)
            QTest::addRow("%d", seed) << seed;
    }
    void neverJumpsNorLeavesTalkOn()
    {
        QFETCH(int, seed);
        std::mt19937 random{ unsigned(seed) };
        const auto chance = [&](double p) { return std::bernoulli_distribution(p)(random); };
        const auto below = [&](int n) { return std::uniform_int_distribution<int>(0, n - 1)(random); };

        Rig rig(seed % 2 == 0);
        rig.withTalk();
        const QString names[] = { kBox, kBox, QStringLiteral("Other box: MIDI 1") }; // two of one name
        const Layout &layout = rig.engine->mixer().layout();
        const ParamId pan{ Kind::SendPan, Row::Input, 0, 0 }, out{ Kind::OutputLevel, Row::Output, 0 };
        const ParamId levels[] = { kFader, kOther, out, pan };
        const auto add = [&](const QString &device, SourceType type, int number, const Target &target,
                             MappingOptions options = {}) {
            const int id = int(rig.saved.mappings.size()) + 1;
            rig.saved.mappings.push_back({ id, { device, type, 0, number }, controlKey(layout, target), options });
        };
        for (const QString &device : { names[0], names[2] }) {
            add(device, SourceType::Cc, 1, kFader); // one control, many sources
            add(device, SourceType::Cc, 2, kFader);
            add(device, SourceType::Cc, 2, kOther); // and many controls for one
            add(device, SourceType::Cc14, 3, kFader);
            add(device, SourceType::PitchBend, 0, out);
            add(device, SourceType::Cc, 4, pan);
            add(device, SourceType::Cc, 5, kOther, { .encoder = Encoder::TwosComplement });
            add(device, SourceType::Note, 1, kTalk);
            add(device, SourceType::Note, 2, kTalk, { .button = ButtonMode::Follow });
            add(device, SourceType::Cc, 20, kTalk);
            add(device, SourceType::Note, 3, kMute, { .button = ButtonMode::Follow });
            add(device, SourceType::Note, 4, Action{ Action::Undo });
            add(device, SourceType::Note, 5, Action{ Action::RecallSnapshot, 0 });
        }
        rig.start();
        rig.withTalk();
        rig.engine->storeSnapshot(0);
        rig.ports.unplug(rig.box);
        int ports[3];
        for (int i = 0; i < 3; ++i)
            ports[i] = rig.ports.plug(names[i]);

        std::set<std::pair<int, int>> down; // device and button
        double knobs[3][5];
        for (auto &device : knobs)
            for (double &knob : device)
                knob = below(1000) / 999.0;
        const auto play = [&](int device, const MidiMessage &message) {
            rig.ports.play(ports[device], { message }, rig.now);
        };
        int moved = 0, talked = 0;
        for (int i = 0; i < 20'000; ++i) {
            rig.now += chance(0.05) ? 1000 : 160; // never so quick that any step is followed
            rig.longest = 0.0;
            rig.moves = 0;
            const int device = below(3);
            const double what = below(1000) / 1000.0;
            if (what < 0.75) {
                const int which = below(5);
                double &knob = knobs[device][which];
                knob = chance(0.03) ? below(1000) / 999.0 : std::clamp(knob + (below(161) - 80) / 1000.0, 0.0, 1.0);
                const int fine = int(std::lround(knob * 16383));
                if (which == 0) {
                    play(device, { MidiMessage::PitchBend, 0, 0, uint16_t(fine) });
                } else if (which == 3) {
                    play(device, cc(3, fine >> 7));
                    if (chance(0.9))
                        play(device, cc(35, fine & 127));
                } else {
                    play(device, cc(which, fine >> 7));
                }
            } else if (what < 0.78) {
                play(device, cc(5, below(128)));
            } else if (what < 0.86) {
                const int button = below(6);
                const bool press = down.insert({ device, button }).second;
                if (!press)
                    down.erase({ device, button });
                if (button == 0)
                    play(device, cc(20, press ? 127 : 0));
                else
                    play(device, press ? noteOn(button) : noteOff(button));
            } else if (what < 0.94) {
                rig.put(below(1000) / 999.0, levels[below(4)]);
            } else if (what < 0.95) {
                rig.engine->setGroupMember(GroupKind::Fader, 0, Row::Input, below(2), chance(0.5));
            } else if (what < 0.96) {
                rig.engine->undo();
            } else if (what < 0.965) {
                rig.card.setSpeed(chance(0.5) ? Speed::Single : Speed::Double);
            } else if (what < 0.97) {
                rig.card.setPresent(chance(0.7));
            } else if (what < 0.975) {
                rig.ports.lostMessages();
            } else if (what < 0.98) {
                rig.midi->learn(kFader, 1);
                rig.midi->cancelLearn(1);
            } else if (what < 0.99) {
                rig.ports.unplug(ports[device]);
                std::erase_if(down, [&](const auto &button) { return button.first == device; });
                ports[device] = rig.ports.plug(names[device]);
            }
            for (const auto &[name, message] : std::exchange(rig.ports.sent, {}))
                if (seed % 4 == 0 && chance(0.9))
                    play(name == kBox ? 0 : 2, message);
            // The most is an endless knob's: 15 steps, and half a one to stop at 0 dB.
            QVERIFY2(rig.longest <= 15.5 * kStep + 1e-6, qPrintable(QString::number(rig.longest)));
            moved += rig.moves > 0;
            const bool held = std::any_of(down.begin(), down.end(), [](const auto &b) { return b.second <= 2; });
            QVERIFY(!rig.is(kTalk) || held);
            talked += rig.is(kTalk);
        }
        QVERIFY(moved > 500 && talked > 50);
        for (int port : ports)
            rig.ports.unplug(port);
        QVERIFY(!rig.is(kTalk));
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

    // A mode guessed from one way could raise the level whichever way the knob turns.
    void endlessKnobTurnedOneWay()
    {
        for (int value : { 1, 127, 65, 63 }) {
            Rig rig;
            QSignalSpy oneWay(rig.midi.get(), &MidiMappings::turnedOneWay);
            rig.put(0.4);
            rig.midi->learn(kFader, 5);
            for (int i = 0; i < 20; ++i)
                rig.send(cc(7, value));
            QVERIFY(rig.saved.mappings.empty());
            QCOMPARE(oneWay.size(), 1);
            QCOMPARE(oneWay[0][0].toInt(), 5);

            const int other = value == 1 ? 65 : value == 127 ? 1 : 128 - value; // one of each mode
            rig.send(cc(7, other));
            QCOMPARE(rig.saved.mappings.size(), 1u);
            rig.now += 2000;
            double before = rig.at();
            for (int turned : { value, other }) {
                const bool up = turned == 1 || (turned == 65 && value != 1);
                rig.send(cc(7, turned));
                QCOMPARE(rig.at() > before, up);
                QVERIFY(rig.at() != before);
                before = rig.at();
            }
        }
    }

    void parameterNumbersAreNoKnobs()
    {
        for (int start : { 1, 50, 60, 66, 114 }) {
            Rig rig;
            rig.put(0.4);
            rig.midi->learn(kFader, 1);
            const auto turn = [&](int value) {
                rig.send(cc(99, 1));
                rig.send(cc(98, 5), 0);
                rig.send(cc(6, value), 0);
            };
            for (int i = 0; i < 20 && rig.saved.mappings.empty(); ++i)
                turn(start < 64 ? start + i : start - i);
            QCOMPARE(rig.saved.mappings.size(), 1u);
            QCOMPARE(rig.saved.mappings[0].source.number, 6);
            QCOMPARE(rig.saved.mappings[0].options.encoder, Encoder::Absolute);
        }
        Rig rig;
        rig.midi->learn(kMute, 1);
        rig.send(cc(99, 127));
        rig.send(cc(99, 0));
        QVERIFY(rig.saved.mappings.empty());
    }

    void oneWrongValueWhileTurning()
    {
        Rig rig;
        rig.map(SourceType::Cc, 7, kFader);
        rig.put(20.0 / 127);
        rig.sweep(7, 15, 29);
        rig.send(cc(7, 127));
        QVERIFY(near(rig.at(), 29.0 / 127, 1e-6));
        rig.sweep(7, 30, 40);
        QVERIFY(near(rig.at(), 40.0 / 127, 1e-6));
    }

    void failedSaveIsAProblem()
    {
        Rig rig;
        rig.map(SourceType::Note, 1, kMute);
        rig.canSave = false;
        rig.midi->setFeedback(kBox, true);
        QVERIFY(!rig.midi->problem().isEmpty());
        rig.canSave = true;
        rig.midi->setFeedback(kBox, false);
        rig.midi->setFeedback(kBox, true);
        QVERIFY(rig.midi->problem().isEmpty());
        QVERIFY(rig.saved.silent.empty());
    }

    void damagedFile()
    {
        Rig rig;
        const QString path = rig.dir.filePath("card.midi.json");
        const QByteArray damaged = "{ not JSON";
        QFile bad(path);
        QVERIFY(bad.open(QIODevice::WriteOnly) && bad.write(damaged) > 0);
        bad.close();

        MappingFile file(path);
        QString warning;
        MidiControl midi(*rig.engine, rig.ports, file.load(&warning),
                         [&](const MidiSetup &setup) { return file.save(setup); }, [&] { return rig.now; });
        QVERIFY(!warning.isEmpty());
        midi.setFileProblem(warning);
        midi.start();
        QCOMPARE(midi.problem(), warning);
        QCOMPARE(midi.learn(kFader, 1), MidiMappings::Learn::Started);
        rig.send(cc(7, 100));
        rig.send(cc(7, 101));
        QCOMPARE(midi.setup().mappings.size(), 1u);
        QCOMPARE(midi.problem(), QString());
        QCOMPARE(MappingFile(path).load(&warning), midi.setup());
        QFile kept(path + ".bad");
        QVERIFY(kept.open(QIODevice::ReadOnly));
        QCOMPARE(kept.readAll(), damaged);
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
