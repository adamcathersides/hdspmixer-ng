// SPDX-License-Identifier: GPL-2.0-or-later
// MIDI while everything else happens at random: no level may jump, and Talk may not stay on.
// tst_midi_control has the same for other sources; here are the control room, and devices
// that return what they get.
#include "midi_rig.h"

#include <QtTest>

#include <cmath>
#include <random>
#include <utility>

using namespace hdsp;

namespace {

constexpr double kMostAtOnce = 0.13; // steps of a knob are up to 8/127; a group may scale them

struct Random {
    std::mt19937 engine;
    int operator()(int n) { return int(engine() % unsigned(n)); } // 0 to n - 1
};

// A device that returns everything it is sent after some time, or never.
struct Loop {
    MidiRig rig{ true };
    int afterMs = -1;
    std::vector<std::pair<qint64, MidiMessage>> returning;
    int sent = 0;

    void take()
    {
        for (const auto &[device, message] : std::exchange(rig.ports.sent, {})) {
            ++sent;
            if (afterMs >= 0)
                returning.push_back({ rig.now + afterMs, message });
        }
    }
    void run(int ms)
    {
        for (int i = 0; i < ms; ++i) {
            ++rig.now;
            while (true) {
                const auto due = std::find_if(returning.begin(), returning.end(),
                                              [&](const auto &entry) { return entry.first <= rig.now; });
                if (due == returning.end())
                    break;
                MidiMessage message = due->second;
                returning.erase(due);
                if (message.type == MidiMessage::NoteOn && message.value == 0)
                    message = noteOff(message.number);
                hand({ message });
            }
            rig.midi->tickFeedback();
            take();
        }
    }
    void hand(const std::vector<MidiMessage> &messages)
    {
        rig.ports.play(rig.box, messages, rig.now);
        take();
    }
    void replug()
    {
        rig.ports.unplug(rig.box);
        returning.clear();
        take();
        run(5);
        rig.box = rig.ports.plug(kBox);
        take();
    }
};

template<size_t N> std::array<double, N> positions(MidiRig &rig, const ParamId (&ids)[N])
{
    std::array<double, N> all;
    for (size_t i = 0; i < N; ++i)
        all[i] = rig.at(ids[i]);
    return all;
}

// The first that differs by more than this, or nothing
template<size_t N> QString moved(MidiRig &rig, const ParamId (&ids)[N], const std::array<double, N> &before, double most)
{
    for (size_t i = 0; i < N; ++i)
        if (const double now = rig.at(ids[i]); std::abs(now - before[i]) > most)
            return QStringLiteral("%1 from %2 to %3").arg(QString::fromStdString(toPath(ids[i]))).arg(before[i]).arg(now);
    return {};
}

} // namespace

