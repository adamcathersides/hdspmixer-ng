// SPDX-License-Identifier: GPL-2.0-or-later
#include "service/midi_control.h"

#include <utility>

namespace hdsp {

MidiControl::MidiControl(Engine &engine, MidiPorts &ports, MidiSetup setup,
                         std::function<bool(const MidiSetup &)> save, std::function<qint64()> nowMs)
    : engine_(engine), ports_(ports), setup_(std::move(setup)), save_(std::move(save)),
      nowMs_(std::move(nowMs))
{
}

void MidiControl::start() { }

void MidiControl::setFileProblem(const QString &problem)
{
    fileProblem_ = problem;
}

MidiMappings::Learn MidiControl::learn(const Target &, int)
{
    return Learn::NoSuchControl;
}

void MidiControl::cancelLearn(int) { }

bool MidiControl::edit(const Mapping &)
{
    return false;
}

bool MidiControl::remove(int)
{
    return false;
}

void MidiControl::setFeedback(const QString &, bool) { }

QString MidiControl::problem() const
{
    return fileProblem_;
}

} // namespace hdsp
