// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/mixer.h"

#include "core/gain.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <utility>

namespace hdsp {
namespace {

constexpr double kMaxOutput = 1.0;
// Below this, what the card holds is too coarse to tell the level before dim and
// the output fader.
constexpr double kMinToUndo = 0.001;

double defaultPan(int ch)
{
    return ch % 2;
}

} // namespace

double limited(Kind kind, double value)
{
    switch (kind) {
    case Kind::SendLevel: return std::clamp(value, 0.0, kMaxLevel);
    case Kind::SendPan: return std::clamp(value, 0.0, 1.0);
    case Kind::OutputLevel: return std::clamp(value, 0.0, kMaxOutput);
    case Kind::DimLevel:
    case Kind::TalkbackLevel: return std::clamp(value, 0.0, 1.0);
    case Kind::Mute:
    case Kind::Solo:
    case Kind::Link:
    case Kind::MuteMaster:
    case Kind::SoloMaster:
    case Kind::Dim:
    case Kind::Mono:
    case Kind::SpeakerB:
    case Kind::Talkback:
    case Kind::FaderGroup:
    case Kind::MuteGroup:
    case Kind::SoloGroup: break;
    }
    return value >= 0.5 ? 1.0 : 0.0;
}

Mixer::Mixer(Layout layout)
    : layout_(std::move(layout))
{
    resetMix();
    muteGroupsOf_.assign(sources_.size(), 0);
}

void Mixer::resetMix()
{
    const size_t pairs = layout_.pairs.size();
    sources_.clear();
    sends_.clear();
    for (Row row : { Row::Input, Row::Playback }) {
        const int offset = row == Row::Playback ? layout_.playbackOffset : 0;
        const std::vector<Channel> &channels = strips(row);
        for (size_t ch = 0; ch < channels.size(); ++ch) {
            sources_.push_back({ offset + channels[ch].hw });
            sends_.insert(sends_.end(), pairs, Send{ 0.0, defaultPan(int(ch)) });
        }
    }
    outputs_.assign(layout_.outputs.size(), kMaxOutput);
    for (Row row : { Row::Input, Row::Playback, Row::Output })
        links_[size_t(row)].assign(strips(row).size() / 2, 0.0);
    muteMaster_ = soloMaster_ = 1.0;
}

const std::vector<Channel> &Mixer::strips(Row row) const
{
    switch (row) {
    case Row::Input: return layout_.inputs;
    case Row::Playback: return layout_.playbacks;
    case Row::Output: break;
    }
    return layout_.outputs;
}

size_t Mixer::sourceIndex(Row row, int ch) const
{
    return size_t(ch) + (row == Row::Playback ? layout_.inputs.size() : 0);
}

// Where a control is stored, or null if there is no such control.
const double *Mixer::find(const ParamId &id) const
{
    if (!isValid(id))
        return nullptr;
    switch (id.kind) {
    case Kind::MuteMaster: return &muteMaster_;
    case Kind::SoloMaster: return &soloMaster_;
    case Kind::Dim: return &monitor_.dim;
    case Kind::DimLevel: return &monitor_.dimLevel;
    case Kind::Mono: return &monitor_.mono;
    case Kind::SpeakerB: return &monitor_.speakerB;
    case Kind::Talkback: return &monitor_.talkback;
    case Kind::TalkbackLevel: return &monitor_.talkbackLevel;
    case Kind::FaderGroup: return &monitor_.faderGroups[size_t(id.ch)];
    case Kind::MuteGroup: return &monitor_.muteGroups[size_t(id.ch)];
    case Kind::SoloGroup: return &monitor_.soloGroups[size_t(id.ch)];
    default: break; // a strip's, below
    }
    if (size_t(id.ch) >= strips(id.row).size() || size_t(id.pair) >= layout_.pairs.size())
        return nullptr;

    if (id.kind == Kind::OutputLevel)
        return &outputs_[id.ch];
    if (id.kind == Kind::Link) {
        const std::vector<double> &links = links_[size_t(id.row)];
        const size_t pair = size_t(id.ch) / 2;
        return pair < links.size() ? &links[pair] : nullptr;
    }

    const size_t source = sourceIndex(id.row, id.ch);
    if (id.kind == Kind::Mute)
        return &sources_[source].mute;
    if (id.kind == Kind::Solo)
        return &sources_[source].solo;
    const Send &send = sends_[source * layout_.pairs.size() + size_t(id.pair)];
    return id.kind == Kind::SendLevel ? &send.level : &send.pan;
}

std::optional<double> Mixer::get(const ParamId &id) const
{
    const double *value = find(id);
    return value ? std::optional(*value) : std::nullopt;
}

// Stores one value as it is; the control must exist.
bool Mixer::assign(const ParamId &id, double value, std::vector<Change> &changes)
{
    double &stored = const_cast<double &>(*find(id));
    if (stored == value)
        return false;
    changes.push_back({ id, value, stored });
    stored = value;
    return true;
}

bool Mixer::linked(Row row, int ch) const
{
    return get({ Kind::Link, row, ch }) == 1.0;
}

std::vector<Change> Mixer::set(const ParamId &id, double value)
{
    std::vector<Change> changes;
    if (!find(id) || !std::isfinite(value))
        return changes;
    value = limited(id.kind, value);

    ParamId partner = id;
    partner.ch ^= 1;

    if (id.kind == Kind::Link) {
        // Both strips share the stored value, so assign reports only one.
        if (!assign(id, value, changes))
            return changes;
        changes.push_back({ partner, value, changes.front().before });
        if (value == 0.0)
            return changes;
        const int odd = id.ch & ~1; // the odd strip in 1-based numbering
        if (id.row == Row::Output) {
            assign({ Kind::OutputLevel, id.row, odd + 1 }, outputs_[odd], changes);
            return changes;
        }
        for (int pair = 0; pair < int(layout_.pairs.size()); ++pair)
            assign({ Kind::SendLevel, id.row, odd + 1, pair },
                   *find({ Kind::SendLevel, id.row, odd, pair }), changes);
        return changes;
    }

    assign(id, value, changes);
    if (!isStripControl(id.kind) || !linked(id.row, id.ch))
        return changes;
    if (id.kind != Kind::SendPan)
        assign(partner, value, changes);
    else if (1.0 - *find(partner) != value) // not merely rounded differently
        assign(partner, 1.0 - value, changes);
    return changes;
}

bool Mixer::store(const ParamId &id, double value)
{
    std::vector<Change> changes;
    return find(id) && std::isfinite(value) && assign(id, limited(id.kind, value), changes);
}

double Mixer::cell(Row row, int ch, int outCh) const
{
    if (outCh < 0)
        return 0.0;
    const double *level = find({ Kind::SendLevel, row, ch, outCh / 2 });
    const double *pan = find({ Kind::SendPan, row, ch, outCh / 2 });
    if (!level || !pan)
        return 0.0;
    return *level * (outCh % 2 ? *pan : 1.0 - *pan);
}

std::vector<Change> Mixer::setCell(Row row, int ch, int outCh, double gain)
{
    if (outCh < 0 || !std::isfinite(gain))
        return {};
    const ParamId levelId{ Kind::SendLevel, row, ch, outCh / 2 };
    const ParamId panId{ Kind::SendPan, row, ch, outCh / 2 };
    if (!find(levelId))
        return {};

    const double other = cell(row, ch, outCh ^ 1);
    gain = std::clamp(gain, 0.0, kMaxLevel - other);

    double level = *find(levelId);
    double pan = *find(panId);
    if (std::abs(gain - cell(row, ch, outCh)) > kSameGain) {
        level = gain + other;
        if (level > 0.0)
            pan = (outCh % 2 ? gain : other) / level;
    }

    std::vector<Change> changes = set(levelId, level);
    // Setting the pan as it is would still turn a linked partner's over.
    if (pan != *find(panId)) {
        const std::vector<Change> panChanges = set(panId, pan);
        changes.insert(changes.end(), panChanges.begin(), panChanges.end());
    }
    return changes;
}

std::optional<SendState> Mixer::send(Row row, int ch, int pair) const
{
    const double *level = find({ Kind::SendLevel, row, ch, pair });
    if (!level)
        return std::nullopt;
    SendState state{ *level, *find({ Kind::SendPan, row, ch, pair }), std::nullopt };
    if (linked(row, ch))
        state.partnerPan = *find({ Kind::SendPan, row, ch ^ 1, pair });
    return state;
}

std::optional<std::vector<Change>> Mixer::restore(Row row, int ch, int pair, const SendState &state)
{
    const ParamId level{ Kind::SendLevel, row, ch, pair }, pan{ Kind::SendPan, row, ch, pair };
    if (!find(level) || !std::isfinite(state.level) || !std::isfinite(state.pan)
        || !std::isfinite(state.partnerPan.value_or(0.0)) || state.partnerPan.has_value() != linked(row, ch))
        return std::nullopt;
    std::vector<Change> changes;
    assign(level, limited(level.kind, state.level), changes);
    assign(pan, limited(pan.kind, state.pan), changes);
    if (state.partnerPan) {
        assign({ level.kind, row, ch ^ 1, pair }, limited(level.kind, state.level), changes);
        assign({ pan.kind, row, ch ^ 1, pair }, limited(pan.kind, *state.partnerPan), changes);
    }
    return changes;
}

bool Mixer::anySolo() const
{
    return std::any_of(sources_.begin(), sources_.end(),
                       [](const Source &s) { return s.solo != 0.0; });
}

void Mixer::setMuteGroups(const std::array<std::set<Strip>, kGroups> &groups)
{
    std::fill(muteGroupsOf_.begin(), muteGroupsOf_.end(), 0);
    for (size_t group = 0; group < groups.size(); ++group)
        for (const Strip &strip : groups[group])
            if (find({ Kind::Mute, strip.row, strip.ch }))
                muteGroupsOf_[sourceIndex(strip.row, strip.ch)] |= 1u << group;
}

bool Mixer::muted(size_t source) const
{
    if (sources_[source].mute != 0.0)
        return true;
    const size_t inputs = layout_.inputs.size();
    const Row row = source < inputs ? Row::Input : Row::Playback;
    const int ch = int(source < inputs ? source : source - inputs);
    unsigned groups = muteGroupsOf_[source];
    if (linked(row, ch))
        groups |= muteGroupsOf_[sourceIndex(row, ch ^ 1)];
    for (size_t group = 0; group < monitor_.muteGroups.size(); ++group)
        if (groups & 1u << group && monitor_.muteGroups[group] != 0.0)
            return true;
    return false;
}

bool Mixer::muted(Row row, int ch) const
{
    return find({ Kind::Mute, row, ch }) && muted(sourceIndex(row, ch));
}

bool Mixer::audible(size_t source, bool anySolo) const
{
    const bool mute = muted(source), solo = sources_[source].solo != 0.0;
    const bool muteMaster = muteMaster_ != 0.0, soloMaster = soloMaster_ != 0.0;
    const bool silent =
        (muteMaster && mute && !(solo && soloMaster)) || (soloMaster && anySolo && !solo);
    return !silent;
}

bool Mixer::audible(Row row, int ch) const
{
    if (ch < 0 || size_t(ch) >= strips(row).size())
        return false;
    return row == Row::Output || audible(sourceIndex(row, ch), anySolo());
}

bool Mixer::setRoles(const Roles &wanted)
{
    Roles roles = wanted;
    std::vector<int> taken;
    const auto check = [&](int &pair) {
        if (pair < 0 || size_t(pair) >= layout_.pairs.size()
            || std::find(taken.begin(), taken.end(), pair) != taken.end())
            pair = -1;
        else
            taken.push_back(pair);
    };
    check(roles.main);
    check(roles.speakerB);
    for (int &pair : roles.phones)
        check(pair);
    if (roles.talkInput < 0 || size_t(roles.talkInput) >= layout_.inputs.size())
        roles.talkInput = -1;
    return std::exchange(roles_, roles) != roles;
}

std::vector<GainWrite> Mixer::gains() const
{
    const size_t pairs = layout_.pairs.size();
    const bool solo = anySolo();
    const bool talkback = monitor_.talkback != 0.0, mono = monitor_.mono != 0.0;
    const double dim = talkback || monitor_.dim != 0.0 ? monitor_.dimLevel : 1.0;
    const bool hasB = roles_.main >= 0 && roles_.speakerB >= 0;
    const bool playsB = hasB && monitor_.speakerB != 0.0;
    std::vector<GainWrite> writes;
    writes.reserve(sends_.size() * 2);
    for (size_t s = 0; s < sources_.size(); ++s) {
        const Source &source = sources_[s];
        const bool on = audible(s, solo);
        for (size_t p = 0; p < pairs; ++p) {
            const bool isB = hasB && int(p) == roles_.speakerB;
            const bool isMonitor = isB || int(p) == roles_.main;
            // Speaker B plays Main's sends.
            const Send &send = sends_[s * pairs + (isB ? size_t(roles_.main) : p)];
            const auto [hwLeft, hwRight] = layout_.pairs[p];
            const double outLeft = outputs_[2 * p], outRight = outputs_[2 * p + 1];
            int left = 0, right = 0;
            if (on && (!isMonitor || isB == playsB)) {
                const double factor = isMonitor ? dim : 1.0;
                const bool both = isMonitor && mono;
                left = crosspoint(send.level, outLeft * factor, both ? 0.5 : 1.0 - send.pan);
                right = crosspoint(send.level, outRight * factor, both ? 0.5 : send.pan);
            }
            // The inputs are the first sources.
            if (talkback && int(s) == roles_.talkInput
                && std::find(roles_.phones.begin(), roles_.phones.end(), int(p)) != roles_.phones.end()) {
                left = std::max(left, crosspoint(monitor_.talkbackLevel, outLeft, 1.0));
                right = std::max(right, crosspoint(monitor_.talkbackLevel, outRight, 1.0));
            }
            writes.push_back({ source.hw, hwLeft, left });
            writes.push_back({ source.hw, hwRight, right });
        }
    }
    return writes;
}

void Mixer::adopt(const std::function<int(int src, int dst)> &read)
{
    resetMix();
    monitor_.dim = monitor_.mono = monitor_.speakerB = monitor_.talkback = 0.0;
    monitor_.muteGroups = {};
    const size_t pairs = layout_.pairs.size();
    for (size_t s = 0; s < sources_.size(); ++s) {
        for (size_t p = 0; p < pairs; ++p) {
            const double left = std::max(0, read(sources_[s].hw, layout_.pairs[p].hwLeft));
            const double right = std::max(0, read(sources_[s].hw, layout_.pairs[p].hwRight));
            const double sum = left + right;
            if (sum <= 0.0)
                continue;
            sends_[s * pairs + p] = { std::min(sum / kHwUnity, kMaxLevel), right / sum };
            if (int(p) == roles_.speakerB)
                roles_.speakerB = -1; // it would be silent
        }
    }
}

// Returns what the card has, in the order of gains.
std::vector<int> Mixer::adoptAndTell(const std::function<int(int src, int dst)> &read)
{
    std::vector<int> card;
    adopt([&](int src, int dst) {
        card.push_back(std::max(0, read(src, dst)));
        return card.back();
    });
    return card;
}

void Mixer::adoptKeepingOutputs(const std::function<int(int src, int dst)> &read)
{
    const Mixer before = *this;
    fitOutputsTo(adoptAndTell(read), before);
}

void Mixer::adoptKeepingSwitches(const std::function<int(int src, int dst)> &read)
{
    const Mixer before = *this;
    const Monitor &monitor = before.monitor_;
    const Roles &roles = before.roles_;
    const std::vector<double> &outputs = before.outputs_;
    const std::vector<int> card = adoptAndTell(read);
    if (roles.main < 0) {
        fitOutputsTo(card, before);
        return;
    }

    Mixer kept = *this;
    kept.roles_ = roles;
    kept.monitor_.dim = monitor.dim;
    kept.monitor_.mono = monitor.mono;
    kept.monitor_.speakerB = monitor.speakerB;
    Mixer withOutputs = kept;
    for (int pair : { roles.main, roles.speakerB })
        for (int out = 2 * pair; pair >= 0 && out < 2 * pair + 2; ++out)
            withOutputs.outputs_[size_t(out)] = outputs[size_t(out)];
    for (Mixer *mixer : { &withOutputs, &kept }) {
        if (mixer->fitMainTo(card, gains())) {
            *this = std::move(*mixer);
            break;
        }
    }
    fitOutputsTo(card, before);
}

void Mixer::takeSends(const Mixer &before)
{
    const size_t pairs = layout_.pairs.size(), pairsBefore = before.layout_.pairs.size();
    const bool solo = before.anySolo();
    for (size_t s = 0; s < sources_.size(); ++s) {
        for (size_t from = 0; from < before.sources_.size(); ++from) {
            const Source &source = before.sources_[from];
            if (source.hw != sources_[s].hw || !before.audible(from, solo))
                continue;
            for (size_t p = 0; p < pairs; ++p)
                for (size_t q = 0; q < pairsBefore; ++q)
                    if (layout_.pairs[p].hwLeft == before.layout_.pairs[q].hwLeft
                        && !before.roles_.isMonitor(int(q)))
                        sends_[s * pairs + p] = before.sends_[from * pairsBefore + q];
        }
    }
}

// After adopt has made the sends for outputs at 1, puts the output levels from before
// back and makes the sends for them, but not for Main and Speaker B. If Main's level is
// in its sends now, a Speaker B that does not play keeps its distance to Main: nobody
// hears it now, but it would be too loud as soon as it is switched on.
void Mixer::fitOutputsTo(const std::vector<int> &card, const Mixer &before)
{
    const size_t pairs = layout_.pairs.size();
    const bool solo = before.anySolo();
    const std::array<int, 4> &phones = before.roles_.phones;
    const size_t main = 2 * size_t(before.roles_.main), b = 2 * size_t(before.roles_.speakerB);
    if (before.roles_.main >= 0 && before.roles_.speakerB >= 0
        && roles_.speakerB == before.roles_.speakerB && monitor_.speakerB == 0.0
        && outputs_[main] == 1.0 && outputs_[main + 1] == 1.0) {
        for (size_t side : { 0, 1 }) {
            const double was = before.outputs_[main + side], level = before.outputs_[b + side];
            outputs_[b + side] = was > 0.0 ? std::min(level / was, 1.0) : level;
        }
    }
    for (size_t p = 0; p < pairs; ++p) {
        const double outLeft = before.outputs_[2 * p], outRight = before.outputs_[2 * p + 1];
        if (before.roles_.isMonitor(int(p)) || (outLeft == 1.0 && outRight == 1.0))
            continue;
        const bool low = std::min(outLeft, outRight) < kMinToUndo;
        std::vector<Send> fitted;
        bool fits = true;
        for (size_t s = 0; s < sources_.size(); ++s) {
            const size_t at = 2 * (s * pairs + p);
            // How far a send is from what the card plays
            const auto error = [&](const Send &send, double left, double right) {
                return std::max(std::abs(crosspoint(send.level, left, 1.0 - send.pan) - card[at]),
                                std::abs(crosspoint(send.level, right, send.pan) - card[at + 1]));
            };
            const Send &plain = sends_[s * pairs + p], &was = before.sends_[s * pairs + p];
            Send send = plain;
            if (low && was.level > 0.0 && before.audible(s, solo)
                && error(was, outLeft, outRight) <= 1) {
                send = was;
            } else if ((outLeft > 0.0 || card[at] == 0) && (outRight > 0.0 || card[at + 1] == 0)) {
                const double left = card[at] > 0 ? card[at] / (kHwUnity * outLeft) : 0.0;
                const double right = card[at + 1] > 0 ? card[at + 1] / (kHwUnity * outRight) : 0.0;
                const double sum = left + right;
                if (sum > 0.0)
                    send = { std::min(sum, kMaxLevel), right / sum };
            } // else the card plays although the output is off: no level makes that
            fits = fits && error(send, outLeft, outRight) <= std::max(1, error(plain, 1.0, 1.0));
            fitted.push_back(send);
        }
        if (!fits && std::find(phones.begin(), phones.end(), int(p)) == phones.end())
            continue;
        outputs_[2 * p] = outLeft;
        outputs_[2 * p + 1] = outRight;
        for (size_t s = 0; s < sources_.size(); ++s)
            sends_[s * pairs + p] = fitted[s];
    }
}

// Makes Main's sends such that the pair that plays them has the card's gains with
// the present switches and output levels. card and plain, which is what adopt makes
// of it, are in the order of gains. False if there are no such sends.
bool Mixer::fitMainTo(const std::vector<int> &card, const std::vector<GainWrite> &plain)
{
    const size_t pairs = layout_.pairs.size();
    const size_t main = size_t(roles_.main);
    const bool playsB = monitor_.speakerB != 0.0 && roles_.speakerB >= 0;
    const size_t playing = playsB ? size_t(roles_.speakerB) : main;
    const double dim = monitor_.dim != 0.0 ? monitor_.dimLevel : 1.0;
    const double outLeft = outputs_[2 * playing] * dim, outRight = outputs_[2 * playing + 1] * dim;
    if (dim < kMinToUndo || (outLeft > 0.0 && outLeft < kMinToUndo)
        || (outRight > 0.0 && outRight < kMinToUndo))
        return false;

    for (size_t s = 0; s < sources_.size(); ++s) {
        Send &send = sends_[s * pairs + main];
        if (playsB) // Main's own are 0, or the check below fails
            std::swap(send, sends_[s * pairs + playing]);
        const size_t at = 2 * (s * pairs + playing);
        double left = outLeft > 0.0 ? card[at] / (kHwUnity * outLeft) : 0.0;
        double right = outRight > 0.0 ? card[at + 1] / (kHwUnity * outRight) : 0.0;
        if (monitor_.mono != 0.0) // both are the same; the louder side tells it better
            left = right = outLeft >= outRight ? left : right;
        const double sum = left + right;
        send.level = std::min(sum, kMaxLevel);
        if (sum > 0.0)
            send.pan = right / sum;
    }

    // Plain adoption cannot hold everything either.
    const std::vector<GainWrite> now = gains();
    for (size_t i = 0; i < card.size(); ++i)
        if (std::abs(now[i].value - card[i]) > std::max(1, std::abs(plain[i].value - card[i])))
            return false;
    return true;
}

std::vector<Change> Mixer::all() const
{
    std::vector<Change> values;
    values.reserve(sends_.size() * 2 + sources_.size() * 3 + outputs_.size() * 2 + 8 + 3 * kGroups);
    const auto add = [&](const ParamId &id) {
        if (const double *value = find(id))
            values.push_back({ id, *value });
    };
    for (Row row : { Row::Input, Row::Playback }) {
        for (int ch = 0; ch < int(strips(row).size()); ++ch) {
            for (int pair = 0; pair < int(layout_.pairs.size()); ++pair) {
                add({ Kind::SendLevel, row, ch, pair });
                add({ Kind::SendPan, row, ch, pair });
            }
            add({ Kind::Mute, row, ch });
            add({ Kind::Solo, row, ch });
            add({ Kind::Link, row, ch });
        }
    }
    for (int ch = 0; ch < int(outputs_.size()); ++ch) {
        add({ Kind::OutputLevel, Row::Output, ch });
        add({ Kind::Link, Row::Output, ch });
    }
    add({ Kind::MuteMaster });
    add({ Kind::SoloMaster });
    for (Kind kind : { Kind::Dim, Kind::DimLevel, Kind::Mono, Kind::SpeakerB, Kind::Talkback,
                       Kind::TalkbackLevel })
        add({ kind });
    for (Kind kind : { Kind::FaderGroup, Kind::MuteGroup, Kind::SoloGroup })
        for (int group = 0; group < kGroups; ++group)
            add({ kind, {}, group });
    return values;
}

} // namespace hdsp
