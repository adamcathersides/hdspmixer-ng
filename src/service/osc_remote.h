// SPDX-License-Identifier: GPL-2.0-or-later
// All rules about OSC programs: who may do what, and that nothing gets loud, runs in
// circles or stays on by accident. Has no socket and no clock of its own.
#pragma once

#include "card/backend.h"
#include "core/layout.h"
#include "core/takeover.h"
#include "osc/packet.h"
#include "service/engine.h"
#include "service/osc_peer.h"
#include "ipc/osc_settings.h"

#include <QByteArray>
#include <QHostAddress>
#include <QObject>

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace hdsp {

class OscRemote : public QObject {
    Q_OBJECT
public:
    using Send = OscPeer::Send;                // false: try again later
    using Clock = std::function<qint64()>;     // ms
    static constexpr size_t kMaxPeers = 16;
    static constexpr int kTickMs = OscPeer::kRoundMs;

    // Sends nothing before the first setDevices. The engine must outlive it.
    OscRemote(Engine &, Send, Clock);

    // Those who are no longer allowed are forgotten at once, and let go of talkback.
    // When OSC goes off or its network is gone, give an empty list and false.
    void setDevices(const std::vector<OscDevice> &, bool anyDevice);
    void setPickup(OscPickup pickup) { pickup_ = pickup; }

    // A datagram from the chosen network
    void receive(const QByteArray &, const QHostAddress &from, quint16 port);
    void tick(); // call it every kTickMs while busy
    bool busy() const;

    // Those who have sent "/meters 1" get the peaks of all channels, but only those that
    // have changed, until they are silent for a while.
    bool wantsMeters() const;
    void showMeters(const Meters &); // as often as they are read

    std::vector<QHostAddress> strangers() const { return strangers_; } // the last 8 that are not allowed

signals:
    void strangersChanged();
    void wake(); // busy has become true
    void metersWanted();

private:
    // A control that a peer moves, by the address that it uses
    struct Hand {
        qint64 edit = 0;
        qint64 movedMs = 0;
        Takeover takeover;
    };
    struct Peer {
        std::unique_ptr<OscPeer> out;
        int origin;
        qint64 heardMs = 0;
        std::map<std::pair<int, OscForm>, Hand> hands; // by control
        // Addresses that mean another control since the hand began to move, and when it
        // last did.
        std::map<std::string, qint64> dead;
        // In the present second
        qint64 secondMs = 0;
        int packets = 0, searches = 0, errors = 0;
        qint64 stateMs = -1'000'000'000;
        bool meters = false;
        std::vector<float> metersSent; // empty: none yet
        std::map<std::string, osc::Message> late; // of too many: the last for each address
    };

    bool isAllowed(const QHostAddress &) const;
    void addStranger(const QHostAddress &);
    Peer *peerFor(const QHostAddress &, quint16 port, qint64 nowMs);
    Peer *add(std::unique_ptr<OscPeer>, qint64 nowMs);
    void remove(size_t index);
    bool makeRoom(); // for one more

    void handle(Peer &, const osc::Message &, qint64 nowMs);
    bool getsMeters(const Peer &, qint64 nowMs) const;
    void askMeters(Peer &, const osc::Message &);
    void subscribe(Peer &, const osc::Message &, qint64 nowMs);
    void handlePattern(Peer &, const osc::Message &, qint64 nowMs);
    void handleControl(Peer &, const osc::Message &, qint64 nowMs);
    void setSwitch(Peer &, int control, double value, qint64 edit, qint64 nowMs);
    void move(Peer &, int control, OscForm, float given, double value, qint64 nowMs);
    void talk(Peer &, int control, bool on, qint64 nowMs);
    // Looking through all addresses takes time, with a pattern above all.
    bool maySearch(Peer &, const std::string &address);
    void letGo(int origin);
    void error(Peer &, const std::string &text, const std::string &address);

    void onChanged(const std::vector<Change> &);
    void onReset();
    void onRolesChanged();
    void endHands(Peer &, bool byRoleOnly, qint64 nowMs);
    void sendRounds(bool now);

    Engine &engine_;
    const Send send_;
    const Clock clock_;
    std::vector<OscDevice> devices_;
    bool anyDevice_ = false;
    OscPickup pickup_ = OscPickup::Untold;
    OscControls controls_;
    std::vector<std::string> channels_; // of the layout that controls_ is for
    Roles roles_;                       // likewise
    std::vector<Peer> peers_;
    std::vector<QHostAddress> strangers_;
    std::vector<float> meters_; // by channel, as they are sent
    qint64 metersMs_ = 0, metersSentMs_ = 0;
    qint64 edits_ = 0;
    bool awake_ = false;
};

} // namespace hdsp
