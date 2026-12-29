// SPDX-License-Identifier: GPL-2.0-or-later
// What one OSC program is told, and when. Knows nothing of what it may set.
#pragma once

#include "core/mixer.h"
#include "osc/address.h"

#include <QHostAddress>

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <vector>

namespace hdsp {

// How an output pair is named in an address: by number, or by role, like "main"
enum class OscForm { Number, Role };

// All addresses of the present layout, by index.
class OscControls {
public:
    void set(const Mixer &); // the layout or the roles are new

    int size() const { return int(entries_.size()); }
    const osc::Address &operator[](int i) const { return entries_[size_t(i)].where; }
    // Empty if the pair has no role with a name
    const std::string &address(int i, OscForm form) const { return entries_[size_t(i)].names[size_t(form)]; }
    int find(const osc::Address &) const; // -1: none

private:
    struct Entry {
        osc::Address where;
        std::array<std::string, 2> names; // by OscForm
    };
    std::vector<Entry> entries_;
    std::map<osc::Address, int> index_;
};

// Whether both are the same value but for rounding
bool sameOscValue(osc::Unit, float, float);

class OscPeer {
public:
    using Send = std::function<bool(const QHostAddress &, quint16 port, std::span<const std::byte>)>;

    static constexpr size_t kMaxSubscriptions = 64;
    static constexpr qint64 kRoundMs = 20;

    // Device: the port is its feedback port, and it is told everything, for ever.
    // Guest: somebody who has sent something from this port, and may subscribe.
    enum class Type { Device, Guest };
    OscPeer(const OscControls &, const Send &, Type, const QHostAddress &, quint16 port);

    const QHostAddress &address() const { return address_; }
    bool isDevice() const { return type_ == Type::Device; }
    quint16 from() const { return from_; } // of a guest
    quint16 port() const { return port_; }
    void setPort(quint16 port) { port_ = port; } // to send to

    enum class Subscribed { Yes, Nothing, TooMany }; // Nothing: there is no such address now
    // The values go out, also if it had subscribed to them before.
    Subscribed subscribe(const std::string &pattern, qint64 nowMs);
    void unsubscribe();
    bool subscribes() const { return !subscriptions_.empty(); }
    // The layout has changed: everything is unknown and goes out again.
    void restart();
    // Only the roles have.
    void renewRoles();

    // The mixer has another value. It goes out, unless the peer knows it.
    void changed(int control);
    void askAll();                      // sends all that it is told again
    void ask(int control, OscForm);     // sends it, whether it is told that or not
    void correct(int control, OscForm); // the same, but once the hand rests

    // The peer's fader is there now, so the peer is left alone for a moment.
    void got(int control, float, qint64 nowMs);
    // The same, but it only returned what we sent.
    void returned(int control, float);
    bool wasSent(int control, float, qint64 nowMs) const; // lately

    // Whether it is told what this control does, and has been.
    bool isTold(int control, OscForm) const;
    std::optional<float> known(int control) const; // what it was told or has sent last

    // Sends what there is, if the last round is long enough ago or now is true.
    void round(const Mixer &, qint64 nowMs, bool now);
    bool busy() const { return !active_.empty(); }

    void send(std::span<const osc::Message>); // at once; may get lost
    void send(const osc::Message &message) { send(std::span(&message, 1)); }

private:
    static constexpr qint64 kNever = -1'000'000'000;
    static constexpr uint8_t kForced = 4; // also if the peer knows it

    struct State {
        uint8_t covered = 0; // the forms it is told
        uint8_t pending = 0; // those to send now, and kForced
        bool sent = false;
        std::optional<float> known;
        qint64 gotMs = kNever;
        qint64 againMs = 0; // send it again then, in case it got lost; 0 for no
    };
    struct Sent {
        float value;
        qint64 ms;
    };

    static uint8_t bit(OscForm form) { return uint8_t(1 << int(form)); }
    uint8_t formsOf(int control) const; // there are
    void cover();
    void push(int control, uint8_t bits);

    const OscControls &controls_;
    const Send &send_;
    const Type type_;
    const QHostAddress address_;
    const quint16 from_;
    quint16 port_;
    std::map<std::string, qint64> subscriptions_; // and when it last asked for it
    std::vector<State> states_;                   // by control
    std::map<int, std::vector<Sent>> sent_;       // by control
    std::set<int> active_;                        // those with something pending or to send again
    int next_ = 0;                                // where the next round begins
    qint64 roundMs_ = kNever;
};

} // namespace hdsp
