// SPDX-License-Identifier: GPL-2.0-or-later
// Lets MIDI devices move the mixer's controls, and learns which moves what.
#pragma once

#include "core/takeover.h"
#include "midi/learn.h"
#include "midi/mapping.h"
#include "midi/ports.h"
#include "service/engine.h"
#include "service/midi_feedback.h"
#include "service/midi_mappings.h"

#include <QTimer>

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <utility>
#include <vector>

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
    // Only for tests with another clock, see MidiFeedback::tick.
    void tickFeedback() { feedback_.tick(); }

    Learn learn(const Target &, int learner) override;
    void cancelLearn(int learner) override;
    bool edit(const Mapping &) override;
    bool remove(int id) override;
    void setFeedback(const QString &device, bool on) override;
    const MidiSetup &setup() const override { return setup_; }
    std::vector<MidiDevice> devices() const override { return devices_; }
    QString problem() const override;

private:
    enum class Hearing {
        All,
        Quiet, // nothing may happen but a release
        Echo,  // the device returns what it was sent: it tells where a knob is at most
    };
    // A mapping whose control the present layout has
    struct Binding {
        int mapping;
        Target target;
        MappingOptions options;
        Takeover takeover;
        std::optional<double> knob = {}; // where it was, if it knows its position
        qint64 edit = 0;  // the gesture that moved it last
        double left = 0.0; // and the value that the mixer had then
    };
    struct Source {
        std::vector<Binding> bindings;
        qint64 edit = 0; // of the present gesture
        qint64 movedMs = 0;
        std::optional<bool> down; // a control change that is a button
        // The halves of a 14-bit control change
        std::optional<int> upper, lower;
        int upperBefore = 0;
        std::optional<int> waitsAt; // the port, while the lower half is still to come
        qint64 upperMs = 0;         // when the upper one came
        Hearing upperHeard{};
        void forget()
        {
            down.reset();
            upper.reset();
            lower.reset();
            waitsAt.reset();
        }
    };
    struct Port {
        QString device;
        qint64 sinceMs;
    };
    struct Learning {
        int learner;
        Target asked;
        QString key;
        SourceFinder finder;
        qint64 untilMs;
    };

    void onReceived(const std::vector<MidiInput> &);
    void onDevices(const std::vector<MidiDevice> &);
    void onGone(int port);
    void onLostMessages();
    void onReset();

    bool isQuiet(int port, const QString &device, qint64 atMs);
    void handle(const MidiInput &, Hearing);
    void turn(const MidiSource &, Source &, int value, int steps, qint64 atMs, Hearing);
    void hearUpper(const MidiSource &, Source &, const MidiInput &, Hearing);
    void turnByUpper(const MidiSource &, Source &, Hearing);
    void press(Source &, int port, Hearing);
    void perform(const Action &);
    void release(const Source &);
    // The same for those switches of a button that the present layout lacks
    void hearWithoutControl(const MidiSource &, bool down, int port, Hearing);
    void switchOffLetGo(); // those of letGo_ that the layout has again
    bool isBound(int mapping) const;
    void forgetHold(int mapping);
    void setAll(const std::vector<std::pair<ParamId, double>> &); // as one step for undo
    bool isHeldOn(const Target &) const;
    void endTalk(); // of all buttons
    void letGo(int mapping);
    void endTalkOf(Source &); // although this may be no release

    bool mayPress(const ParamId &) const;
    void finishLearning(const Learned &);
    void endLearning(LearnResult::How, int mapping = 0);
    void connectDevices();
    void bind();        // sources_ from setup_ and the layout
    void setupChanged(); // binds, saves and tells

    Engine &engine_;
    MidiPorts &ports_;
    MidiSetup setup_;
    const std::function<bool(const MidiSetup &)> save_;
    const std::function<qint64()> nowMs_;
    MidiFeedback feedback_;
    std::vector<MidiDevice> devices_;
    QString portsProblem_, saveProblem_, fileProblem_;

    std::map<MidiSource, Source> sources_;
    std::map<int, Port> known_;
    std::map<int, int> talking_; // the port of each mapping that holds talkback
    std::map<int, int> holding_; // and of each that holds another switch on
    // Mappings that held a switch on, and were let go while the layout lacked it
    std::set<int> letGo_;
    std::unique_ptr<Learning> learning_;
    QTimer learnTimer_, lowerTimer_;
    qint64 lastEdit_ = 0;
};

} // namespace hdsp
