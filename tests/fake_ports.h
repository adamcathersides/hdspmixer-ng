// SPDX-License-Identifier: GPL-2.0-or-later
// MIDI devices that exist only in a test.
#pragma once

#include "midi/ports.h"

#include <algorithm>
#include <utility>
#include <vector>

namespace hdsp {

struct FakePorts : MidiPorts {
    std::vector<MidiDevice> devices;
    QStringList wanted;
    bool wantsAll = false;
    bool started = false;
    std::vector<std::pair<QString, MidiMessage>> sent;

    void start() override { started = true; }
    void setWanted(const QStringList &names, bool all) override
    {
        wanted = names;
        wantsAll = all;
    }
    void send(const QString &device, const std::vector<MidiMessage> &messages) override
    {
        for (const MidiMessage &message : messages)
            sent.emplace_back(device, message);
    }

    // Returns its port.
    int plug(const QString &name, bool input = true, bool output = true)
    {
        devices.push_back({ ++lastPort_, name, input, output });
        emit devicesChanged(devices);
        return lastPort_;
    }
    void unplug(int port)
    {
        std::erase_if(devices, [&](const MidiDevice &device) { return device.port == port; });
        emit gone(port);
        emit devicesChanged(devices);
    }
    // As if the device had sent these at once.
    void play(int port, const std::vector<MidiMessage> &messages, qint64 atMs)
    {
        const auto device = std::find_if(devices.begin(), devices.end(),
                                         [&](const MidiDevice &d) { return d.port == port; });
        if (device == devices.end())
            return;
        std::vector<MidiInput> inputs;
        for (const MidiMessage &message : messages)
            inputs.push_back({ port, device->name, message, atMs });
        emit received(inputs);
    }

private:
    int lastPort_ = 0;
};

} // namespace hdsp
