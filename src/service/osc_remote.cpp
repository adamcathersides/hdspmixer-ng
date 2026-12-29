// SPDX-License-Identifier: GPL-2.0-or-later
#include "service/osc_remote.h"

#include "core/control_value.h"
#include "core/gain.h"
#include "core/origins.h"
#include "osc/pattern.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <tuple>
#include <utility>

namespace hdsp {
namespace {

constexpr qint64 kPeerMs = 30'000; // after its last packet
constexpr qint64 kTalkMs = 5000;   // likewise: then nobody holds the button any more
constexpr qint64 kGestureMs = 1000;
constexpr int kMaxPackets = 5000, kMaxErrors = 10; // a second
constexpr int kMaxSearches = 200, kPatternCost = 10;   // likewise
constexpr size_t kMaxStrangers = 8;
constexpr qint64 kMeterMs = 50;
constexpr double kMeterRange = 60.0, kMeterFall = 30.0; // dB, and dB a second
constexpr float kMeterStep = 0.004f; // less is not worth a message
constexpr double kStep = 0.01; // of a fader on a touch screen, about
constexpr ParamId kTalkback{ Kind::Talkback };

// Our own answers: two services must not talk in circles.
bool isAnswer(std::string_view address)
{
    for (std::string_view own : { "/error", "/pong", "/meter", "/status" })
        if (osc::covers(own, address))
            return true;
    return false;
}

std::string_view rangeOf(const osc::Address &where)
{
    const bool send = where.id.kind == Kind::SendLevel;
    switch (where.unit) {
    case osc::Unit::Position: return send ? "0 to 1; 1 is +6 dB, 0.785 is 0 dB" : "0 to 1; 1 is 0 dB";
    case osc::Unit::Db: return send ? "-144 (off) to 6" : "-144 (off) to 0";
    case osc::Unit::Pan: return "0 left, 0.5 centre, 1 right";
    case osc::Unit::Switch: break;
    }
    return "0 or 1";
}

std::vector<std::string> channelsOf(const Layout &layout)
{
    std::vector<std::string> ids;
    for (const auto *row : { &layout.inputs, &layout.playbacks, &layout.outputs }) {
        for (const Channel &channel : *row)
            ids.push_back(channel.id);
        ids.emplace_back(); // the rows are not to run into each other
    }
    return ids;
}

} // namespace

OscRemote::OscRemote(Engine &engine, Send send, Clock clock)
    : engine_(engine), send_(std::move(send)), clock_(std::move(clock)),
      channels_(channelsOf(engine.mixer().layout())), roles_(engine.mixer().roles())
{
    controls_.set(engine_.mixer());
    connect(&engine_, &Engine::changed, this, &OscRemote::onChanged);
    connect(&engine_, &Engine::reset, this, &OscRemote::onReset);
    connect(&engine_, &Engine::rolesChanged, this, &OscRemote::onRolesChanged);
}

bool OscRemote::isAllowed(const QHostAddress &address) const
{
    return anyDevice_ || std::any_of(devices_.begin(), devices_.end(), [&](const OscDevice &device) {
        return device.address == address;
    });
}

void OscRemote::setDevices(const std::vector<OscDevice> &devices, bool anyDevice)
{
    devices_ = devices;
    anyDevice_ = anyDevice;
    const auto deviceAt = [&](const QHostAddress &address) {
        return std::find_if(devices_.begin(), devices_.end(), [&](const OscDevice &device) {
            return device.address == address && device.feedbackPort != 0;
        });
    };
    for (size_t i = peers_.size(); i-- > 0;) {
        const OscPeer &peer = *peers_[i].out;
        const auto device = deviceAt(peer.address());
        const bool stays = device == devices_.end() ? !peer.isDevice() && isAllowed(peer.address())
                                                    : peer.isDevice() && peer.port() == device->feedbackPort;
        if (!stays)
            remove(i);
    }
    const qint64 now = clock_();
    for (const OscDevice &device : devices_) {
        const bool known = std::any_of(peers_.begin(), peers_.end(), [&](const Peer &peer) {
            return peer.out->address() == device.address;
        });
        if (device.feedbackPort == 0 || known)
            continue;
        // It goes before those that only happen to be here.
        if (!makeRoom())
            break;
        add(std::make_unique<OscPeer>(controls_, send_, OscPeer::Type::Device, device.address, device.feedbackPort), now);
    }
    if (std::erase_if(strangers_, [&](const QHostAddress &stranger) { return isAllowed(stranger); }) > 0)
        emit strangersChanged();
    sendRounds(false);
}

void OscRemote::addStranger(const QHostAddress &address)
{
    if (std::find(strangers_.begin(), strangers_.end(), address) != strangers_.end())
        return;
    if (strangers_.size() == kMaxStrangers)
        strangers_.erase(strangers_.begin());
    strangers_.push_back(address);
    emit strangersChanged();
}

// Some programs send each command from a new port, so whoever comes last is let in. Those
// that hold talkback or want to be told something go last, devices never.
bool OscRemote::makeRoom()
{
    if (peers_.size() < kMaxPeers)
        return true;
    const auto rank = [&](const Peer &peer) {
        return std::tuple(peer.out->isDevice(), engine_.holdsTalk(peer.origin), peer.out->subscribes(), peer.heardMs);
    };
    const auto first = std::min_element(peers_.begin(), peers_.end(),
                                        [&](const Peer &a, const Peer &b) { return rank(a) < rank(b); });
    if (first->out->isDevice())
        return false;
    remove(size_t(first - peers_.begin()));
    return true;
}

OscRemote::Peer *OscRemote::add(std::unique_ptr<OscPeer> out, qint64 nowMs)
{
    if (!makeRoom())
        return nullptr;
    int number = 0; // the first that is free
    while (std::any_of(peers_.begin(), peers_.end(),
                       [&](const Peer &peer) { return peer.origin == oscOrigin(number); }))
        ++number;
    Peer peer;
    peer.out = std::move(out);
    peer.origin = oscOrigin(number);
    peer.heardMs = nowMs;
    peers_.push_back(std::move(peer));
    return &peers_.back();
}

void OscRemote::remove(size_t index)
{
    const int origin = peers_[index].origin;
    peers_.erase(peers_.begin() + long(index)); // first: the engine tells the others
    letGo(origin);
}

// Only what it holds: talkback may be on for somebody else.
void OscRemote::letGo(int origin)
{
    if (engine_.holdsTalk(origin))
        engine_.releaseTalk(origin);
}

OscRemote::Peer *OscRemote::peerFor(const QHostAddress &address, quint16 port, qint64 nowMs)
{
    for (Peer &peer : peers_)
        if (peer.out->address() == address && (peer.out->isDevice() || peer.out->from() == port))
            return &peer;
    return add(std::make_unique<OscPeer>(controls_, send_, OscPeer::Type::Guest, address, port), nowMs);
}

void OscRemote::receive(const QByteArray &data, const QHostAddress &from, quint16 port)
{
    const bool allowed = isAllowed(from);
    if (!allowed && std::find(strangers_.begin(), strangers_.end(), from) != strangers_.end())
        return;
    const auto messages = osc::decode(std::as_bytes(std::span(data.constData(), size_t(data.size()))));
    if (!messages)
        return;
    if (!allowed) {
        addStranger(from);
        return;
    }
    const qint64 now = clock_();
    Peer *const peer = peerFor(from, port, now);
    if (!peer)
        return;
    peer->heardMs = now;
    if (now - peer->secondMs >= 1000) {
        peer->secondMs = now;
        peer->packets = peer->searches = peer->errors = 0;
    }
    const bool tooMany = ++peer->packets > kMaxPackets;
    for (const osc::Message &message : *messages) {
        if (!tooMany && peer->late.empty())
            handle(*peer, message, now);
        else if (!message.arguments.empty() && osc::parseAddress(message.address, roles_))
            peer->late.insert_or_assign(message.address, message);
    }
    sendRounds(false);
}

void OscRemote::tick()
{
    const qint64 now = clock_();
    for (size_t i = peers_.size(); i-- > 0;) {
        Peer &peer = peers_[i];
        for (const auto &[address, message] : std::exchange(peer.late, {}))
            handle(peer, message, now);
        if (now - peer.heardMs >= kTalkMs)
            letGo(peer.origin);
        if (!peer.out->isDevice() && now - peer.heardMs >= kPeerMs)
            remove(i);
    }
    sendRounds(true);
}

bool OscRemote::busy() const
{
    return std::any_of(peers_.begin(), peers_.end(), [&](const Peer &peer) {
        return !peer.out->isDevice() || peer.out->busy() || !peer.late.empty() || engine_.holdsTalk(peer.origin);
    });
}

void OscRemote::sendRounds(bool now)
{
    const qint64 time = clock_();
    for (Peer &peer : peers_)
        peer.out->round(engine_.mixer(), time, now);
    const bool isBusy = busy();
    if (isBusy && !std::exchange(awake_, isBusy))
        emit wake();
    awake_ = isBusy;
}

void OscRemote::handle(Peer &peer, const osc::Message &message, qint64 nowMs)
{
    const std::string &address = message.address;
    if (isAnswer(address))
        return;
    if (address == "/ping") {
        peer.out->send({ "/pong", {} });
    } else if (address == "/subscribe") {
        subscribe(peer, message, nowMs);
    } else if (address == "/unsubscribe") {
        peer.out->unsubscribe();
    } else if (address == "/meters") {
        askMeters(peer, message);
    } else if (address == "/state") {
        if (nowMs - peer.stateMs < 1000)
            return;
        peer.stateMs = nowMs;
        peer.out->askAll();
    } else if (osc::isPattern(address)) {
        handlePattern(peer, message, nowMs);
    } else {
        handleControl(peer, message, nowMs);
    }
}

bool OscRemote::maySearch(Peer &peer, const std::string &address)
{
    peer.searches += osc::isPattern(address) ? kPatternCost : 1;
    return peer.searches <= kMaxSearches;
}

void OscRemote::error(Peer &peer, const std::string &text, const std::string &address)
{
    if (++peer.errors <= kMaxErrors)
        peer.out->send({ "/error", { text, address } });
}

bool OscRemote::getsMeters(const Peer &peer, qint64 nowMs) const
{
    return peer.meters && nowMs - peer.heardMs < kPeerMs;
}

bool OscRemote::wantsMeters() const
{
    const qint64 now = clock_();
    return std::any_of(peers_.begin(), peers_.end(), [&](const Peer &peer) { return getsMeters(peer, now); });
}

void OscRemote::askMeters(Peer &peer, const osc::Message &message)
{
    const auto value = message.arguments.size() == 1 ? osc::number(message.arguments.front()) : std::nullopt;
    if (value != 0.0 && value != 1.0) {
        error(peer, "The value has to be one number: 0 or 1.", message.address);
        return;
    }
    peer.meters = value == 1.0;
    peer.metersSent.clear(); // whoever asks again is told all again
    if (peer.meters)
        emit metersWanted();
}

void OscRemote::showMeters(const Meters &meters)
{
    const qint64 now = clock_();
    const size_t total = meters.peak.size();
    if (meters_.size() != total)
        meters_.assign(total, 0.0f);
    const float fall = float(double(std::clamp<qint64>(now - metersMs_, 0, 1000)) / 1000.0 * kMeterFall / kMeterRange);
    metersMs_ = now;
    for (size_t i = 0; i < total; ++i) {
        const double position = 1.0 + levelToDb(meters.peak[i]) / kMeterRange;
        meters_[i] = std::max(float(std::clamp(position, 0.0, 1.0)), meters_[i] - fall);
    }
    if (now - metersSentMs_ < kMeterMs)
        return;
    metersSentMs_ = now;

    const Layout &layout = engine_.mixer().layout();
    if (layout.inputs.size() + layout.playbacks.size() + layout.outputs.size() != total)
        return;
    for (Peer &peer : peers_) {
        if (!getsMeters(peer, now))
            continue;
        const bool all = peer.metersSent.size() != total;
        peer.metersSent.resize(total);
        std::vector<osc::Message> messages;
        size_t i = 0;
        for (Row row : { Row::Input, Row::Playback, Row::Output }) {
            const std::string address = "/meter/" + std::string(rowName(row)) + '/';
            for (size_t ch = 0; ch < layout.channels(row).size(); ++ch, ++i) {
                float &sent = peer.metersSent[i];
                const bool changed = std::abs(meters_[i] - sent) >= kMeterStep || (meters_[i] == 0.0f && sent != 0.0f);
                if (!all && !changed)
                    continue;
                sent = meters_[i];
                messages.push_back({ address + std::to_string(ch + 1), { sent } });
            }
        }
        peer.out->send(messages);
    }
}

void OscRemote::subscribe(Peer &peer, const osc::Message &message, qint64 nowMs)
{
    std::string pattern = "/";
    std::optional<quint16> port;
    for (const osc::Argument &argument : message.arguments) {
        if (const std::string *text = std::get_if<std::string>(&argument)) {
            pattern = *text;
            continue;
        }
        const double number = osc::number(argument).value_or(0.0);
        if (!(number >= 1024.0 && number <= 65535.0)) {
            error(peer, "A port is a number from 1024 to 65535.", message.address);
            return;
        }
        port = quint16(number);
    }
    if (!pattern.starts_with('/') || pattern.size() > osc::kMaxAddress) {
        error(peer, "Subscribe to an address that begins with /.", message.address);
        return;
    }
    if (!maySearch(peer, pattern))
        return;
    if (port && !peer.out->isDevice())
        peer.out->setPort(*port);
    switch (peer.out->subscribe(pattern, nowMs)) {
    case OscPeer::Subscribed::Yes: break;
    case OscPeer::Subscribed::Nothing: error(peer, "There is no such address now.", pattern); break;
    case OscPeer::Subscribed::TooMany: error(peer, "Too many subscriptions.", pattern); break;
    }
}

void OscRemote::handlePattern(Peer &peer, const osc::Message &message, qint64 nowMs)
{
    if (!maySearch(peer, message.address))
        return;
    std::vector<std::pair<int, OscForm>> matching;
    for (int i = 0; i < controls_.size(); ++i)
        for (OscForm form : { OscForm::Number, OscForm::Role })
            if (osc::matches(message.address, controls_.address(i, form)))
                matching.emplace_back(i, form);
    if (matching.empty()) {
        error(peer, "There is no such address.", message.address);
        return;
    }
    if (message.arguments.empty()) {
        for (const auto &[control, form] : matching)
            peer.out->ask(control, form);
        return;
    }
    const bool allowed = std::all_of(matching.begin(), matching.end(), [&](const auto &match) {
        const osc::Address &where = controls_[match.first];
        return where.unit == osc::Unit::Switch && where.id != kTalkback;
    });
    const auto value = osc::toValue(controls_[matching.front().first], message.arguments.front());
    if (!allowed || !value || message.arguments.size() > 1) {
        error(peer, "A pattern can only set switches, to 0 or 1, and not talkback.", message.address);
        return;
    }
    ++edits_;
    for (const auto &[control, form] : matching)
        setSwitch(peer, control, *value, edits_, nowMs);
}

void OscRemote::handleControl(Peer &peer, const osc::Message &message, qint64 nowMs)
{
    const std::optional<osc::Address> where = osc::parseAddress(message.address, roles_);
    const int control = where ? controls_.find(*where) : -1;
    if (control < 0) {
        // A hand may still be on a control that the new layout lacks.
        if (const auto dead = peer.dead.find(message.address); dead != peer.dead.end())
            dead->second = nowMs;
        error(peer, "There is no such address.", message.address);
        return;
    }
    const OscForm form =
        message.address == controls_.address(control, OscForm::Number) ? OscForm::Number : OscForm::Role;
    if (message.arguments.empty()) {
        peer.out->ask(control, form);
        return;
    }
    const std::optional<double> value =
        message.arguments.size() == 1 ? osc::toValue(*where, message.arguments.front()) : std::nullopt;
    if (!value) {
        error(peer, "The value has to be one number: " + std::string(rangeOf(*where)) + ".", message.address);
        return;
    }
    if (where->id == kTalkback) {
        talk(peer, control, *value != 0.0, nowMs);
    } else if (where->unit == osc::Unit::Switch) {
        setSwitch(peer, control, *value, ++edits_, nowMs);
    } else {
        const float given = float(*osc::number(message.arguments.front()));
        if (const auto dead = peer.dead.find(message.address); dead != peer.dead.end()) {
            if (nowMs - dead->second < kGestureMs) {
                dead->second = nowMs;
                peer.out->got(control, given, nowMs); // so that it hears where the control is
                return;
            }
            peer.dead.erase(dead);
        }
        move(peer, control, form, given, *value, nowMs);
    }
}

void OscRemote::setSwitch(Peer &peer, int control, double value, qint64 edit, qint64 nowMs)
{
    const ParamId id = controls_[control].id;
    if (engine_.mixer().get(id) == value) {
        peer.out->returned(control, float(value));
        return;
    }
    peer.out->got(control, float(value), nowMs);
    // As in the window: it would only have an effect later, by surprise.
    const bool forMain = id.kind == Kind::Dim || id.kind == Kind::Mono || id.kind == Kind::SpeakerB;
    if (forMain && value != 0.0 && roles_.main < 0) {
        error(peer, "No output pair is Main.", osc::addressOf(controls_[control]));
        return;
    }
    engine_.set(id, value, peer.origin, edit);
}

void OscRemote::talk(Peer &peer, int control, bool on, qint64 nowMs)
{
    // An echo must never open the microphone.
    if (on && !engine_.holdsTalk(peer.origin) && peer.out->wasSent(control, 1.0f, nowMs)) {
        peer.out->returned(control, 1.0f);
        return;
    }
    const bool echo = peer.out->wasSent(control, on, nowMs);
    peer.out->got(control, on, nowMs);
    if (on && (roles_.main < 0 || roles_.talkInput < 0))
        error(peer, "Talkback needs an output pair that is Main, and a talk input.", "/talkback/on");
    else if (on)
        engine_.holdTalk(peer.origin);
    else if (engine_.holdsTalk(peer.origin))
        letGo(peer.origin);
    else if (!echo) // "on" may have come from another port of the same device
        for (const Peer &other : peers_)
            if (other.out->address() == peer.out->address())
                letGo(other.origin);
}

void OscRemote::move(Peer &peer, int control, OscForm form, float given, double value, qint64 nowMs)
{
    const osc::Address &where = controls_[control];
    const double before = *engine_.mixer().get(where.id);
    const float shown = float(*osc::number(osc::toArgument(where, before)));
    const bool told = peer.out->isTold(control, form);
    Hand &hand = peer.hands[{ control, form }];

    if (sameOscValue(where.unit, given, shown)) {
        if (where.unit != osc::Unit::Db)
            hand.takeover.move(given, kStep, before, positionOf(where.id, before), nowMs);
        peer.out->returned(control, given);
        return;
    }
    if (peer.out->wasSent(control, given, nowMs)) {
        peer.out->returned(control, given);
        return;
    }

    const std::optional<float> known = peer.out->known(control);
    peer.out->got(control, given, nowMs);
    if (hand.edit == 0 || nowMs - hand.movedMs >= kGestureMs) {
        hand.edit = ++edits_;
        // The fader jumps from where the peer has seen it. If that is not where it is,
        // its groups are not to make that jump.
        if (told && known && !sameOscValue(where.unit, *known, shown))
            engine_.hold(where.id, osc::toValue(where, *known).value_or(before), peer.origin, hand.edit);
        // Nor any jump from an unknown place.
        else if (!told && where.unit != osc::Unit::Db && pickup_ == OscPickup::Never)
            engine_.hold(where.id, value, peer.origin, hand.edit);
    }
    hand.movedMs = nowMs;
    // Somebody has chosen a number in dB. All else are positions, which mean what they
    // say only if the fader was where the control is.
    if (where.unit != osc::Unit::Db && (pickup_ == OscPickup::Always || (pickup_ == OscPickup::Untold && !told))) {
        const Takeover::Result result =
            hand.takeover.move(given, kStep, before, positionOf(where.id, before), nowMs);
        if (result == Takeover::Result::Wait)
            peer.out->correct(control, form);
        if (result == Takeover::Result::Wait || result == Takeover::Result::Same)
            return;
    }
    engine_.set(where.id, value, peer.origin, hand.edit);
    hand.takeover.follow(*engine_.mixer().get(where.id));
}

void OscRemote::onChanged(const std::vector<Change> &changes)
{
    for (const Change &change : changes)
        for (osc::Unit unit : { osc::Unit::Position, osc::Unit::Db, osc::Unit::Pan, osc::Unit::Switch })
            if (const int control = controls_.find({ change.id, unit }); control >= 0)
                for (Peer &peer : peers_)
                    peer.out->changed(control);
    sendRounds(false);
}

// What hands move now is another control soon.
void OscRemote::endHands(Peer &peer, bool byRoleOnly, qint64 nowMs)
{
    std::erase_if(peer.dead, [&](const auto &dead) { return nowMs - dead.second >= kGestureMs; });
    std::erase_if(peer.hands, [&](const auto &entry) {
        const auto &[control, form] = entry.first;
        if (byRoleOnly && form != OscForm::Role)
            return false;
        if (nowMs - entry.second.movedMs < kGestureMs)
            peer.dead[controls_.address(control, form)] = entry.second.movedMs;
        return true;
    });
}

void OscRemote::onReset()
{
    const Mixer &mixer = engine_.mixer();
    std::vector<std::string> channels = channelsOf(mixer.layout());
    const bool sameLayout = channels == channels_;
    if (sameLayout && mixer.roles() == roles_) {
        for (Peer &peer : peers_)
            peer.out->askAll();
        sendRounds(false);
        return;
    }
    const qint64 now = clock_();
    for (Peer &peer : peers_)
        endHands(peer, sameLayout, now);
    channels_ = std::move(channels);
    roles_ = mixer.roles();
    controls_.set(mixer);
    for (Peer &peer : peers_)
        peer.out->restart();
    sendRounds(false);
}

void OscRemote::onRolesChanged()
{
    const Roles &roles = engine_.mixer().roles();
    if (roles == roles_)
        return;
    const qint64 now = clock_();
    for (Peer &peer : peers_)
        endHands(peer, true, now);
    roles_ = roles;
    controls_.set(engine_.mixer());
    for (Peer &peer : peers_)
        peer.out->renewRoles();
    sendRounds(false);
}

} // namespace hdsp
