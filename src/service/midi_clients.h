// SPDX-License-Identifier: GPL-2.0-or-later
// What Server's clients see and ask of MIDI. Clients go by their origin.
#pragma once

#include "ipc/messages.h"
#include "service/engine.h"
#include "service/midi_mappings.h"

#include <QObject>
#include <QTimer>

#include <functional>
#include <optional>

namespace hdsp {

class MidiClients : public QObject {
    Q_OBJECT
public:
    using Send = std::function<void(int client, const Event &)>;
    using Broadcast = std::function<void(const Event &)>;

    // The first two must outlive this.
    MidiClients(Engine &, MidiMappings &, Send, Broadcast);

    // Nothing if the request is not about MIDI.
    void handle(int client, const Request &);
    void left(int client);
    MidiEvent event() const;
    // Without any MIDI
    static MidiEvent off();

private:
    void learn(int client, const Target &);
    void sendWaiting();
    void onLearnEnded(int client, const LearnResult &);
    // To one whose request changed nothing, because it may show that already
    void refuse(int client, const QString &reason);

    Engine &engine_;
    MidiMappings &mappings_;
    const Send send_;
    const Broadcast broadcast_;
    std::optional<MidiWaitEvent> waiting_; // the latest, not sent yet
    QTimer waitingTimer_; // runs for a while after each that was sent
};

} // namespace hdsp
