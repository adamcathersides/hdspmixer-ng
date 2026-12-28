// SPDX-License-Identifier: GPL-2.0-or-later
// MIDI control of a simulated card, for the tests of it.
#pragma once

#include "card/sim_card.h"
#include "core/control_value.h"
#include "fake_ports.h"
#include "service/control_key.h"
#include "service/midi_control.h"

#include <QCoreApplication>
#include <QTemporaryDir>

#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

namespace hdsp {

inline const QString kBox = QStringLiteral("Knob box: MIDI 1");
inline const ParamId kFader{ Kind::SendLevel, Row::Input, 0, 0 };
inline const ParamId kOther{ Kind::SendLevel, Row::Input, 1, 0 };
inline const ParamId kTalk{ Kind::Talkback };
inline const ParamId kMute{ Kind::Mute, Row::Input, 0 };
inline constexpr double kStep = 1.0 / 127;

inline MidiMessage cc(int number, int value, int channel = 0)
{
    return { MidiMessage::ControlChange, uint8_t(channel), uint8_t(number), uint16_t(value) };
}
inline MidiMessage noteOn(int number, int velocity = 100)
{
    return { MidiMessage::NoteOn, 0, uint8_t(number), uint16_t(velocity) };
}
inline MidiMessage noteOff(int number)
{
    return { MidiMessage::NoteOff, 0, uint8_t(number), 0 };
}

// The service's MIDI on a simulated card, with one device and a clock that the test moves.
struct MidiRig {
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
    explicit MidiRig(bool feedback = false)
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

inline bool near(double a, double b, double by = kStep)
{
    return std::abs(a - b) <= by + 1e-9;
}

} // namespace hdsp
