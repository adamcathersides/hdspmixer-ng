// SPDX-License-Identifier: GPL-2.0-or-later
// Tells controllers what their controls stand at, for motor faders, rings of lights
// and lit buttons: each knob and button gets its value in its own type of message.
#pragma once

#include "midi/mapping.h"
#include "midi/ports.h"
#include "service/engine.h"

#include <QObject>
#include <QTimer>

#include <functional>
#include <map>
#include <optional>
#include <set>
#include <vector>

namespace hdsp {

// MidiControl has one of these. A source with several targets shows the first control
// that the layout has. Actions have no value to show.
class MidiFeedback : public QObject {
    Q_OBJECT
public:
    // The engine and the ports must outlive this. The clock is that of MidiInput::atMs.
    MidiFeedback(const Engine &, MidiPorts &, std::function<qint64()> nowMs = steadyMs);

    // To be called after every change of either. A device that is new here gets
    // everything.
    void set(const MidiSetup &, const std::vector<MidiDevice> &);

    // To be called with every message, before it changes the mixer. True if a device only
    // returns what it was sent: of a knob that tells where it is, and nothing may
    // follow it; of a button it means nothing at all. The release of a button that
    // somebody has pressed never counts as that.
    bool isEcho(const MidiInput &);

    // Sends what is due. It does that by itself; only tests with another clock call it.
    void tick();

    static constexpr int kIntervalMs = 20;
    static constexpr int kRestMs = 300;  // a knob that moves is left alone for so long
    static constexpr int kEchoMs = 500;  // the latest that a device returns something
    static constexpr int kAtOnce = 16;   // messages to a device; MIDI cables are slow

private:
    struct Sent {
        MidiMessage message;
        qint64 atMs;
    };
    struct Source {
        ParamId id;
        bool button = false;
        bool endless = false;
        bool due = true;
        std::optional<int> sent;  // the last value
        std::optional<int> shown; // what the device shows now, as far as we know
        bool heardIt = false;     // shown is what it has sent, not we
        std::optional<int> upper, lower; // heard, of 14 bits
        bool pressed = false;
        std::optional<qint64> movedMs, sentMs;
        std::vector<Sent> recent;
    };
    struct Device {
        std::set<int> ports;
        std::optional<qint64> firstSentMs;
        std::optional<bool> echoes; // not known yet at first
    };
    using Sources = std::map<MidiSource, Source>;

    void bind();
    void onChanged(const std::vector<Change> &);
    bool hear(const MidiSource &, Source &, const MidiInput &);
    int valueOf(const MidiSource &, const Source &) const;

    const Engine &engine_;
    MidiPorts &ports_;
    const std::function<qint64()> nowMs_;
    QTimer timer_;
    std::optional<qint64> tickedMs_;
    MidiSetup setup_;
    std::map<QString, Device> devices_; // those that listen
    Sources sources_;
    std::map<ParamId, std::vector<Source *>> byControl_;
};

} // namespace hdsp
