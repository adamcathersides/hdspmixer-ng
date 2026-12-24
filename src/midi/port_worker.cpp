// SPDX-License-Identifier: GPL-2.0-or-later
#include "midi/port_worker.h"

#include <algorithm>

namespace hdsp {
namespace {

constexpr int kEventsAtOnce = 256;
constexpr int kSendAgainMs = 20;

} // namespace

QString deviceName(const QString &client, const QString &port)
{
    return port.startsWith(client) ? port : client + QLatin1String(": ") + port;
}

PortWorker::PortWorker(std::unique_ptr<Sequencer> sequencer, QString clientName,
                       std::function<bool(const QString &)> seen, int retryMs)
    : sequencer_(std::move(sequencer)), clientName_(std::move(clientName)), seen_(std::move(seen)),
      retryTimer_(this), sendTimer_(this), windowTimer_(this)
{
    retryTimer_.setSingleShot(true);
    retryTimer_.setInterval(retryMs);
    QObject::connect(&retryTimer_, &QTimer::timeout, this, &PortWorker::retry);
    sendTimer_.setSingleShot(true);
    sendTimer_.setInterval(kSendAgainMs);
    QObject::connect(&sendTimer_, &QTimer::timeout, this, &PortWorker::sendPending);
    windowTimer_.setSingleShot(true);
    windowTimer_.setTimerType(Qt::PreciseTimer);
    windowTimer_.setInterval(kWindowMs);
    QObject::connect(&windowTimer_, &QTimer::timeout, this, [this] { deliver(false); });
}

PortWorker::~PortWorker()
{
    notifier_.reset(); // before what it looks at
    if (open_)
        sequencer_->close();
}

PortWorker::SourceKey PortWorker::keyOf(const MidiMessage &message)
{
    const auto type = message.type == MidiMessage::NoteOff ? MidiMessage::NoteOn : message.type;
    return { type, message.channel, message.number };
}

void PortWorker::start()
{
    if (!open_)
        open();
}

void PortWorker::retry()
{
    if (open_)
        scan();
    else
        open();
}

void PortWorker::open()
{
    if (const QString problem = sequencer_->open(); !problem.isEmpty()) {
        setProblem(problem);
        retryTimer_.start();
        return;
    }
    open_ = true;
    if (sequencer_->fd() >= 0) {
        notifier_ = std::make_unique<QSocketNotifier>(sequencer_->fd(), QSocketNotifier::Read);
        QObject::connect(notifier_.get(), &QSocketNotifier::activated, this, &PortWorker::read);
    }
    setProblem({});
    scan();
}

void PortWorker::fail(const QString &problem)
{
    if (notifier_) {
        notifier_->setEnabled(false);
        notifier_.release()->deleteLater(); // it may be what has called us
    }
    sequencer_->close();
    open_ = false;
    while (!devices_.empty())
        remove(devices_.begin());
    publish();
    setProblem(problem);
    retryTimer_.start();
}

void PortWorker::setProblem(const QString &problem)
{
    if (problem == problem_)
        return;
    problem_ = problem;
    emit problemChanged(problem);
}

void PortWorker::setWanted(const QStringList &devices, bool all)
{
    wanted_ = QSet<QString>(devices.begin(), devices.end());
    wantsAll_ = all;
    updateConnections();
}

// --- Devices

void PortWorker::scan()
{
    std::map<SeqAddress, SeqPort> present;
    for (SeqPort &port : sequencer_->ports()) {
        if (port.address.client == 0 || port.address.client == sequencer_->self().client
            || port.clientName == clientName_ || port.clientName == QLatin1String("Midi Through")
            || (seen_ && !seen_(port.clientName)))
            continue;
        const SeqAddress address = port.address;
        present.emplace(address, std::move(port));
    }
    for (auto it = devices_.begin(); it != devices_.end();)
        it = present.contains(it->first) ? std::next(it) : remove(it);
    for (const auto &[address, port] : present) {
        const QString name = deviceName(port.clientName, port.portName);
        auto it = devices_.find(address);
        if (it == devices_.end()) {
            it = devices_.emplace(address, Device{ ++lastId_, name }).first;
            it->second.connected = sequencer_->isConnected(address, sequencer_->self());
        } else if (it->second.name != name) { // another one for everybody else
            sayGone(it->second);
            it->second.id = ++lastId_;
            it->second.name = name;
            it->second.goneSaid = false;
        }
        it->second.input = port.input;
        it->second.output = port.output;
    }
    publish();
    updateConnections();
}

void PortWorker::checkConnections()
{
    for (auto &[address, device] : devices_) {
        device.closing = false;
        const bool connected = sequencer_->isConnected(address, sequencer_->self());
        if (device.connected && !connected) {
            device.refused = true;
            sayGone(device);
        }
        device.connected = connected;
        device.ours = device.ours && connected;
        if (device.fed && !sequencer_->isConnected(sequencer_->self(), address)) {
            device.fed = false;
            device.feedRefused = true;
        }
    }
}

void PortWorker::publish()
{
    std::vector<MidiDevice> list;
    for (const auto &[address, device] : devices_)
        if (device.input || device.output || device.heard)
            list.push_back({ device.id, device.name, device.input || device.heard, device.output });
    if (list == published_)
        return;
    published_ = list;
    emit devicesChanged(list);
}

PortWorker::Devices::iterator PortWorker::remove(Devices::iterator it)
{
    sayGone(it->second);
    std::erase_if(pending_, [&](const auto &entry) { return entry.first.first == it->first; });
    return devices_.erase(it);
}

void PortWorker::sayGone(Device &device)
{
    if (std::exchange(device.goneSaid, true))
        return;
    deliver(true);
    emit gone(device.id);
}

void PortWorker::updateConnections()
{
    if (!open_)
        return;
    const SeqAddress self = sequencer_->self();
    bool failed = false;
    for (auto &[address, device] : devices_) {
        const bool named = wanted_.contains(device.name);
        const bool wanted = device.input && (wantsAll_ || named);
        if (wanted && !device.connected && !device.refused) {
            device.connected = device.ours = sequencer_->connect(address, self);
            device.goneSaid = false;
            device.closing = device.closing && !device.connected;
            failed = failed || !device.connected;
        } else if (!wanted && device.connected && device.ours) {
            sequencer_->disconnect(address, self);
            device.connected = device.ours = false;
            device.closing = true;
            sayGone(device);
        }
        if (device.fed && !named) {
            sequencer_->disconnect(self, address);
            device.fed = false;
        }
    }
    if (failed)
        retryTimer_.start();
}

void PortWorker::onSubscription(const SeqEvent &event)
{
    // The events may be old, and be about what we have done: look at what is now.
    const SeqAddress self = sequencer_->self();
    if (event.to == self) {
        const auto it = devices_.find(event.from);
        if (it == devices_.end())
            return;
        Device &device = it->second;
        const bool before = device.connected;
        device.connected = sequencer_->isConnected(event.from, self);
        device.ours = device.ours && device.connected;
        if (event.kind == SeqEvent::Subscribed) {
            if (device.connected)
                device.refused = device.goneSaid = false;
        } else if (before) {
            device.refused = !device.connected;
            sayGone(device);
        } else {
            device.closing = false;
        }
    } else if (event.from == self) {
        const auto it = devices_.find(event.to);
        if (it == devices_.end())
            return;
        Device &device = it->second;
        const bool fed = sequencer_->isConnected(self, event.to);
        if (fed)
            device.feedRefused = false;
        else if (device.fed) {
            device.fed = false;
            device.feedRefused = true;
        }
    }
}

// --- From the devices

void PortWorker::read()
{
    if (!open_)
        return;
    const qint64 now = steadyMs();
    bool stale = false, overflowed = false, scanned = false, empty = false;
    for (int i = 0; i < kEventsAtOnce && !empty; ++i) {
        SeqEvent event;
        switch (sequencer_->read(event)) {
        case Sequencer::Read::Got: break;
        case Sequencer::Read::Empty: empty = true; continue;
        case Sequencer::Read::Lost: lost_ = overflowed = true; continue;
        case Sequencer::Read::Failed:
            fail(QStringLiteral("The connection to MIDI was lost."));
            return;
        }
        switch (event.kind) {
        case SeqEvent::Message: onMessage(event, now, scanned); break;
        case SeqEvent::PortsChanged: stale = true; break;
        case SeqEvent::PortExit:
            if (const auto it = devices_.find(event.from); it != devices_.end())
                remove(it);
            stale = true; // another one may have its number by now
            break;
        case SeqEvent::ClientExit:
            for (auto it = devices_.begin(); it != devices_.end();)
                it = it->first.client == event.from.client ? remove(it) : std::next(it);
            stale = true;
            break;
        case SeqEvent::Subscribed:
        case SeqEvent::Unsubscribed: onSubscription(event); break;
        case SeqEvent::Other: break;
        }
    }
    if (overflowed)
        checkConnections();
    if (stale || overflowed)
        scan();
    deliver(false);
    // The rest may be in a buffer already, where nothing tells of it.
    if (!empty && !readsAgain_) {
        readsAgain_ = true;
        QMetaObject::invokeMethod(this, [this] {
            readsAgain_ = false;
            read();
        }, Qt::QueuedConnection);
    }
}

void PortWorker::onMessage(const SeqEvent &event, qint64 now, bool &scanned)
{
    auto it = devices_.find(event.from);
    if (it == devices_.end() && !scanned) {
        scanned = true;
        scan();
        it = devices_.find(event.from);
    }
    if (it == devices_.end() || it->second.closing)
        return;
    Device &device = it->second;
    if (!device.input && !device.heard) {
        device.heard = true;
        publish();
    }
    device.goneSaid = false;
    fresh_.push_back({ device.id, device.name, event.message, now });
}

void PortWorker::deliver(bool evenIfTooMany)
{
    if (const qint64 now = steadyMs(); now - windowMs_ >= kWindowMs) {
        windowMs_ = now;
        inWindow_ = 0;
    }
    const bool flooded = inWindow_ >= kMaxInWindow;
    const bool tooMany = (flooded || onTheWay_ >= kMaxOnTheWay) && !evenIfTooMany;
    if (tooMany || !held_.empty()) {
        for (MidiInput &input : fresh_) {
            const auto [it, isNew] =
                heldAt_.try_emplace({ input.port, keyOf(input.message) }, held_.size());
            if (isNew)
                held_.push_back(std::move(input));
            else
                held_[it->second] = std::move(input);
        }
        fresh_.clear();
    }
    if (tooMany) {
        if (flooded && !windowTimer_.isActive())
            windowTimer_.start();
        return;
    }
    const std::vector<MidiInput> inputs = std::exchange(held_.empty() ? fresh_ : held_, {});
    heldAt_.clear();
    if (!inputs.empty()) {
        ++onTheWay_;
        inWindow_ += int(inputs.size());
        emit received(inputs);
    }
    if (std::exchange(lost_, false))
        emit lostMessages();
}

void PortWorker::taken()
{
    --onTheWay_;
    deliver(false);
}

// --- To the devices

void PortWorker::send(const QString &name, const std::vector<MidiMessage> &messages)
{
    if (!open_)
        return;
    for (auto &[address, device] : devices_) {
        if (device.name != name || !device.output || device.feedRefused)
            continue;
        // A real MIDI output is only open while something is connected to it.
        if (!device.fed)
            device.fed = sequencer_->connect(sequencer_->self(), address);
        for (const MidiMessage &message : messages) {
            const std::pair key(address, keyOf(message));
            const bool waits = pending_.contains(key); // not before what is older
            if (waits || sequencer_->send(address, message) == Sequencer::Sent::Full)
                pending_.insert_or_assign(key, message);
        }
    }
    if (!pending_.empty() && !sendTimer_.isActive())
        sendTimer_.start();
}

void PortWorker::sendPending()
{
    std::erase_if(pending_, [&](const auto &entry) {
        return sequencer_->send(entry.first.first, entry.second) != Sequencer::Sent::Full;
    });
    if (!pending_.empty())
        sendTimer_.start();
}

} // namespace hdsp
