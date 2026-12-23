// SPDX-License-Identifier: GPL-2.0-or-later
// The mixer's state and rules. Every control is a double; switches are 0 or 1.
#pragma once

#include "core/layout.h"
#include "core/param.h"

#include <array>
#include <compare>
#include <functional>
#include <optional>
#include <vector>

namespace hdsp {

struct Change {
    ParamId id;
    double value;
};

// One crosspoint in the card's own numbering, value 0..65535.
struct GainWrite {
    int src, dst, value;
    auto operator<=>(const GainWrite &) const = default;
};

// All of a strip's send to one output pair, to be put back later. That takes the
// partner's pan as well if the two are linked; its level is the same.
struct SendState {
    double level, pan;
    std::optional<double> partnerPan; // if linked
    bool operator==(const SendState &) const = default;
};

class Mixer {
public:
    explicit Mixer(Layout);

    const Layout &layout() const { return layout_; }

    // nullopt: no such control. A strip without a partner has no link.
    std::optional<double> get(const ParamId &) const;

    // Returns everything that changed, linked strips included; empty if
    // nothing did. Values are clamped, and rounded for switches. NaN and
    // infinities are ignored.
    std::vector<Change> set(const ParamId &, double value);

    // Sets one control like set, but moves nothing along with it. For a copy of
    // another mixer, which is told every change of that. True if it changed.
    bool store(const ParamId &, double value);

    // Matrix edit: sets the gain from a strip to one output channel and leaves
    // the pair's other side alone, by moving the send's level and pan.
    std::vector<Change> setCell(Row, int ch, int outCh, double gain);

    // nullopt: no such send.
    std::optional<SendState> send(Row, int ch, int pair) const;

    // Puts back exactly what send gave, without the partner's pan mirroring this
    // one. nullopt, and nothing has changed, if there is no such send, if a value
    // is not finite, or if the strips are no longer linked, or not linked, as they
    // were: then the state is about something else.
    std::optional<std::vector<Change>> restore(Row, int ch, int pair, const SendState &);

    // Level times pan side, before mute and output level. 0 if no such cell.
    double cell(Row, int ch, int outCh) const;

    // Whether mute and solo let the strip through. Outputs have neither.
    bool audible(Row, int ch) const;

    // Every crosspoint, in the card's numbering.
    std::vector<GainWrite> gains() const;

    // Replaces the whole state with what the card plays now. read gives the
    // hardware value of a crosspoint.
    void adopt(const std::function<int(int src, int dst)> &read);

    // Every control with its value.
    std::vector<Change> all() const;

private:
    struct Source {
        int hw; // index into the card's mixer, playback offset included
        double mute = 0.0;
        double solo = 0.0;
    };
    struct Send {
        double level = 0.0;
        double pan = 0.0;
    };

    void reset();
    const std::vector<Channel> &strips(Row) const;
    size_t sourceIndex(Row, int ch) const;
    const double *find(const ParamId &) const;
    bool assign(const ParamId &, double value, std::vector<Change> &changes);
    bool linked(Row, int ch) const;
    bool anySolo() const;
    bool audible(const Source &, bool anySolo) const;

    Layout layout_;
    std::vector<Source> sources_; // inputs, then playbacks
    std::vector<Send> sends_;     // layout_.pairs.size() per source
    std::vector<double> outputs_;
    std::array<std::vector<double>, 3> links_; // by Row, one per whole strip pair
    double muteMaster_ = 1.0;
    double soloMaster_ = 1.0;
};

} // namespace hdsp
