// SPDX-License-Identifier: GPL-2.0-or-later
// The MIDI mappings as the server shows them to clients and changes them for them.
#pragma once

#include "core/target.h"
#include "midi/mapping.h"
#include "midi/ports.h"

#include <QObject>
#include <QString>

#include <vector>

namespace hdsp {

struct LearnResult {
    enum How { Learned, Cancelled, TimedOut } how;
    Target target;
    int mapping = 0; // its id, if learned
};

class MidiMappings : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;

    enum class Learn { Started, Busy, NoSuchControl };
    // learner is the client's origin. Only what was started ends with learnEnded.
    virtual Learn learn(const Target &, int learner) = 0;
    virtual void cancelLearn(int learner) = 0; // nothing if it does not learn
    // Replaces the mapping that has this id: source, target and options. False, and
    // ignored, if there is none.
    virtual bool edit(const Mapping &) = 0;
    virtual bool remove(int id) = 0; // false: no such mapping
    virtual void setFeedback(const QString &device, bool on) = 0;
    virtual const MidiSetup &setup() const = 0;
    virtual std::vector<MidiDevice> devices() const = 0;
    virtual QString problem() const = 0; // of MIDI or of the file; empty if none

signals:
    void changed(); // setup, devices or problem
    void learnEnded(int learner, const hdsp::LearnResult &);
    // An endless knob is learned once it is turned the other way, too. At most once
    // while something is learned.
    void turnedOneWay(int learner, const hdsp::Target &);
    void waiting(const hdsp::ParamId &, double position); // a knob turns without effect
};

} // namespace hdsp
