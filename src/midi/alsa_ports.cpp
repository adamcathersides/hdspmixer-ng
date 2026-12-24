// SPDX-License-Identifier: GPL-2.0-or-later
#include "midi/alsa_ports.h"

#include "midi/port_worker.h"

#include <alsa/asoundlib.h>

#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <utility>

namespace hdsp {
namespace {

constexpr int kInputPool = 2000; // events, the most there can be

snd_seq_addr_t toAlsa(SeqAddress address)
{
    snd_seq_addr_t result;
    result.client = static_cast<unsigned char>(address.client);
    result.port = static_cast<unsigned char>(address.port);
    return result;
}

SeqAddress fromAlsa(const snd_seq_addr_t &address)
{
    return { address.client, address.port };
}

QString openProblem(int error)
{
    switch (error) {
    case ENOENT:
    case ENODEV:
    case ENXIO: return QStringLiteral("MIDI is not available on this system.");
    case EACCES:
    case EPERM:
        return QStringLiteral("Access to MIDI denied. The user account must be a member of the audio group.");
    default:
        return QStringLiteral("MIDI error: %1.").arg(QString::fromUtf8(snd_strerror(-error)));
    }
}

SeqEvent translate(const snd_seq_event_t &event)
{
    SeqEvent result;
    const auto message = [&](MidiMessage::Type type, unsigned channel, unsigned number, int value,
                             int highest) {
        if (channel > 15 || number > 127)
            return;
        result.kind = SeqEvent::Message;
        result.from = fromAlsa(event.source);
        result.message = { type, uint8_t(channel), uint8_t(number),
                           uint16_t(std::clamp(value, 0, highest)) };
    };
    switch (event.type) {
    case SND_SEQ_EVENT_CONTROLLER:
        message(MidiMessage::ControlChange, event.data.control.channel, event.data.control.param,
                event.data.control.value, 127);
        break;
    case SND_SEQ_EVENT_PITCHBEND:
        message(MidiMessage::PitchBend, event.data.control.channel, 0,
                std::clamp(event.data.control.value, -8192, 8191) + 8192, 16383);
        break;
    case SND_SEQ_EVENT_NOTEON:
    case SND_SEQ_EVENT_NOTEOFF: {
        const bool on = event.type == SND_SEQ_EVENT_NOTEON && event.data.note.velocity > 0;
        message(on ? MidiMessage::NoteOn : MidiMessage::NoteOff, event.data.note.channel,
                event.data.note.note, event.data.note.velocity, 127);
        break;
    }
    case SND_SEQ_EVENT_CLIENT_START:
    case SND_SEQ_EVENT_CLIENT_CHANGE:
    case SND_SEQ_EVENT_PORT_START:
    case SND_SEQ_EVENT_PORT_CHANGE: result.kind = SeqEvent::PortsChanged; break;
    case SND_SEQ_EVENT_PORT_EXIT:
        result.kind = SeqEvent::PortExit;
        result.from = fromAlsa(event.data.addr);
        break;
    case SND_SEQ_EVENT_CLIENT_EXIT:
        result.kind = SeqEvent::ClientExit;
        result.from = fromAlsa(event.data.addr);
        break;
    case SND_SEQ_EVENT_PORT_SUBSCRIBED:
    case SND_SEQ_EVENT_PORT_UNSUBSCRIBED:
        result.kind = event.type == SND_SEQ_EVENT_PORT_SUBSCRIBED ? SeqEvent::Subscribed
                                                                 : SeqEvent::Unsubscribed;
        result.from = fromAlsa(event.data.connect.sender);
        result.to = fromAlsa(event.data.connect.dest);
        break;
    default: break;
    }
    return result;
}

class AlsaSequencer : public Sequencer {
public:
    AlsaSequencer(QString name, SeqAddress announcer)
        : name_(std::move(name)), announcer_(announcer)
    {
    }
    ~AlsaSequencer() override { close(); }

    QString open() override
    {
        // Looks first, because the library writes to stderr if it cannot open it.
        if (::access("/dev/snd/seq", R_OK | W_OK) != 0)
            return openProblem(errno);
        if (const int error = snd_seq_open(&seq_, "default", SND_SEQ_OPEN_DUPLEX, SND_SEQ_NONBLOCK);
            error < 0) {
            seq_ = nullptr;
            return openProblem(-error);
        }
        if (const int error = setUp(); error < 0) {
            close();
            return openProblem(-error);
        }
        return {};
    }

