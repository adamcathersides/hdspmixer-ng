// SPDX-License-Identifier: GPL-2.0-or-later
// MIDI devices by name, whatever is behind them. Nothing here blocks the caller.
#pragma once

#include "midi/message.h"

#include <QObject>
#include <QString>
#include <QStringList>

#include <vector>

namespace hdsp {

struct MidiDevice {
    int port; // unique among those that are there
    QString name;
    bool input, output; // whether it sends, and whether it listens
    bool operator==(const MidiDevice &) const = default;
};
struct MidiInput {
    int port;
    QString device;
    MidiMessage message;
    qint64 atMs; // see steadyMs
};

// The clock of MidiInput::atMs. It never goes back.
qint64 steadyMs();

class MidiPorts : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;

    virtual void start() = 0;
    // Connects to the inputs of these devices whenever they are there; all: to every input.
    virtual void setWanted(const QStringList &devices, bool all) = 0;
    virtual void send(const QString &device, const std::vector<hdsp::MidiMessage> &) = 0;

signals:
    void received(const std::vector<hdsp::MidiInput> &);
    void devicesChanged(const std::vector<hdsp::MidiDevice> &);
    void gone(int port); // removed or disconnected; after the last that came from it
    void lostMessages();
    void problemChanged(const QString &); // empty: MIDI works
};

} // namespace hdsp
