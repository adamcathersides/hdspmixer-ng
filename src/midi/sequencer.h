// SPDX-License-Identifier: GPL-2.0-or-later
// What PortWorker needs of the ALSA sequencer, so that it can be tested without one.
#pragma once

#include "midi/message.h"

#include <QString>

#include <compare>
#include <vector>

namespace hdsp {

struct SeqAddress {
    int client, port;
    auto operator<=>(const SeqAddress &) const = default;
};
struct SeqPort {
    SeqAddress address;
    QString clientName, portName;
    bool input, output; // whether we may connect it to us, and us to it
};
struct SeqEvent {
    enum Kind {
        Message,
        PortsChanged, // new or renamed
        PortExit,
        ClientExit, // of all ports of from.client
        Subscribed, // from is connected to to; both may be of others
        Unsubscribed,
        Other,
    } kind = Other;
    SeqAddress from{}, to{};
    MidiMessage message{};
};

class Sequencer {
public:
    enum class Read { Got, Empty, Lost, Failed }; // Lost: events, because we were too slow
    enum class Sent { Ok, Full, Failed };

    virtual ~Sequencer() = default;
    virtual QString open() = 0; // empty, or why there is no MIDI
    virtual void close() = 0;
    virtual int fd() const = 0; // readable when there are events; -1 for none
    virtual SeqAddress self() const = 0;
    virtual std::vector<SeqPort> ports() = 0; // of everybody
    virtual Read read(SeqEvent &) = 0;        // does not wait
    virtual bool connect(SeqAddress from, SeqAddress to) = 0; // true if they are already
    virtual void disconnect(SeqAddress from, SeqAddress to) = 0;
    virtual bool isConnected(SeqAddress from, SeqAddress to) = 0;
    virtual Sent send(SeqAddress to, const MidiMessage &) = 0; // does not wait
};

} // namespace hdsp
