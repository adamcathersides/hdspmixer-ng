// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/groups.h"
#include "core/history.h"

#include <QtTest>

#include <limits>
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

// followers without any memory, as path -> value.
Values follow(const Mixer &m, const Groups &g, const ParamId &id, double value)
{
    Values out;
    const std::vector<Change> changes = GroupBalance().followers(m, g, id, value);
    for (const Change &c : changes)
        out[toPath(c.id)] = c.value;
    if (out.size() != changes.size())
        out["twice"] = 0.0;
    return out;
}

const ParamId kA{ OutputLevel, Output, 0 };
const ParamId kB{ OutputLevel, Output, 1 * 2 };
const ParamId kC{ OutputLevel, Output, 2 * 2 };

// A mixer with groups, driven as the service does it.
struct Rig {
    Mixer m = mixer();
    Groups g;
    GroupBalance balance;
    History history;

    // A, B and C are outputs; A and B are in fader group 1.
    Rig(double a, double b, double c = 1.0)
    {
        m.set(kA, a);
        m.set(kB, b);
        m.set(kC, c);
        group(g, GroupKind::Fader, 0) = { { Output, kA.ch }, { Output, kB.ch } };
    }

    void move(const ParamId &id, double value, int origin = 1, int64_t edit = 5, int64_t nowMs = 0)
    {
        const std::vector<Change> others = balance.followers(m, g, id, value);
        std::vector<Change> changes = m.set(id, value);
        for (const Change &other : others) {
            const std::vector<Change> more = m.set(other.id, other.value);
            changes.insert(changes.end(), more.begin(), more.end());
        }
        history.add(changes, origin, edit, nowMs);
    }

    double at(const ParamId &id) const { return m.get(id).value(); }

    void enable(bool on) { m.set({ FaderGroup, {}, 0 }, on); }

