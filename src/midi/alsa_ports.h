// SPDX-License-Identifier: GPL-2.0-or-later
// MidiPorts by the ALSA sequencer, which has a thread of its own: opening it may
// load a module, and connecting a device may have to wake it.
#pragma once

#include "midi/ports.h"
#include "midi/sequencer.h"

#include <QThread>

#include <functional>
#include <optional>

namespace hdsp {

class PortWorker;

class AlsaPorts : public MidiPorts {
    Q_OBJECT
public:
    // Clients that seen says no to do not exist for us; for tests. Without a
    // sequencer it is tried again after retryMs. The announcer says which ports come
    // and go; only tests have another one than the system's.
    explicit AlsaPorts(QString clientName, std::function<bool(const QString &client)> seen = {},
                       int retryMs = 10'000, std::optional<SeqAddress> announcer = {});
    ~AlsaPorts() override;

    void start() override;
    void setWanted(const QStringList &devices, bool all) override;
    void send(const QString &device, const std::vector<hdsp::MidiMessage> &) override;

private:
    QThread thread_;
    PortWorker *worker_; // lives in the thread, and ends with it
};

} // namespace hdsp