class TestMidiRandom : public QObject {
    Q_OBJECT
private slots:
    void controlRoom_data()
    {
        QTest::addColumn<int>("seed");
        for (int seed = 0; seed < 400; ++seed)
            QTest::addRow("%d", seed) << seed;
    }
    void controlRoom()
    {
        QFETCH(int, seed);
        Random random{ std::mt19937(unsigned(seed + 7000)) };
        MidiRig rig(true);
        rig.withTalk();
        rig.engine->setRole(1, Role::SpeakerB);
        const ParamId ids[] = { { Kind::OutputLevel, Row::Output, 0 }, { Kind::OutputLevel, Row::Output, 2 },
                                { Kind::OutputLevel, Row::Output, 4 }, { Kind::DimLevel }, kFader, kOther };
        const ParamId knobs[] = { ids[0], ids[1], ids[3], ids[4], ids[5] };
        for (int i = 0; i < 5; ++i)
            rig.map(SourceType::Cc, 7 + i, knobs[i]);
        rig.map(SourceType::Cc, 12, ids[0], { .encoder = Encoder::TwosComplement });
        const ParamId buttons[] = { { Kind::Dim }, { Kind::SpeakerB }, { Kind::Mono }, kTalk,
                                    { Kind::Link, Row::Input, 0 }, { Kind::Link, Row::Output, 0 } };
        for (int i = 0; i < 6; ++i)
            rig.map(SourceType::Note, i, buttons[i]);
        if (seed % 2)
            for (int ch : { 0, 4 })
                rig.engine->setGroupMember(GroupKind::Fader, 1, Row::Output, ch, true);

        int at[] = { 30, 60, 90, 50, 70 };
        for (int step = 0; step < 1500; ++step) {
            const auto before = positions(rig, ids);
            const int what = random(20), gapMs = random(4) ? random(40) : random(3000);
            if (what < 10) {
                const int knob = random(5);
                at[knob] = std::clamp(at[knob] + random(17) - 8, 0, 127);
                rig.send(cc(7 + knob, at[knob]), gapMs);
            } else if (what < 12) {
                rig.send(cc(12, random(2) ? 1 + random(8) : 127 - random(8)), gapMs);
            } else if (what < 15) {
                const int button = random(6);
                rig.send(random(3) ? noteOn(button) : noteOff(button), gapMs);
            } else if (what == 15) {
                const ParamId &id = ids[random(6)];
                rig.put(random(101) / 100.0, id);
            } else if (what == 16) {
                rig.engine->undo();
            } else if (what == 17) {
                rig.card.setPresent(false);
                rig.settle();
                rig.send(cc(7, random(128)));
                rig.card.setPresent(true);
                rig.settle();
            } else if (what == 18) {
                rig.ports.unplug(rig.box);
                QVERIFY(!rig.is(kTalk));
                rig.now += random(900);
                rig.box = rig.ports.plug(kBox);
            } else {
                rig.engine->recallSnapshot(0);
                rig.engine->storeSnapshot(0);
            }
            if (what < 12)
                if (const QString jump = moved(rig, ids, before, kMostAtOnce); !jump.isEmpty())
                    QFAIL(qPrintable(QStringLiteral("Step %1: %2").arg(step).arg(jump)));
        }
        rig.send(noteOff(3));
        QVERIFY(!rig.is(kTalk));
    }