    // Undoes everything and returns the number of steps.
    int undoAll()
    {
        int steps = 0;
        for (; history.canUndo(); ++steps)
            for (const Change &c : history.undo())
                m.store(c.id, c.value);
        return steps;
    }
};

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

    void theBalanceIsThatOfTheStartOfTheDrag()
    {
        Rig r(1.0, 0.25);
        for (const auto &[value, expected] : { std::pair{ 0.0, 0.0 }, { 0.5, 0.125 }, { 1.0, 0.25 } }) {
            r.move(kA, value);
            QCOMPARE(r.at(kB) == expected, true);
        }
    }

    void theValueIsLimitedBeforeItIsScaled()
    {
        Rig r(1.0, 0.1);
        r.move(kA, 4.0);
        QCOMPARE(r.at(kB) == 0.1, true);
        r.move(kA, -1.0);
        QCOMPARE(r.at(kB), 0.0);
        r.move(kA, 1.0);
        QCOMPARE(r.at(kB) == 0.1, true);
    }

    void aValueThatIsNoNumberMovesNothing()
    {
        Rig r(1.0, 0.1);
        for (double value : { std::numeric_limits<double>::quiet_NaN(),
                              std::numeric_limits<double>::infinity() })
            QVERIFY(r.balance.followers(r.m, r.g, kA, value).empty());
        Groups g;
        group(g, GroupKind::Mute, 0) = { { Input, 0 }, { Input, 1 } };
        QVERIFY(r.balance.followers(r.m, g, { Mute, Input, 0 },
                                    std::numeric_limits<double>::quiet_NaN()).empty());
    }

    void backFromOffAfterAnotherOriginsStep_data()
    {
        QTest::addColumn<int>("edit");
        QTest::addColumn<int>("pauseMs");
        QTest::newRow("one drag") << 5 << 0;
        QTest::newRow("no number, 5 s at off") << 0 << 5000;
    }

    void backFromOffAfterAnotherOriginsStep()
    {
        QFETCH(int, edit);
        QFETCH(int, pauseMs);
        Rig r(1.0, 0.5);
        r.move(kA, 0.0, 1, edit, 0);
        r.move(kC, 0.3, 2, edit, 10);
        r.move(kA, 0.5, 1, edit, pauseMs + 20);
        QCOMPARE(r.at(kB) == 0.25, true);
        r.move(kA, 1.0, 1, edit, pauseMs + 30);
        QCOMPARE(r.at(kB) == 0.5, true);
        r.undoAll();
        QCOMPARE(r.at(kA), 1.0);
        QCOMPARE(r.at(kB), 0.5);
        QCOMPARE(r.at(kC), 1.0);
    }

    void aGroupSwitchedOnCountsFromThePresentLevels()
    {
        Rig r(1.0, 0.1);
        r.enable(false);
        r.move(kA, 0.5, 1, 0, 0);
        r.enable(true);
        r.move(kA, 0.495, 1, 0, 10);
        QCOMPARE(r.at(kB), 0.099);
    }

    void aMemberAtTheMaximumComesBack()
    {
        Rig r(0.5, 0.8);
        r.move(kA, 1.0);
        QCOMPARE(r.at(kB), 1.0);
        r.move(kA, 0.5);
        QCOMPARE(r.at(kB) == 0.8, true);
    }

    void aDragBackAtItsStartGoesOn()
    {
        Rig r(1.0, 0.25);
        for (double value : { 0.5, 1.0, 0.5 })
            r.move(kA, value);
        QCOMPARE(r.at(kB), 0.125);
        QCOMPARE(r.undoAll(), 1);
        QCOMPARE(r.at(kA), 1.0);
        QCOMPARE(r.at(kB), 0.25);
    }

    void overlappingGroupsMovedInTurn()
    {
        Rig r(1.0, 0.5, 0.25);
        group(r.g, GroupKind::Fader, 1) = { { Output, kB.ch }, { Output, kC.ch } };
        r.move(kA, 0.5);
        QCOMPARE(r.at(kB), 0.25);
        r.move(kC, 0.5);
        QCOMPARE(r.at(kB), 0.5);
        QCOMPARE(r.at(kA), 0.5);
        r.move(kA, 0.25);
        QCOMPARE(r.at(kB), 0.25);
        QCOMPARE(r.at(kC), 0.5);
        r.move(kB, 0.5);
        QCOMPARE(r.at(kA), 0.5);
        QCOMPARE(r.at(kC), 1.0);
    }

    void aMemberMovedAloneDoesNotJumpBack_data()
    {
        QTest::addColumn<bool>("byTheUser");
        QTest::newRow("by the user") << true;
        QTest::newRow("by a snapshot") << false;
    }

    void aMemberMovedAloneDoesNotJumpBack()
    {
        QFETCH(bool, byTheUser);
        Rig r(1.0, 0.5);
        r.move(kA, 0.0);
        r.enable(false);
        if (byTheUser)
            r.move(kB, 0.7, 2);
        else
            r.m.set(kB, 0.7);
        r.enable(true);
        r.move(kA, 0.5);
        QCOMPARE(r.at(kB), 0.7);
    }

    void aLinkedPairHasOneBalance_data()
    {
        QTest::addColumn<int>("listed");
        QTest::newRow("first strip listed") << 0;
        QTest::newRow("second strip listed") << 1;
    }

    void aLinkedPairHasOneBalance()
    {
        QFETCH(int, listed);
        Rig r(1.0, 0.5);
        const ParamId other{ OutputLevel, Output, kA.ch + 1 };
        r.m.set({ Link, Output, kA.ch }, 1.0);
        group(r.g, GroupKind::Fader, 0) = { { Output, kA.ch + listed }, { Output, kB.ch } };
        r.move(kA, 0.0);
        r.move(other, 0.5);
        QCOMPARE(r.at(kB), 0.25);
        r.move(other, 0.0);
        r.move(kA, 1.0);
        QCOMPARE(r.at(kB) == 0.5, true);
    }

    void aMemberPairThatIsThenMovedKeepsTheBalance_data() { aLinkedPairHasOneBalance_data(); }

    void aMemberPairThatIsThenMovedKeepsTheBalance()
    {
        QFETCH(int, listed);
        Rig r(1.0, 0.5);
        r.m.set({ Link, Output, kB.ch }, 1.0);
        group(r.g, GroupKind::Fader, 0) = { { Output, kA.ch }, { Output, kB.ch + listed } };
        r.move(kA, 0.0);
        r.move({ OutputLevel, Output, kB.ch + 1 }, 0.25);
        QCOMPARE(r.at(kA), 0.5);
        r.move(kA, 0.0);
        r.move(kB, 0.5);
        QCOMPARE(r.at(kA) == 1.0, true);
    }

    void linkingAndUnlinkingInBetweenDoesNotMakeAJump()
    {
        const ParamId other{ OutputLevel, Output, kA.ch + 1 };
        const ParamId link{ Link, Output, kA.ch };
        // Unlinked in between: the first strip is as it was left.
        Rig r(1.0, 0.5);
        r.m.set(link, 1.0);
        r.move(kA, 0.0);
        r.m.set(link, 0.0);
        r.move(other, 0.8); // alone now, and in no group
        QCOMPARE(r.at(kB), 0.0);
        r.move(kA, 1.0);
        QCOMPARE(r.at(kB), 0.5);

        // Linking gives the second strip the first one's level: what was
        // remembered for the second alone must not come back.
        Rig s(1.0, 0.5);
        group(s.g, GroupKind::Fader, 0) = { { Output, other.ch }, { Output, kB.ch } };
        s.m.set(other, 1.0);
        s.move(other, 0.0);
        s.m.set(kA, 0.9);
        s.m.set(link, 1.0);
        s.move(other, 0.45);
        QCOMPARE(s.at(kB), 0.0);
    }

    void clearForgetsTheBalance()
    {
        Rig r(1.0, 0.5);
        r.move(kA, 0.0);
        r.balance.clear();
        r.move(kA, 1.0);
        QCOMPARE(r.at(kB), 0.0);
    }

    void twoOriginsDraggingAtOnceLeaveTwoSteps_data()
    {
        QTest::addColumn<int>("edit");
        QTest::newRow("numbered") << 5;
        QTest::newRow("no number") << 0;
    }

    void twoOriginsDraggingAtOnceLeaveTwoSteps()
    {
        QFETCH(int, edit);
        Rig r(1.0, 0.3, 0.9);
        const ParamId send{ SendLevel, Input, 0, 0 };
        r.m.set(send, 0.7);
        for (int i = 0; i < 500; ++i) {
            r.move(kA, 1.0 - (i + 1) / 1000.0, 1, edit, i);
            r.move(send, 0.7 - (i + 1) / 1000.0, 2, edit, i);
        }
        QCOMPARE(r.undoAll(), 2);
        QCOMPARE(r.at(kA) == 1.0, true);
        QCOMPARE(r.at(kB) == 0.3, true);
        QCOMPARE(r.at(send) == 0.7, true);
    }

    void twoOriginsOnOneControlUndoExactly()
    {
        Rig r(1.0, 0.3);
        std::vector<std::pair<double, double>> earlier;
        for (int i = 0; i < 6; ++i) {
            earlier.push_back({ r.at(kA), r.at(kB) });
            r.move(kA, 0.9 - i / 10.0, 1 + i % 2);
        }
        for (int i = 5; i >= 0; --i) {
            for (const Change &c : r.history.undo())
                r.m.store(c.id, c.value);
            QCOMPARE(r.at(kA) == earlier[size_t(i)].first, true);
            QCOMPARE(r.at(kB) == earlier[size_t(i)].second, true);
        }
        QVERIFY(!r.history.canUndo());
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
