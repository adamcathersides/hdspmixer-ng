// SPDX-License-Identifier: GPL-2.0-or-later
// The mixer's state and rules. Every control is a double; switches are 0 or 1.
#pragma once

#include "core/layout.h"
#include "core/param.h"

#include <array>
#include <compare>
#include <functional>
#include <optional>
#include <set>
#include <vector>

namespace hdsp {

struct Change {
    ParamId id;
    double value;
    double before = 0.0; // the old value; set by Mixer, never sent
};

struct Strip {
    Row row;
    int ch;
    auto operator<=>(const Strip &) const = default;
};

// Of an output pair.
enum class Role { None, Main, SpeakerB, Phones1, Phones2, Phones3, Phones4 };

// What outputs and an input are used for: output pairs and a strip, -1 for none.
struct Roles {
    int main = -1, speakerB = -1;
    std::array<int, 4> phones{ -1, -1, -1, -1 };
    int talkInput = -1;
    // Whether the monitor switches are for this pair. Without Main, Speaker B is a
    // pair like any other.
    bool isMonitor(int pair) const { return main >= 0 && (pair == main || pair == speakerB); }
    bool operator==(const Roles &) const = default;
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

// The value as Mixer stores it: clamped, and rounded for switches. It must be finite.
double limited(Kind, double value);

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

    // The strips of each mute group. While the switch of a group is on, they are muted,
    // whatever their own mute says. Linked strips are in the groups of both.
    void setMuteGroups(const std::array<std::set<Strip>, kGroups> &);

    // By its own switch or a group's. Whether that counts is up to the master switch.
    bool muted(Row, int ch) const;

    // Whether mute and solo let the strip through. Outputs have neither.
    bool audible(Row, int ch) const;

    const Roles &roles() const { return roles_; }

    // What the card lacks becomes -1, and so does a pair that has a role already,
    // in the order of declaration. True if anything changed.
    bool setRoles(const Roles &);

    // Every crosspoint, in the card's numbering. The roles and monitor switches
    // count here only: cell and audible know nothing of them.
    std::vector<GainWrite> gains() const;

    // Replaces the mix with what the card plays now. read gives the hardware value
    // of a crosspoint. So that gains gives the same, dim, mono, speaker B,
    // talkback and the mute groups go off, and speaker B loses its role unless its pair
    // is silent. The other roles, the levels and the other groups' switches stay. A send whose sides add
    // up to more than kMaxLevel gets quieter, never louder; of what gains gives,
    // that can only be the talk input's to the phones during talkback.
    void adopt(const std::function<int(int src, int dst)> &read);

    // The same, but the output levels stay where sends can make what the card plays
    // with them. Main's becomes 1, and that of a silent Speaker B is as much lower as
    // it was, because it plays Main's sends. Those of the phones stay in any case,
    // because talkback is as loud as they let it: what no send can make then looks
    // quieter than it is, never louder.
    void adoptKeepingOutputs(const std::function<int(int src, int dst)> &read);

    // The same, but dim, mono, the Speaker B switch, the roles, and the output levels
    // of Main and Speaker B stay as they are: the sends become those that make what
    // the card plays with them. If no sends do, these output levels become 1, and if
    // that is not enough, this is adopt. Talkback and the mute groups go off in any case.
    void adoptKeepingSwitches(const std::function<int(int src, int dst)> &read);

    // Takes over the sends that are heard at another speed of the same card, by their
    // hardware numbers. What is adopted next has them where the output is off, or so
    // low that the card does not tell them.
    void takeSends(const Mixer &before);

    // Every control with its value, those of the mix first.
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
    // The controls that are not part of the mix
    struct Monitor {
        double dim = 0.0;
        double dimLevel = 0.1;
        double mono = 0.0;
        double speakerB = 0.0;
        double talkback = 0.0;
        double talkbackLevel = 1.0;
        std::array<double, kGroups> faderGroups{ 1.0, 1.0, 1.0, 1.0 };
        std::array<double, kGroups> soloGroups = faderGroups;
        std::array<double, kGroups> muteGroups{}; // these silence something
    };

    void resetMix();
    std::vector<int> adoptAndTell(const std::function<int(int src, int dst)> &read);
    void fitOutputsTo(const std::vector<int> &card, const Mixer &before);
    bool fitMainTo(const std::vector<int> &card, const std::vector<GainWrite> &plain);
    const std::vector<Channel> &strips(Row) const;
    size_t sourceIndex(Row, int ch) const;
    const double *find(const ParamId &) const;
    bool assign(const ParamId &, double value, std::vector<Change> &changes);
    bool linked(Row, int ch) const;
    bool anySolo() const;
    bool muted(size_t source) const;
    bool audible(size_t source, bool anySolo) const;

    Layout layout_;
    std::vector<Source> sources_; // inputs, then playbacks
    std::vector<unsigned> muteGroupsOf_; // by source, a bit for each it is in
    std::vector<Send> sends_;     // layout_.pairs.size() per source
    std::vector<double> outputs_;
    std::array<std::vector<double>, 3> links_; // by Row, one per whole strip pair
    double muteMaster_ = 1.0;
    double soloMaster_ = 1.0;
    Monitor monitor_;
    Roles roles_;
};

} // namespace hdsp
