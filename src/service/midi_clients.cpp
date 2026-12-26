// SPDX-License-Identifier: GPL-2.0-or-later
#include "service/midi_clients.h"

#include "service/control_key.h"

#include <map>
#include <utility>

namespace hdsp {
namespace {

constexpr int kWaitingMs = 16; // about once for each picture on the screen, as a fader moves

} // namespace

MidiClients::MidiClients(Engine &engine, MidiMappings &mappings, Send send, Broadcast broadcast)
    : engine_(engine), mappings_(mappings), send_(std::move(send)), broadcast_(std::move(broadcast))
{
    connect(&mappings_, &MidiMappings::changed, this, [this] { broadcast_(event()); });
    connect(&mappings_, &MidiMappings::learnEnded, this, &MidiClients::onLearnEnded);
    connect(&mappings_, &MidiMappings::turnedOneWay, this, [this](int client, const Target &target) {
        send_(client, MidiLearnEvent{ target, MidiLearnEvent::Learning, 0, true });
    });
    connect(&mappings_, &MidiMappings::waiting, this, [this](const ParamId &id, double position) {
        waiting_ = MidiWaitEvent{ id, position };
        if (!waitingTimer_.isActive())
            sendWaiting();
    });
    waitingTimer_.setSingleShot(true);
    waitingTimer_.setInterval(kWaitingMs);
    waitingTimer_.setTimerType(Qt::PreciseTimer);
    connect(&waitingTimer_, &QTimer::timeout, this, &MidiClients::sendWaiting);
}

void MidiClients::sendWaiting()
{
    if (const auto event = std::exchange(waiting_, std::nullopt)) {
        broadcast_(*event);
        waitingTimer_.start();
    }
}

MidiEvent MidiClients::off()
{
    return { QStringLiteral("MIDI is switched off."), {}, {} };
}

void MidiClients::handle(int client, const Request &request)
{
    if (const auto *learned = std::get_if<MidiLearn>(&request)) {
        learn(client, learned->target);
    } else if (std::holds_alternative<MidiCancel>(request)) {
        mappings_.cancelLearn(client);
    } else if (const auto *edit = std::get_if<MidiEdit>(&request)) {
        if (!mappings_.edit(edit->mapping))
            refuse(client, QStringLiteral("There is no such MIDI mapping."));
    } else if (const auto *removed = std::get_if<MidiRemove>(&request)) {
        if (!mappings_.remove(removed->id))
            refuse(client, QStringLiteral("There is no such MIDI mapping."));
    } else if (const auto *feedback = std::get_if<MidiFeedbackSwitch>(&request)) {
        mappings_.setFeedback(feedback->device, feedback->on);
    }
}

void MidiClients::left(int client)
{
    mappings_.cancelLearn(client);
}

void MidiClients::learn(int client, const Target &target)
{
    switch (mappings_.learn(target, client)) {
    case MidiMappings::Learn::Started:
        send_(client, MidiLearnEvent{ target, MidiLearnEvent::Learning });
        break;
    case MidiMappings::Learn::Busy:
        send_(client, MidiLearnEvent{ target, MidiLearnEvent::Busy });
        break;
    case MidiMappings::Learn::NoSuchControl:
        send_(client, Error{ QStringLiteral("There is no control %1.")
                                 .arg(QString::fromStdString(toPath(target))) });
        break;
    }
}

void MidiClients::onLearnEnded(int client, const LearnResult &result)
{
    MidiLearnEvent::How how = MidiLearnEvent::Cancelled;
    switch (result.how) {
    case LearnResult::Learned: how = MidiLearnEvent::Learned; break;
    case LearnResult::Cancelled: break;
    case LearnResult::TimedOut: how = MidiLearnEvent::TimedOut; break;
    }
    send_(client, MidiLearnEvent{ result.target, how, result.mapping });
}

void MidiClients::refuse(int client, const QString &reason)
{
    send_(client, Error{ reason });
    send_(client, event());
}

MidiEvent MidiClients::event() const
{
    const MidiSetup &setup = mappings_.setup();
    const Layout &layout = engine_.mixer().layout();
    MidiEvent event{ mappings_.problem(), {}, {} };
    // Two devices of one name count as one.
    std::map<QString, MidiEvent::Device> devices;
    const auto device = [&](const QString &name) -> MidiEvent::Device & {
        return devices.try_emplace(name, MidiEvent::Device{ name }).first->second;
    };
    for (const MidiDevice &there : mappings_.devices()) {
        device(there.name).present = true;
        device(there.name).output |= there.output;
    }
    for (const Mapping &mapping : setup.mappings) {
        device(mapping.source.device);
        event.mappings.push_back({ mapping, controlFor(layout, mapping.target) });
    }
    for (const QString &name : setup.silent)
        device(name).feedback = false;
    for (const auto &[name, entry] : devices)
        event.devices.push_back(entry);
    return event;
}

} // namespace hdsp