    void close() override
    {
        if (seq_)
            snd_seq_close(seq_);
        seq_ = nullptr;
    }

    int fd() const override
    {
        pollfd poll{ -1, 0, 0 };
        return snd_seq_poll_descriptors(seq_, &poll, 1, POLLIN) == 1 ? poll.fd : -1;
    }

    SeqAddress self() const override { return self_; }

    std::vector<SeqPort> ports() override
    {
        std::vector<SeqPort> result;
        snd_seq_client_info_t *client;
        snd_seq_client_info_alloca(&client);
        snd_seq_port_info_t *port;
        snd_seq_port_info_alloca(&port);
        snd_seq_client_info_set_client(client, -1);
        while (snd_seq_query_next_client(seq_, client) >= 0) {
            snd_seq_port_info_set_client(port, snd_seq_client_info_get_client(client));
            snd_seq_port_info_set_port(port, -1);
            while (snd_seq_query_next_port(seq_, port) >= 0) {
                const unsigned caps = snd_seq_port_info_get_capability(port);
                const auto can = [&](unsigned wanted) { return (caps & wanted) == wanted; };
                result.push_back({ fromAlsa(*snd_seq_port_info_get_addr(port)),
                                   QString::fromUtf8(snd_seq_client_info_get_name(client)),
                                   QString::fromUtf8(snd_seq_port_info_get_name(port)),
                                   can(SND_SEQ_PORT_CAP_READ | SND_SEQ_PORT_CAP_SUBS_READ),
                                   can(SND_SEQ_PORT_CAP_WRITE | SND_SEQ_PORT_CAP_SUBS_WRITE) });
            }
        }
        return result;
    }

    Read read(SeqEvent &result) override
    {
        snd_seq_event_t *event = nullptr;
        const int error = snd_seq_event_input(seq_, &event);
        if (error == -EAGAIN || error == -EINTR)
            return Read::Empty;
        if (error == -ENOSPC)
            return Read::Lost;
        if (error < 0 || !event)
            return Read::Failed;
        result = translate(*event);
        return Read::Got;
    }

    bool connect(SeqAddress from, SeqAddress to) override
    {
        snd_seq_port_subscribe_t *subscription;
        snd_seq_port_subscribe_alloca(&subscription);
        fill(subscription, from, to);
        return snd_seq_subscribe_port(seq_, subscription) == 0 || isConnected(from, to);
    }

    void disconnect(SeqAddress from, SeqAddress to) override
    {
        snd_seq_port_subscribe_t *subscription;
        snd_seq_port_subscribe_alloca(&subscription);
        fill(subscription, from, to);
        snd_seq_unsubscribe_port(seq_, subscription);
    }

    bool isConnected(SeqAddress from, SeqAddress to) override
    {
        snd_seq_port_subscribe_t *subscription;
        snd_seq_port_subscribe_alloca(&subscription);
        fill(subscription, from, to);
        return snd_seq_get_port_subscription(seq_, subscription) == 0;
    }

