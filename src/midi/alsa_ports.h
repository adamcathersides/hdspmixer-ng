// SPDX-License-Identifier: GPL-2.0-or-later
// MidiPorts by the ALSA sequencer, which has a thread of its own.
#pragma once

#include "midi/ports.h"

#include <functional>

namespace hdsp {

class AlsaPorts : public MidiPorts {
    Q_OBJECT
public:
    // Clients that seen says no to do not exist for us; for tests. Without a
    // sequencer it is tried again after retryMs.
    explicit AlsaPorts(QString clientName, std::function<bool(const QString &client)> seen = {},
                       int retryMs = 10'000);
    ~AlsaPorts() override;

    void start() override;
    void setWanted(const QStringList &devices, bool all) override;
    void send(const QString &device, const std::vector<hdsp::MidiMessage> &) override;

private:
    const QString clientName_;
    const std::function<bool(const QString &client)> seen_;
    const int retryMs_;
};

} // namespace hdsp
