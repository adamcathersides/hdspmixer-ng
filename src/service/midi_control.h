// SPDX-License-Identifier: GPL-2.0-or-later
// Lets MIDI devices move the mixer's controls, and learns which moves what.
#pragma once

#include "midi/mapping.h"
#include "midi/ports.h"
#include "service/engine.h"
#include "service/midi_mappings.h"

#include <functional>

namespace hdsp {

class MidiControl : public MidiMappings {
    Q_OBJECT
public:
    // The engine and the ports must outlive this. save is called at once after every
    // change; false shows as a problem. The clock is that of MidiInput::atMs.
    MidiControl(Engine &, MidiPorts &, MidiSetup, std::function<bool(const MidiSetup &)> save,
                std::function<qint64()> nowMs = steadyMs);

    void start();
    void setFileProblem(const QString &);

    Learn learn(const Target &, int learner) override;
    void cancelLearn(int learner) override;
    bool edit(const Mapping &) override;
    bool remove(int id) override;
    void setFeedback(const QString &device, bool on) override;
    const MidiSetup &setup() const override { return setup_; }
    std::vector<MidiDevice> devices() const override { return devices_; }
    QString problem() const override;

private:
    Engine &engine_;
    MidiPorts &ports_;
    MidiSetup setup_;
    const std::function<bool(const MidiSetup &)> save_;
    const std::function<qint64()> nowMs_;
    std::vector<MidiDevice> devices_;
    QString fileProblem_;
};

} // namespace hdsp
