// SPDX-License-Identifier: GPL-2.0-or-later
#include "service/osc_peer.h"

#include "osc/pattern.h"

#include <algorithm>
#include <cmath>
#include <variant>

namespace hdsp {
namespace {

constexpr qint64 kQuietMs = 300;   // a hand has let go
constexpr qint64 kAgainMs = 500;   // after the last change
constexpr qint64 kReturnMs = 1000; // the longest way there and back
constexpr int kMaxPackets = 8;     // in a round
constexpr size_t kBundleHeader = 16;

std::string roleName(int pair, const Roles &roles)
{
    if (pair == roles.main)
        return "main";
    for (size_t i = 0; i < roles.phones.size(); ++i)
        if (pair == roles.phones[i])
            return "phones" + std::to_string(i + 1);
    return {};
}

// A pattern with a role's name is for that form only, any other for the numbers.
OscForm formOf(const std::string &pattern)
{
    const bool byRole = pattern.find("/send/main") != std::string::npos
        || pattern.find("/send/phones") != std::string::npos;
    return byRole ? OscForm::Role : OscForm::Number;
}

float asFloat(const osc::Argument &argument)
{
    return float(osc::number(argument).value_or(0.0));
}

// In a bundle, with its size, tags and one value of 4 bytes
size_t sizeOf(const std::string &address)
{
    return 4 + (address.size() / 4 + 1) * 4 + 4 + 4;
}

} // namespace

void OscControls::set(const Mixer &mixer)
{
    entries_.clear();
    index_.clear();
    if (mixer.layout().pairs.empty())
        return; // the master controls do nothing then
    for (const Change &control : mixer.all()) {
        for (osc::Unit unit : { osc::Unit::Position, osc::Unit::Db, osc::Unit::Pan, osc::Unit::Switch }) {
            Entry entry{ { control.id, unit }, {} };
            const std::string number = osc::addressOf(entry.where);
            if (osc::parseAddress(number, {}) != entry.where)
                continue; // it has no such unit
            entry.names[size_t(OscForm::Number)] = number;
            if (control.id.kind == Kind::SendLevel || control.id.kind == Kind::SendPan) {
                const std::string role = roleName(control.id.pair, mixer.roles());
                const std::string pair = "/send/" + std::to_string(control.id.pair + 1) + "/";
                if (!role.empty()) {
                    std::string named = number;
                    named.replace(named.find(pair), pair.size(), "/send/" + role + "/");
                    entry.names[size_t(OscForm::Role)] = named;
                }
            }
            index_[entry.where] = size();
            entries_.push_back(std::move(entry));
        }
    }
}

int OscControls::find(const osc::Address &where) const
{
    const auto it = index_.find(where);
    return it == index_.end() ? -1 : it->second;
}

bool sameOscValue(osc::Unit unit, float a, float b)
{
    if (a == b)
        return true;
    if (unit == osc::Unit::Switch || a == 0.0f || b == 0.0f)
        return false; // off is off
    return std::abs(a - b) <= (unit == osc::Unit::Db ? 1e-4f : 1e-6f);
}

OscPeer::OscPeer(const OscControls &controls, const Send &send, Type type, const QHostAddress &address,
                 quint16 port)
    : controls_(controls), send_(send), type_(type), address_(address), from_(port), port_(port)
{
    restart();
}

uint8_t OscPeer::formsOf(int control) const
{
    return controls_.address(control, OscForm::Role).empty() ? bit(OscForm::Number)
                                                             : bit(OscForm::Number) | bit(OscForm::Role);
}

void OscPeer::cover()
{
    for (int i = 0; i < controls_.size(); ++i)
        states_[size_t(i)].covered = isDevice() ? formsOf(i) : 0;
    for (const auto &[pattern, when] : subscriptions_) {
        const OscForm form = formOf(pattern);
        for (int i = 0; i < controls_.size(); ++i)
            if (osc::covers(pattern, controls_.address(i, form)))
                states_[size_t(i)].covered |= bit(form);
    }
}

OscPeer::Subscribed OscPeer::subscribe(const std::string &pattern, qint64 nowMs)
{
    const auto it = subscriptions_.find(pattern);
    if (it == subscriptions_.end() && subscriptions_.size() == kMaxSubscriptions)
        return Subscribed::TooMany;
    if (it != subscriptions_.end() && nowMs - it->second < 1000)
        return Subscribed::Yes;
    subscriptions_[pattern] = nowMs;
    bool any = false;
    const OscForm form = formOf(pattern);
    for (int i = 0; i < controls_.size(); ++i) {
        if (!osc::covers(pattern, controls_.address(i, form)))
            continue;
        any = true;
        states_[size_t(i)].covered |= bit(form);
        push(i, bit(form) | kForced);
    }
    return any ? Subscribed::Yes : Subscribed::Nothing;
}

void OscPeer::unsubscribe()
{
    subscriptions_.clear();
    cover();
    for (auto it = active_.begin(); it != active_.end();) {
        State &state = states_[size_t(*it)];
        if (state.covered) {
            ++it;
            continue;
        }
        state.pending = 0;
        state.againMs = 0;
        it = active_.erase(it);
    }
}

void OscPeer::restart()
{
    states_.assign(size_t(controls_.size()), {});
    sent_.clear();
    active_.clear();
    next_ = 0;
    cover();
    askAll();
}

void OscPeer::renewRoles()
{
    std::vector<uint8_t> before;
    for (const State &state : states_)
        before.push_back(state.covered);
    cover();
    // What is new at an address by role is told, even if the same is known by number.
    for (int i = 0; i < controls_.size(); ++i) {
        State &state = states_[size_t(i)];
        state.pending &= state.covered | kForced;
        if (const uint8_t fresh = state.covered & ~before[size_t(i)])
            push(i, fresh | kForced);
    }
}

void OscPeer::push(int control, uint8_t bits)
{
    states_[size_t(control)].pending |= bits;
    active_.insert(control);
}

void OscPeer::changed(int control)
{
    if (const uint8_t covered = states_[size_t(control)].covered)
        push(control, covered);
}

void OscPeer::askAll()
{
    for (int i = 0; i < controls_.size(); ++i)
        if (const uint8_t covered = states_[size_t(i)].covered)
            push(i, covered | kForced);
}

void OscPeer::ask(int control, OscForm form)
{
    states_[size_t(control)].gotMs = kNever;
    correct(control, form);
}

void OscPeer::correct(int control, OscForm form)
{
    push(control, bit(form) | kForced);
}

void OscPeer::got(int control, float value, qint64 nowMs)
{
    State &state = states_[size_t(control)];
    state.known = value;
    state.gotMs = nowMs;
    state.againMs = 0;
    changed(control); // told only if it is not what the mixer has in the end
}

void OscPeer::returned(int control, float value)
{
    states_[size_t(control)].known = value;
    changed(control);
}

bool OscPeer::wasSent(int control, float value, qint64 nowMs) const
{
    const auto it = sent_.find(control);
    return it != sent_.end() && std::any_of(it->second.begin(), it->second.end(), [&](const Sent &sent) {
        return sent.value == value && nowMs - sent.ms <= kReturnMs;
    });
}

bool OscPeer::isTold(int control, OscForm form) const
{
    const State &state = states_[size_t(control)];
    return (state.covered & bit(form)) && state.sent;
}

std::optional<float> OscPeer::known(int control) const
{
    return states_[size_t(control)].known;
}

void OscPeer::round(const Mixer &mixer, qint64 nowMs, bool now)
{
    if (active_.empty() || (!now && nowMs - roundMs_ < kRoundMs))
        return;
    roundMs_ = nowMs;

    struct Item {
        int control;
        float value;
        uint8_t pending;
    };
    std::vector<Item> items;
    std::vector<osc::Message> messages;
    size_t size = kBundleHeader;
    int packets = 0;
    const auto finish = [&] {
        if (messages.empty())
            return true;
        for (const std::vector<std::byte> &packet : osc::encode(messages))
            if (!send_(address_, port_, packet))
                return false; // all of it stays
        ++packets;
        for (const Item &item : items) {
            State &state = states_[size_t(item.control)];
            state.known = item.value;
            state.sent = true;
            // Only what it is told, and not twice
            state.againMs = item.pending && state.covered ? nowMs + kAgainMs : 0;
            state.pending = 0;
            std::vector<Sent> &sent = sent_[item.control];
            std::erase_if(sent, [&](const Sent &old) { return nowMs - old.ms > kReturnMs; });
            sent.push_back({ item.value, nowMs });
            if (!state.againMs)
                active_.erase(item.control);
            next_ = item.control + 1;
        }
        items.clear();
        messages.clear();
        size = kBundleHeader;
        return true;
    };

    // Not always from the first, or the last would wait for ever while the first move.
    std::vector<int> order(active_.lower_bound(next_), active_.end());
    order.insert(order.end(), active_.begin(), active_.lower_bound(next_));
    for (const int control : order) {
        State &state = states_[size_t(control)];
        const bool again = state.againMs && nowMs >= state.againMs;
        if ((!state.pending && !again) || nowMs - state.gotMs < kQuietMs)
            continue;
        const osc::Address &where = controls_[control];
        const osc::Argument argument = osc::toArgument(where, mixer.get(where.id).value_or(0.0));
        const float value = asFloat(argument);
        if (!again && !(state.pending & kForced) && state.known && sameOscValue(where.unit, *state.known, value)) {
            state.pending = 0;
            if (!state.againMs)
                active_.erase(control);
            continue;
        }
        const uint8_t forms = state.pending | (again ? state.covered : 0);
        std::vector<osc::Message> own;
        size_t ownSize = 0;
        for (OscForm form : { OscForm::Number, OscForm::Role }) {
            const std::string &address = controls_.address(control, form);
            if (!(forms & bit(form)) || address.empty())
                continue;
            own.push_back({ address, { argument } });
            ownSize += sizeOf(address);
        }
        if (size + ownSize > osc::kMaxSent && (!finish() || packets == kMaxPackets))
            return;
        size += ownSize;
        messages.insert(messages.end(), own.begin(), own.end());
        items.push_back({ control, value, state.pending });
    }
    finish();
}

void OscPeer::send(const osc::Message &message)
{
    for (const std::vector<std::byte> &packet : osc::encode(std::span(&message, 1)))
        send_(address_, port_, packet);
}

} // namespace hdsp
