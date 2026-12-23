// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/mixer.h"

#include "core/gain.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace hdsp {
namespace {

constexpr double kMaxOutput = 1.0;
constexpr double kHwUnity = 32768.0;
// Far below one hardware step; absorbs the rounding of level * pan.
constexpr double kSameGain = 1e-12;

double limited(Kind kind, double value)
{
    switch (kind) {
    case Kind::SendLevel: return std::clamp(value, 0.0, kMaxLevel);
    case Kind::SendPan: return std::clamp(value, 0.0, 1.0);
    case Kind::OutputLevel: return std::clamp(value, 0.0, kMaxOutput);
    case Kind::Mute:
    case Kind::Solo:
    case Kind::Link:
    case Kind::MuteMaster:
    case Kind::SoloMaster: break;
    }
    return value >= 0.5 ? 1.0 : 0.0;
}

double defaultPan(int ch)
{
    return ch % 2;
}

} // namespace

Mixer::Mixer(Layout layout)
    : layout_(std::move(layout))
{
    reset();
}

void Mixer::reset()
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
    if (id.kind == Kind::MuteMaster)
        return &muteMaster_;
    if (id.kind == Kind::SoloMaster)
        return &soloMaster_;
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
    stored = value;
    changes.push_back({ id, value });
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
        changes.push_back({ partner, value });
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
    if (id.kind == Kind::MuteMaster || id.kind == Kind::SoloMaster || !linked(id.row, id.ch))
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

bool Mixer::audible(const Source &source, bool anySolo) const
{
    const bool mute = source.mute != 0.0, solo = source.solo != 0.0;
    const bool muteMaster = muteMaster_ != 0.0, soloMaster = soloMaster_ != 0.0;
    const bool silent =
        (muteMaster && mute && !(solo && soloMaster)) || (soloMaster && anySolo && !solo);
    return !silent;
}

bool Mixer::audible(Row row, int ch) const
{
    if (ch < 0 || size_t(ch) >= strips(row).size())
        return false;
    return row == Row::Output || audible(sources_[sourceIndex(row, ch)], anySolo());
}

std::vector<GainWrite> Mixer::gains() const
{
    const size_t pairs = layout_.pairs.size();
    const bool solo = anySolo();
    std::vector<GainWrite> writes;
    writes.reserve(sends_.size() * 2);
    for (size_t s = 0; s < sources_.size(); ++s) {
        const Source &source = sources_[s];
        const bool on = audible(source, solo);
        for (size_t p = 0; p < pairs; ++p) {
            const Send &send = sends_[s * pairs + p];
            const auto [hwLeft, hwRight] = layout_.pairs[p];
            const int left = on ? crosspoint(send.level, outputs_[2 * p], 1.0 - send.pan) : 0;
            const int right = on ? crosspoint(send.level, outputs_[2 * p + 1], send.pan) : 0;
            writes.push_back({ source.hw, hwLeft, left });
            writes.push_back({ source.hw, hwRight, right });
        }
    }
    return writes;
}

void Mixer::adopt(const std::function<int(int src, int dst)> &read)
{
    reset();
    const size_t pairs = layout_.pairs.size();
    for (size_t s = 0; s < sources_.size(); ++s) {
        for (size_t p = 0; p < pairs; ++p) {
            const double left = std::max(0, read(sources_[s].hw, layout_.pairs[p].hwLeft));
            const double right = std::max(0, read(sources_[s].hw, layout_.pairs[p].hwRight));
            const double sum = left + right;
            if (sum > 0.0)
                sends_[s * pairs + p] = { std::min(sum / kHwUnity, kMaxLevel), right / sum };
        }
    }
}

std::vector<Change> Mixer::all() const
{
    std::vector<Change> values;
    values.reserve(sends_.size() * 2 + sources_.size() * 3 + outputs_.size() * 2 + 2);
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
    return values;
}

} // namespace hdsp
