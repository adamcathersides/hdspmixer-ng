// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/gain.h"
#include "core/groups.h"
#include "core/history.h"

#include <QtTest>

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <random>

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

// Where a member ends up that was at level while the user went from one level to
// another.
double outputAfter(double level, double from, double to)
{
    return posToOutput(std::clamp(outputToPos(level) + (outputToPos(to) - outputToPos(from)), 0.0, 1.0));
}

double sendAfter(double level, double from, double to)
{
    return posToLevel(std::clamp(levelToPos(level) + (levelToPos(to) - levelToPos(from)), 0.0, 1.0));
}

// How far from its start a level may be after a drag has come back. The start may
// have been computed for another moved control, which differs by rounding.
constexpr double kReturn = 1e-12;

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
                 (Values{ { "/input/3/send/2/level", sendAfter(0.5, 1.0, 0.5) },
                          { "/playback/4/send/2/level", sendAfter(0.25, 1.0, 0.5) } }));
    }

    void outputLevelMovesOtherOutputs()
    {
        Mixer m = mixer();
        m.set({ OutputLevel, Output, 1 }, 0.5);
        Groups g;
        group(g, GroupKind::Fader, 1) = { { Output, 0 }, { Output, 1 }, { Input, 2 } };
        QCOMPARE(follow(m, g, { OutputLevel, Output, 0 }, 0.5),
                 (Values{ { "/output/2/level", outputAfter(0.5, 1.0, 0.5) } }));
    }

    void theBalanceIsThatOfTheStartOfTheDrag()
    {
        Rig r(1.0, 0.25);
        for (const auto &[value, expected] :
             { std::pair{ 0.0, 0.0 }, { 0.5, outputAfter(0.25, 1.0, 0.5) }, { 1.0, 0.25 } }) {
            r.move(kA, value);
            QCOMPARE(r.at(kB) == expected, true);
        }
    }

    void theValueIsLimitedBeforeItIsUsed()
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
        QCOMPARE(r.at(kB), outputAfter(0.5, 1.0, 0.5));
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
        QCOMPARE(r.at(kB), outputAfter(0.1, 0.5, 0.495));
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
        QCOMPARE(r.at(kB), outputAfter(0.25, 1.0, 0.5));
        QCOMPARE(r.undoAll(), 1);
        QCOMPARE(r.at(kA), 1.0);
        QCOMPARE(r.at(kB), 0.25);
    }

    void overlappingGroupsMovedInTurn()
    {
        Rig r(1.0, 0.5, 0.25);
        group(r.g, GroupKind::Fader, 1) = { { Output, kB.ch }, { Output, kC.ch } };
        r.move(kA, 0.5);
        const double b1 = outputAfter(0.5, 1.0, 0.5);
        QCOMPARE(r.at(kB), b1);
        r.move(kC, 0.5);
        const double b2 = outputAfter(b1, 0.25, 0.5);
        QCOMPARE(r.at(kB), b2);
        QCOMPARE(r.at(kA), 0.5);
        r.move(kA, 0.25);
        QCOMPARE(r.at(kB), outputAfter(b2, 0.5, 0.25));
        QCOMPARE(r.at(kC), 0.5);
        const double a = r.at(kA), b = r.at(kB), c = r.at(kC);
        r.move(kB, 0.5);
        QCOMPARE(r.at(kA), outputAfter(a, b, 0.5));
        QCOMPARE(r.at(kC), outputAfter(c, b, 0.5));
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
        QCOMPARE(r.at(kB), outputAfter(0.7, 0.0, 0.5)); // from where it is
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
        QCOMPARE(r.at(kB), outputAfter(0.5, 1.0, 0.5));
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
        r.move(kA, 0.5);
        r.move({ OutputLevel, Output, kB.ch + 1 }, 0.25);
        QCOMPARE(r.at(kA), outputAfter(1.0, 0.5, 0.25));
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

    // Taking the level next to off for the new balance would throw B to the top.
    void draggingUpFromOffMovesByTheSameTravel()
    {
        const ParamId a{ SendLevel, Input, 0, 0 }, b{ SendLevel, Input, 2, 0 };
        Rig r(1.0, 1.0);
        group(r.g, GroupKind::Fader, 0) = { { Input, 0 }, { Input, 2 } };
        r.m.set(b, 0.1);
        for (double value : { 0.001, 0.01, 0.1 }) {
            r.move(a, value);
            QCOMPARE(r.at(b), sendAfter(0.1, 0.0, value));
        }
        r.move(a, 0.0);
        QCOMPARE(r.at(b) == 0.1, true);
    }

    void sendingTheValueAgainChangesNothing()
    {
        Rig r(0.25, 0.5);
        r.move(kA, 1.0); // B is held at the top
        QCOMPARE(r.at(kB), 1.0);
        for (const ParamId &id : { kA, kB }) {
            r.move(id, 1.0);
            QCOMPARE(r.at(kA), 1.0);
            QCOMPARE(r.at(kB), 1.0);
        }
    }

    void aMemberTheUserRaisedFromOffStaysWithTheGroup()
    {
        const ParamId a{ SendLevel, Input, 0, 0 }, b{ SendLevel, Input, 2, 0 };
        Rig r(1.0, 1.0);
        group(r.g, GroupKind::Fader, 0) = { { Input, 0 }, { Input, 2 } };
        r.m.set(b, 0.1);
        r.move(a, 0.5);
        const double was = r.at(b);
        r.move(b, was * 1.1);
        QCOMPARE(r.at(a), sendAfter(0.5, was, was * 1.1));
        r.move(b, 0.1); // the travel is undone
        QCOMPARE(r.at(a), 0.0);
    }

    void backAtTheReferenceByAnotherMember()
    {
        Rig r(0.3, 0.7);
        r.move(kA, 0.4);
        r.move(kB, outputAfter(0.7, 0.3, 0.35));
        r.move(kB, 0.7 + 1e-12);
        QCOMPARE(r.at(kA) == 0.3, true);
        QCOMPARE(r.at(kB) == 0.7 + 1e-12, true);
    }

    // The member that was held takes the present levels as the new balance.
    void movingAHeldMemberStartsAfresh()
    {
        Rig r(0.25, 0.5);
        r.move(kA, 1.0);
        r.move(kB, 0.5);
        QCOMPARE(r.at(kA), outputAfter(1.0, 1.0, 0.5));
    }

    void membersReachOffOrTheTopAtDifferentTimesAndComeBack_data()
    {
        QTest::addColumn<double>("end");
        QTest::newRow("off") << 0.0;
        QTest::newRow("top") << 1.0;
    }

    void membersReachOffOrTheTopAtDifferentTimesAndComeBack()
    {
        QFETCH(double, end);
        const double a = end == 0.0 ? 0.9 : 0.05; // far enough from the end for all
        Rig r(a, 0.2, 0.5);
        group(r.g, GroupKind::Fader, 0) = { { Output, kA.ch }, { Output, kB.ch }, { Output, kC.ch } };
        for (int i = 1; i <= 50; ++i)
            r.move(kA, a + (end - a) * i / 50);
        QCOMPARE(r.at(kB), end);
        QCOMPARE(r.at(kC), end);
        for (int i = 49; i >= 0; --i)
            r.move(kA, i ? a + (end - a) * i / 50 : a);
        QCOMPARE(r.at(kA) == a, true);
        QCOMPARE(r.at(kB) == 0.2, true);
        QCOMPARE(r.at(kC) == 0.5, true);
    }

    void aMemberThatIsOffByItselfStaysOff()
    {
        Rig r(0.0, 0.0, 0.5);
        group(r.g, GroupKind::Fader, 0) = { { Output, kA.ch }, { Output, kB.ch }, { Output, kC.ch } };
        for (double value : { 0.5, 1.0, 0.0, 0.3 }) {
            r.move(kA, value); // from off, like from anywhere
            QCOMPARE(r.at(kB), 0.0);
            QCOMPARE(r.at(kC), outputAfter(0.5, 0.0, value));
        }
    }

    void randomUseKeepsItsPromises()
    {
        const std::vector<ParamId> levels = [] {
            std::vector<ParamId> ids;
            for (int ch = 0; ch < 6; ++ch) {
                ids.push_back({ OutputLevel, Output, ch });
                ids.push_back({ SendLevel, Input, ch, 0 });
            }
            return ids;
        }();
        const std::vector<ParamId> links = { { Link, Output, 0 }, { Link, Output, 2 },
                                             { Link, Input, 0 }, { Link, Input, 2 } };
        const auto position = [](const ParamId &id, double level) {
            return id.kind == OutputLevel ? outputToPos(level) : levelToPos(level);
        };
        for (unsigned seed = 0; seed < 300; ++seed) {
            std::mt19937 random(seed);
            const auto below = [&](int n) { return int(random() % unsigned(n)); };
            const auto level = [&](const ParamId &id) {
                const double pos = below(4) == 0 ? below(2) : below(1001) / 1000.0;
                return id.kind == OutputLevel ? posToOutput(pos) : posToLevel(pos);
            };
            Rig r(1.0, 1.0);
            for (const ParamId &id : levels)
                r.m.set(id, level(id));
            group(r.g, GroupKind::Fader, 0).clear();
            const auto state = [&] {
                std::vector<double> values;
                for (const std::vector<ParamId> *ids : { &levels, &links })
                    for (const ParamId &id : *ids)
                        values.push_back(r.at(id));
                return values;
            };
            const auto pairsAreEqual = [&] {
                for (const ParamId &link : links) {
                    ParamId one{ link.row == Output ? OutputLevel : SendLevel, link.row, link.ch };
                    ParamId two = one;
                    two.ch += 1;
                    if (r.at(link) == 1.0 && r.at(one) != r.at(two))
                        return false;
                }
                return true;
            };
            const std::vector<double> initial = state();
            const std::string where = "seed " + std::to_string(seed);
            int64_t now = 0;
            for (int action = 0; action < 60; ++action) {
                now += below(1500);
                const int origin = 1 + below(2), edit = below(3);
                switch (below(10)) {
                case 0: { // another strip in or out of a group
                    const int number = below(2), ch = below(6);
                    std::set<Strip> &members = group(r.g, GroupKind::Fader, number);
                    const Strip strip{ below(2) ? Input : Output, ch };
                    if (!members.erase(strip))
                        members.insert(strip);
                    break;
                }
                case 1:
                    r.m.set({ FaderGroup, {}, below(2) }, below(3) != 0);
                    break;
                case 2: {
                    const ParamId &link = links[size_t(below(int(links.size())))];
                    r.move(link, r.at(link) == 0.0, origin, edit, now);
                    break;
                }
                case 3:
                    for (const Change &c : r.history.undo())
                        r.m.store(c.id, c.value);
                    break;
                default: { // a drag, sometimes back to where it began
                    const ParamId id = levels[size_t(below(int(levels.size())))];
                    const std::vector<double> start = state();
                    const double from = r.at(id);
                    const bool back = below(2);
                    for (int step = 1 + below(5); step >= 0; --step) {
                        if (step == 0 && !back)
                            break;
                        const double value = step == 0 ? from : level(id);
                        const double travel = position(id, value) - position(id, r.at(id));
                        const std::vector<double> old = state();
                        r.move(id, value, origin, edit, ++now);
                        const std::vector<double> present = state();
                        for (size_t i = 0; i < levels.size(); ++i) {
                            const double moved =
                                position(levels[i], present[i]) - position(levels[i], old[i]);
                            QVERIFY2(std::abs(moved) <= std::abs(travel) + 1e-8, where.c_str());
                            QVERIFY2(moved * travel >= 0 || std::abs(moved) < 1e-8, where.c_str());
                        }
                        r.move(id, r.at(id), origin, edit, now);
                        QVERIFY2(state() == present, where.c_str());
                    }
                    if (!back)
                        break;
                    const std::vector<double> end = state();
                    for (size_t i = 0; i < end.size(); ++i)
                        QVERIFY2(std::abs(end[i] - start[i]) <= kReturn,
                                 (where + ": " + toPath(i < levels.size() ? levels[i] : links[i - levels.size()])
                                  + " " + std::to_string(end[i] - start[i])).c_str());
                }
                }
                QVERIFY2(pairsAreEqual(), where.c_str());
            }
            while (r.history.canUndo()) {
                for (const Change &c : r.history.undo())
                    r.m.store(c.id, c.value);
                QVERIFY2(pairsAreEqual(), where.c_str());
            }
            QVERIFY2(state() == initial, where.c_str());
        }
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

    void soloGivesTheSameValueAndMuteNone()
    {
        Mixer m = mixer();
        Groups g;
        group(g, GroupKind::Mute, 2) = { { Input, 0 }, { Playback, 1 } };
        group(g, GroupKind::Solo, 3) = { { Input, 0 }, { Input, 5 }, { Output, 2 } };
        QCOMPARE(follow(m, g, { Solo, Input, 0 }, 0.0), (Values{ { "/input/6/solo", 0.0 } }));
        for (double on : { 0.0, 1.0 }) {
            m.set({ MuteGroup, {}, 2 }, on);
            QCOMPARE(follow(m, g, { Mute, Input, 0 }, 1.0), Values{});
        }
    }

    void aGroupSwitchedOffDoesNothing()
    {
        Mixer m = mixer();
        Groups g;
        group(g, GroupKind::Solo, 0) = { { Input, 0 }, { Input, 1 } };
        group(g, GroupKind::Solo, 1) = { { Input, 0 }, { Input, 2 } };
        m.set({ SoloGroup, {}, 0 }, 0.0);
        // The switches of other kinds do not count.
        m.set({ FaderGroup, {}, 1 }, 0.0);
        m.set({ MuteGroup, {}, 1 }, 0.0);
        QCOMPARE(follow(m, g, { Solo, Input, 0 }, 1.0), (Values{ { "/input/3/solo", 1.0 } }));
    }

    void eachStripMovesOnce()
    {
        const Mixer m = mixer();
        Groups g;
        group(g, GroupKind::Solo, 0) = { { Input, 0 }, { Input, 1 } };
        group(g, GroupKind::Solo, 1) = { { Input, 0 }, { Input, 1 }, { Input, 2 } };
        group(g, GroupKind::Solo, 2) = { { Input, 2 }, { Input, 3 } };
        QCOMPARE(follow(m, g, { Solo, Input, 0 }, 1.0),
                 (Values{ { "/input/2/solo", 1.0 }, { "/input/3/solo", 1.0 } }));
    }

    void theLinkedPartnerIsNoFollower()
    {
        Mixer m = mixer();
        Groups g;
        group(g, GroupKind::Solo, 0) = { { Input, 0 }, { Input, 1 }, { Input, 2 } };
        QCOMPARE(follow(m, g, { Solo, Input, 0 }, 1.0),
                 (Values{ { "/input/2/solo", 1.0 }, { "/input/3/solo", 1.0 } }));
        m.set({ Link, Input, 0 }, 1.0);
        QCOMPARE(follow(m, g, { Solo, Input, 0 }, 1.0), (Values{ { "/input/3/solo", 1.0 } }));
        QCOMPARE(follow(m, g, { Solo, Input, 1 }, 1.0), (Values{ { "/input/3/solo", 1.0 } }));
    }

    void aLinkedPairIsInTheGroupsOfEitherSide()
    {
        Mixer m = mixer();
        Groups g;
        group(g, GroupKind::Solo, 0) = { { Input, 0 }, { Input, 2 } };
        group(g, GroupKind::Solo, 1) = { { Input, 3 }, { Input, 4 } };
        QCOMPARE(follow(m, g, { Solo, Input, 3 }, 1.0), (Values{ { "/input/5/solo", 1.0 } }));
        m.set({ Link, Input, 2 }, 1.0); // after grouping
        // The side that is not listed in group 1 moves it too, and the other way round.
        for (int side : { 2, 3 })
            QCOMPARE(follow(m, g, { Solo, Input, side }, 1.0),
                     (Values{ { "/input/1/solo", 1.0 }, { "/input/5/solo", 1.0 } }));
        // The listed side only: its partner follows through Mixer::set.
        QCOMPARE(follow(m, g, { Solo, Input, 0 }, 1.0), (Values{ { "/input/3/solo", 1.0 } }));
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
        group(g, GroupKind::Solo, 0) = { { Input, 0 }, { Input, 500 } };
        group(g, GroupKind::Solo, 1) = { { Input, 600 }, { Input, 1 } };
        QCOMPARE(follow(m, g, { Solo, Input, 0 }, 1.0), Values{});
        QCOMPARE(follow(m, g, { Solo, Input, 600 }, 1.0), Values{});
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
