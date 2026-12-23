// SPDX-License-Identifier: GPL-2.0-or-later
// MIDI mappings without MIDI: the test says what is learned.
#pragma once

#include "service/control_key.h"
#include "service/engine.h"
#include "service/midi_mappings.h"

#include <algorithm>
#include <optional>
#include <utility>

namespace hdsp {

struct FakeMappings : MidiMappings {
    Engine &engine;
    MidiSetup now;
    std::vector<MidiDevice> connected;
    QString trouble;
    std::optional<std::pair<Target, int>> learning; // and who does
    int lastId = 0;

    explicit FakeMappings(Engine &mixer) : engine(mixer)
    {
        connect(&engine, &Engine::reset, this, [this] { end(LearnResult::Cancelled); });
    }

    Learn learn(const Target &target, int learner) override
    {
        if (controlKey(engine.mixer().layout(), target).isEmpty())
            return Learn::NoSuchControl;
        if (learning && learning->second != learner)
            return Learn::Busy;
        end(LearnResult::Cancelled);
        learning = { target, learner };
        return Learn::Started;
    }
    void cancelLearn(int learner) override
    {
        if (learning && learning->second == learner)
            end(LearnResult::Cancelled);
    }
    bool edit(const Mapping &mapping) override
    {
        const auto it = find(mapping.id);
        if (it == now.mappings.end())
            return false;
        *it = mapping;
        emit changed();
        return true;
    }
    bool remove(int id) override
    {
        const auto it = find(id);
        if (it == now.mappings.end())
            return false;
        now.mappings.erase(it);
        emit changed();
        return true;
    }
    void setFeedback(const QString &device, bool on) override
    {
        if (on)
            now.silent.erase(device);
        else
            now.silent.insert(device);
        emit changed();
    }
    const MidiSetup &setup() const override { return now; }
    std::vector<MidiDevice> devices() const override { return connected; }
    QString problem() const override { return trouble; }

    // Somebody moves it. Returns the mapping's id.
    int move(const MidiSource &source, MappingOptions options = {})
    {
        if (!learning)
            return 0;
        now.mappings.push_back({ ++lastId, source,
                                 controlKey(engine.mixer().layout(), learning->first), options });
        emit changed();
        end(LearnResult::Learned, lastId);
        return lastId;
    }
    void end(LearnResult::How how, int id = 0)
    {
        if (const auto ended = std::exchange(learning, std::nullopt))
            emit learnEnded(ended->second, { how, ended->first, id });
    }

private:
    std::vector<Mapping>::iterator find(int id)
    {
        return std::find_if(now.mappings.begin(), now.mappings.end(),
                            [&](const Mapping &mapping) { return mapping.id == id; });
    }
};

} // namespace hdsp