    void deviceReturnsEverything_data()
    {
        QTest::addColumn<int>("seed");
        QTest::addColumn<int>("afterMs"); // -1: never
        QTest::addColumn<bool>("jump");
        for (int afterMs : { -1, 1, 15, 200 })
            for (bool jump : { false, true })
                for (int seed = 0; seed < 40; ++seed)
                    QTest::addRow("%d ms%s, %d", afterMs, jump ? ", jump" : "", seed) << seed << afterMs << jump;
    }
    void deviceReturnsEverything()
    {
        QFETCH(int, seed);
        QFETCH(int, afterMs);
        QFETCH(bool, jump);
        Random random{ std::mt19937(unsigned(seed * 31 + afterMs + 5)) };
        Loop loop;
        MidiRig &rig = loop.rig;
        rig.withTalk();
        const ParamId out{ Kind::OutputLevel, Row::Output, 0 }, pan{ Kind::SendPan, Row::Input, 0, 0 };
        const ParamId ids[] = { kFader, kOther, out, pan };
        const MappingOptions options{ .pickup = jump ? Pickup::Jump : Pickup::Soft };
        const MappingOptions follow{ .button = ButtonMode::Follow };
        rig.map(SourceType::Cc, 7, kFader, options);
        rig.map(SourceType::Cc14, 9, kOther, options);
        rig.map(SourceType::PitchBend, 0, out, options);
        rig.map(SourceType::Cc, 10, pan, options);
        rig.map(SourceType::Cc, 12, out, { .encoder = Encoder::TwosComplement });
        rig.map(SourceType::Note, 1, kTalk);
        rig.map(SourceType::Cc, 64, kTalk);
        rig.map(SourceType::Note, 2, ParamId{ Kind::Dim }, follow);
        rig.map(SourceType::Note, 3, kMute, follow);
        rig.map(SourceType::Cc, 65, ParamId{ Kind::Mono });
        rig.map(SourceType::Note, 4, Action{ Action::Undo });
        if (seed % 3 == 0)
            for (int ch : { 0, 1 })
                rig.engine->setGroupMember(GroupKind::Fader, 0, Row::Input, ch, true);
        loop.afterMs = afterMs;
        loop.replug();
        loop.run(1200);

        double knobs[] = { .2, .5, .7, .4 };
        const auto turn = [&](int knob) {
            const int coarse = int(knobs[knob] * 127), fine = int(knobs[knob] * 16383);
            switch (knob) {
            case 0: return loop.hand({ cc(7, coarse) });
            case 1: return loop.hand({ cc(9, fine >> 7), cc(41, fine & 127) });
            case 2: return loop.hand({ { MidiMessage::PitchBend, 0, 0, uint16_t(fine) } });
            default: return loop.hand({ cc(10, coarse) });
            }
        };
        bool held[5] = {}, windowTalks = false;
        const auto press = [&](int button, bool down) {
            held[button] = down;
            switch (button) {
            case 0: return loop.hand({ down ? noteOn(1, 127) : noteOff(1) });
            case 1: return loop.hand({ cc(64, down ? 127 : 0) });
            case 2: return loop.hand({ down ? noteOn(2, 100) : noteOff(2) });
            case 3: return loop.hand({ down ? noteOn(3, 127) : noteOff(3) });
            default: return loop.hand({ cc(65, down ? 127 : 0) });
            }
        };
        for (int step = 0; step < 500; ++step) {
            const int what = random(20);
            const auto before = positions(rig, ids);
            if (what < 9) {
                const int knob = random(4);
                knobs[knob] = std::clamp(knobs[knob] + (random(17) - 8) / 127.0, 0.0, 1.0);
                turn(knob);
                if (const QString jumped = moved(rig, ids, before, kMostAtOnce); !jump && !jumped.isEmpty())
                    QFAIL(qPrintable(QStringLiteral("Step %1, knob %2: %3").arg(step).arg(knob).arg(jumped)));
            } else if (what == 9) {
                loop.hand({ cc(12, random(2) ? 1 + random(3) : 127 - random(3)) });
            } else if (what < 13) { // a fader dragged in the window
                const ParamId id = ids[random(4)];
                const double from = rig.at(id), to = random(101) / 100.0;
                for (int n = 0; n < 10; ++n) {
                    rig.engine->set(id, valueAt(id, from + (to - from) * n / 9), 1, step + 1);
                    loop.take();
                    loop.run(7);
                }
            } else if (what < 16) {
                const int button = random(5);
                press(button, !held[button]);
            } else if (what == 16) {
                windowTalks = !windowTalks;
                windowTalks ? rig.engine->holdTalk(5) : rig.engine->releaseTalk(5);
                loop.take();
            } else if (what == 17) {
                const Kind kind = random(2) ? Kind::Dim : Kind::Mono;
                rig.engine->set({ kind }, random(2), 1);
                loop.take();
            } else if (what == 18) {
                rig.engine->undo();
                loop.take();
            } else if (random(4) == 0) {
                loop.replug();
                std::fill(std::begin(held), std::end(held), false);
            }

            // Nobody does anything now.
            const auto left = positions(rig, ids);
            const bool canUndo = rig.engine->canUndo();
            loop.run(random(4) ? random(60) : random(900));
            if (const QString drifted = moved(rig, ids, left, 0.0); !drifted.isEmpty())
                QFAIL(qPrintable(QStringLiteral("Idle after step %1: %2").arg(step).arg(drifted)));
            QCOMPARE(rig.engine->canUndo(), canUndo);
        }
        for (int button = 0; button < 5; ++button)
            if (held[button])
                press(button, false);
        if (windowTalks)
            rig.engine->releaseTalk(5);
        loop.take();
        loop.run(1500);
        QVERIFY(!rig.is(kTalk));
        const int sent = loop.sent;
        loop.run(2000);
        QCOMPARE(loop.sent, sent); // quiet
    }
};

QTEST_GUILESS_MAIN(TestMidiRandom)
#include "tst_midi_random.moc"
