// SPDX-License-Identifier: GPL-2.0-or-later
// The part of AlsaPorts that runs in its own thread: which devices there are, what
// is connected, and what came from whom. Its signals are those of MidiPorts.
#pragma once

#include "midi/ports.h"
#include "midi/sequencer.h"

#include <QObject>
#include <QSet>
#include <QSocketNotifier>
#include <QTimer>

#include <functional>
#include <map>
#include <memory>
#include <tuple>
#include <utility>
#include <vector>

namespace hdsp {

// "<client>: <port>", or the port's name alone if that begins with the client's.
QString deviceName(const QString &client, const QString &port);

class PortWorker : public QObject {
    Q_OBJECT
public:
    // See AlsaPorts.
    PortWorker(std::unique_ptr<Sequencer>, QString clientName,
               std::function<bool(const QString &client)> seen, int retryMs);
    ~PortWorker() override;

    void start();
    void setWanted(const QStringList &devices, bool all);
    void send(const QString &device, const std::vector<MidiMessage> &);
    void read(); // some of what is there
    // To be called for each received. While too many are on their way, or more come than
    // any hand can send, only the latest message of each knob and button is kept.
    void taken();

    static constexpr int kMaxOnTheWay = 8;
    static constexpr int kWindowMs = 20;
    static constexpr int kMaxInWindow = 256; // 12,800 a second; a MIDI cable carries 1000

signals:
    void received(const std::vector<hdsp::MidiInput> &);
    void devicesChanged(const std::vector<hdsp::MidiDevice> &);
    void gone(int port);
    void lostMessages();
    void problemChanged(const QString &);

private:
    struct Device {
        int id;
        QString name;
        bool input = false, output = false;
        bool heard = false;     // has sent something, although we could not connect it
        bool connected = false; // to us
        bool ours = false;      // by us
        bool refused = false;   // another program has removed that
        bool closing = false;   // by us; what still comes was sent before that
        bool fed = false;       // we are connected to it
        bool feedRefused = false;
        bool goneSaid = false; // and it has sent nothing since
    };
    using Devices = std::map<SeqAddress, Device>;
    // A knob or button; a note's on and off are the same one.
    using SourceKey = std::tuple<int, int, int>;
    static SourceKey keyOf(const MidiMessage &);

    void retry();
    void open();
    void fail(const QString &problem);
    void setProblem(const QString &);
    void scan();
    void checkConnections(); // after events were lost
    void onSubscription(const SeqEvent &);
    void onMessage(const SeqEvent &, qint64 now, bool &scanned);
    void updateConnections();
    void publish();
    Devices::iterator remove(Devices::iterator);
    void sayGone(Device &); // once
    void deliver(bool evenIfTooMany);
    void sendPending();

    const std::unique_ptr<Sequencer> sequencer_;
    const QString clientName_;
    const std::function<bool(const QString &client)> seen_;
    std::unique_ptr<QSocketNotifier> notifier_;
    QTimer retryTimer_, sendTimer_, windowTimer_;
    bool open_ = false;
    bool readsAgain_ = false;
    QString problem_;

    Devices devices_;
    std::vector<MidiDevice> published_;
    int lastId_ = 0;
    QSet<QString> wanted_;
    bool wantsAll_ = false;

    std::vector<MidiInput> fresh_, held_;
    std::map<std::pair<int, SourceKey>, size_t> heldAt_; // by the device's id
    bool lost_ = false;
    int onTheWay_ = 0;
    qint64 windowMs_ = 0; // when it began
    int inWindow_ = 0;
    std::map<std::pair<SeqAddress, SourceKey>, MidiMessage> pending_; // could not be sent yet
};

} // namespace hdsp