    Sent send(SeqAddress to, const MidiMessage &message) override
    {
        snd_seq_event_t event;
        snd_seq_ev_clear(&event);
        snd_seq_ev_set_source(&event, static_cast<unsigned char>(self_.port));
        snd_seq_ev_set_dest(&event, static_cast<unsigned char>(to.client),
                            static_cast<unsigned char>(to.port));
        snd_seq_ev_set_direct(&event);
        switch (message.type) {
        case MidiMessage::ControlChange:
            snd_seq_ev_set_controller(&event, message.channel, message.number, message.value);
            break;
        case MidiMessage::NoteOn:
            snd_seq_ev_set_noteon(&event, message.channel, message.number, message.value);
            break;
        case MidiMessage::NoteOff:
            snd_seq_ev_set_noteoff(&event, message.channel, message.number, message.value);
            break;
        case MidiMessage::PitchBend:
            snd_seq_ev_set_pitchbend(&event, message.channel, int(message.value) - 8192);
            break;
        }
        const int error = snd_seq_event_output_direct(seq_, &event);
        return error >= 0 ? Sent::Ok : error == -EAGAIN ? Sent::Full : Sent::Failed;
    }

private:
    int setUp()
    {
        snd_seq_set_client_name(seq_, name_.toUtf8().constData());
        // Not the clock, active sensing and so on, which would wake us all the time.
        for (int type : { SND_SEQ_EVENT_CONTROLLER, SND_SEQ_EVENT_PITCHBEND, SND_SEQ_EVENT_NOTEON,
                          SND_SEQ_EVENT_NOTEOFF, SND_SEQ_EVENT_CLIENT_START,
                          SND_SEQ_EVENT_CLIENT_CHANGE, SND_SEQ_EVENT_CLIENT_EXIT,
                          SND_SEQ_EVENT_PORT_START, SND_SEQ_EVENT_PORT_CHANGE,
                          SND_SEQ_EVENT_PORT_EXIT, SND_SEQ_EVENT_PORT_SUBSCRIBED,
                          SND_SEQ_EVENT_PORT_UNSUBSCRIBED })
            if (const int error = snd_seq_set_client_event_filter(seq_, type); error < 0)
                return error;
        snd_seq_set_client_pool_input(seq_, kInputPool); // a smaller one works, too
        const int port = snd_seq_create_simple_port(
            seq_, "control",
            SND_SEQ_PORT_CAP_READ | SND_SEQ_PORT_CAP_SUBS_READ | SND_SEQ_PORT_CAP_WRITE
                | SND_SEQ_PORT_CAP_SUBS_WRITE | SND_SEQ_PORT_CAP_DUPLEX,
            SND_SEQ_PORT_TYPE_MIDI_GENERIC | SND_SEQ_PORT_TYPE_APPLICATION);
        if (port < 0)
            return port;
        self_ = { snd_seq_client_id(seq_), port };
        return snd_seq_connect_from(seq_, port, announcer_.client, announcer_.port);
    }

    static void fill(snd_seq_port_subscribe_t *subscription, SeqAddress from, SeqAddress to)
    {
        const snd_seq_addr_t sender = toAlsa(from), dest = toAlsa(to);
        snd_seq_port_subscribe_set_sender(subscription, &sender);
        snd_seq_port_subscribe_set_dest(subscription, &dest);
    }

    const QString name_;
    const SeqAddress announcer_;
    snd_seq_t *seq_ = nullptr;
    SeqAddress self_{ -1, -1 };
};

} // namespace

AlsaPorts::AlsaPorts(QString clientName, std::function<bool(const QString &)> seen, int retryMs,
                     std::optional<SeqAddress> announcer)
    : worker_(new PortWorker(
          std::make_unique<AlsaSequencer>(
              clientName, announcer.value_or(SeqAddress{ SND_SEQ_CLIENT_SYSTEM,
                                                         SND_SEQ_PORT_SYSTEM_ANNOUNCE })),
          clientName, std::move(seen), retryMs))
{
    thread_.setObjectName(QStringLiteral("midi"));
    worker_->moveToThread(&thread_);
    connect(&thread_, &QThread::finished, worker_, &QObject::deleteLater);
    connect(worker_, &PortWorker::received, this, [this](const std::vector<MidiInput> &inputs) {
        emit received(inputs);
        QMetaObject::invokeMethod(worker_, &PortWorker::taken);
    });
    connect(worker_, &PortWorker::devicesChanged, this, &MidiPorts::devicesChanged);
    connect(worker_, &PortWorker::gone, this, &MidiPorts::gone);
    connect(worker_, &PortWorker::lostMessages, this, &MidiPorts::lostMessages);
    connect(worker_, &PortWorker::problemChanged, this, &MidiPorts::problemChanged);
}

AlsaPorts::~AlsaPorts()
{
    if (!thread_.isRunning()) {
        delete worker_;
        return;
    }
    thread_.quit();
    thread_.wait();
}

void AlsaPorts::start()
{
    if (thread_.isRunning())
        return;
    thread_.start();
    QMetaObject::invokeMethod(worker_, &PortWorker::start);
}

void AlsaPorts::setWanted(const QStringList &devices, bool all)
{
    QMetaObject::invokeMethod(worker_, [worker = worker_, devices, all] {
        worker->setWanted(devices, all);
    });
}

void AlsaPorts::send(const QString &device, const std::vector<MidiMessage> &messages)
{
    QMetaObject::invokeMethod(worker_, [worker = worker_, device, messages] {
        worker->send(device, messages);
    });
}

} // namespace hdsp
