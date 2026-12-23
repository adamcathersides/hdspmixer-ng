// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/groups.h"

#include <QtTest>

#include <map>

using namespace hdsp;
using enum Kind;
using enum Row;

namespace {

using Values = std::map<std::string, double>;

Mixer mixer()
{
    return Mixer(*layoutFor(CardType::H9652, Speed::Single));
}

std::set<Strip> &group(Groups &g, GroupKind kind, int number)
{
    return g.members[size_t(kind)][size_t(number)];
}

// followers with the present values as base, as path -> value.
Values follow(const Mixer &m, const Groups &g, const ParamId &id, double value)
{
    const auto base = [&](const ParamId &p) { return m.get(p).value(); };
    Values out;
    const std::vector<Change> changes = followers(m, g, id, value, base);
    for (const Change &c : changes)
        out[toPath(c.id)] = c.value;
    if (out.size() != changes.size())
        out["twice"] = 0.0;
    return out;
}

} // namespace

class TestGroups : public QObject
{
    Q_OBJECT
private slots:
    void sendLevelMovesInputAndPlaybackSendsToTheSamePair()
    {
        Mixer m = mixer();
        m.set({ SendLevel, Input, 0, 1 }, 1.0);
        m.set({ SendLevel, Input, 2, 1 }, 0.5);
        m.set({ SendLevel, Playback, 3, 1 }, 0.25);
        Groups g;
        group(g, GroupKind::Fader, 0) = { { Input, 0 }, { Input, 2 }, { Playback, 3 }, { Output, 4 } };
        QCOMPARE(follow(m, g, { SendLevel, Input, 0, 1 }, 0.5),
                 (Values{ { "/input/3/send/2/level", 0.25 }, { "/playback/4/send/2/level", 0.125 } }));
    }

    void outputLevelMovesOtherOutputs()
    {
        Mixer m = mixer();
        m.set({ OutputLevel, Output, 1 }, 0.5);
        Groups g;
        group(g, GroupKind::Fader, 1) = { { Output, 0 }, { Output, 1 }, { Input, 2 } };
        QCOMPARE(follow(m, g, { OutputLevel, Output, 0 }, 0.5),
                 (Values{ { "/output/2/level", 0.25 } }));
    }

    void ratioIsToTheStartOfTheGesture()
    {
        const Mixer m = mixer();
        Groups g;
        group(g, GroupKind::Fader, 0) = { { Input, 0 }, { Input, 1 } };
        const ParamId first{ SendLevel, Input, 0, 0 };
        const auto base = [&](const ParamId &p) { return p == first ? 1.0 : 0.25; };
        for (const auto &[value, expected] : { std::pair{ 0.0, 0.0 }, { 0.5, 0.125 }, { 1.0, 0.25 } }) {
            const std::vector<Change> changes = followers(m, g, first, value, base);
            QCOMPARE(changes.size(), size_t(1));
            QCOMPARE(changes[0].id, (ParamId{ SendLevel, Input, 1, 0 }));
            QCOMPARE(changes[0].value == expected, true);
        }
    }

    void nothingFollowsFromOff()
    {
        Mixer m = mixer();
        m.set({ SendLevel, Input, 1, 0 }, 0.5);
        Groups g;
        group(g, GroupKind::Fader, 0) = { { Input, 0 }, { Input, 1 } };
        QCOMPARE(follow(m, g, { SendLevel, Input, 0, 0 }, 1.0), Values{});
    }

    void muteAndSoloGiveTheSameValue()
    {
        const Mixer m = mixer();
        Groups g;
        group(g, GroupKind::Mute, 2) = { { Input, 0 }, { Playback, 1 }, { Output, 2 } };
        group(g, GroupKind::Solo, 3) = { { Input, 0 }, { Input, 5 }, { Output, 2 } };
        QCOMPARE(follow(m, g, { Mute, Input, 0 }, 1.0), (Values{ { "/playback/2/mute", 1.0 } }));
        QCOMPARE(follow(m, g, { Solo, Input, 0 }, 0.0), (Values{ { "/input/6/solo", 0.0 } }));
    }

    void aGroupSwitchedOffDoesNothing()
    {
        Mixer m = mixer();
        Groups g;
        group(g, GroupKind::Mute, 0) = { { Input, 0 }, { Input, 1 } };
        group(g, GroupKind::Mute, 1) = { { Input, 0 }, { Input, 2 } };
        m.set({ MuteGroup, {}, 0 }, 0.0);
        // The switches of other kinds do not count.
        m.set({ FaderGroup, {}, 1 }, 0.0);
        m.set({ SoloGroup, {}, 1 }, 0.0);
        QCOMPARE(follow(m, g, { Mute, Input, 0 }, 1.0), (Values{ { "/input/3/mute", 1.0 } }));
    }

    void eachStripMovesOnce()
    {
        const Mixer m = mixer();
        Groups g;
        group(g, GroupKind::Mute, 0) = { { Input, 0 }, { Input, 1 } };
        group(g, GroupKind::Mute, 1) = { { Input, 0 }, { Input, 1 }, { Input, 2 } };
        group(g, GroupKind::Mute, 2) = { { Input, 2 }, { Input, 3 } };
        QCOMPARE(follow(m, g, { Mute, Input, 0 }, 1.0),
                 (Values{ { "/input/2/mute", 1.0 }, { "/input/3/mute", 1.0 } }));
    }

    void theLinkedPartnerIsNoFollower()
    {
        Mixer m = mixer();
        Groups g;
        group(g, GroupKind::Mute, 0) = { { Input, 0 }, { Input, 1 }, { Input, 2 } };
        QCOMPARE(follow(m, g, { Mute, Input, 0 }, 1.0),
                 (Values{ { "/input/2/mute", 1.0 }, { "/input/3/mute", 1.0 } }));
        m.set({ Link, Input, 0 }, 1.0);
        QCOMPARE(follow(m, g, { Mute, Input, 0 }, 1.0), (Values{ { "/input/3/mute", 1.0 } }));
        QCOMPARE(follow(m, g, { Mute, Input, 1 }, 1.0), (Values{ { "/input/3/mute", 1.0 } }));
    }

    void aLinkedPairIsInTheGroupsOfEitherSide()
    {
        Mixer m = mixer();
        Groups g;
        group(g, GroupKind::Mute, 0) = { { Input, 0 }, { Input, 2 } };
        group(g, GroupKind::Mute, 1) = { { Input, 3 }, { Input, 4 } };
        QCOMPARE(follow(m, g, { Mute, Input, 3 }, 1.0), (Values{ { "/input/5/mute", 1.0 } }));
        m.set({ Link, Input, 2 }, 1.0); // after grouping
        // The side that is not listed in group 1 moves it too, and the other way round.
        for (int side : { 2, 3 })
            QCOMPARE(follow(m, g, { Mute, Input, side }, 1.0),
                     (Values{ { "/input/1/mute", 1.0 }, { "/input/5/mute", 1.0 } }));
        // The listed side only: its partner follows through Mixer::set.
        QCOMPARE(follow(m, g, { Mute, Input, 0 }, 1.0), (Values{ { "/input/3/mute", 1.0 } }));
    }

    void linkedSidesMoveLevelGroups()
    {
        Mixer m = mixer();
        for (int ch : { 0, 2 })
            m.set({ SendLevel, Input, ch, 0 }, 0.5);
        m.set({ Link, Input, 0 }, 1.0);
        m.set({ Link, Output, 0 }, 1.0);
        Groups g;
        group(g, GroupKind::Fader, 0) = { { Input, 0 }, { Input, 2 }, { Output, 0 }, { Output, 2 } };
        QCOMPARE(follow(m, g, { SendLevel, Input, 1, 0 }, 0.25),
                 (Values{ { "/input/3/send/1/level", 0.25 } }));
        QCOMPARE(follow(m, g, { OutputLevel, Output, 1 }, 0.5),
                 (Values{ { "/output/3/level", 0.5 } }));
    }

    void channelsTheCardLacksHaveNoEffect()
    {
        const Mixer m = mixer();
        Groups g;
        group(g, GroupKind::Mute, 0) = { { Input, 0 }, { Input, 500 } };
        group(g, GroupKind::Mute, 1) = { { Input, 600 }, { Input, 1 } };
        QCOMPARE(follow(m, g, { Mute, Input, 0 }, 1.0), Values{});
        QCOMPARE(follow(m, g, { Mute, Input, 600 }, 1.0), Values{});
    }

    void otherControlsHaveNoFollowers()
    {
        const Mixer m = mixer();
        Groups g;
        for (auto &kind : g.members)
            kind[0] = { { Input, 0 }, { Input, 1 }, { Output, 0 }, { Output, 1 } };
        for (const ParamId &id : { ParamId{ SendPan, Input, 0, 0 }, ParamId{ Link, Input, 0 },
                                   ParamId{ Link, Output, 0 }, ParamId{ MuteMaster },
                                   ParamId{ FaderGroup } })
            QCOMPARE(follow(m, g, id, 1.0), Values{});
    }
};

QTEST_APPLESS_MAIN(TestGroups)
#include "tst_groups.moc"
