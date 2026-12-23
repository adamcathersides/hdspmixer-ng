// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/history.h"

#include <QtTest>

#include <map>

using namespace hdsp;
using enum Kind;
using enum Row;

namespace {

const ParamId kA{ SendLevel, Input, 0, 0 };
const ParamId kB{ SendLevel, Input, 1, 0 };

std::map<ParamId, double> values(const std::vector<Change> &changes)
{
    std::map<ParamId, double> out;
    for (const Change &c : changes)
        out[c.id] = c.value;
    return out;
}

using Values = std::map<ParamId, double>;

Mixer mixer()
{
    return Mixer(*layoutFor(CardType::H9652, Speed::Single));
}

void store(Mixer &m, const std::vector<Change> &changes)
{
    for (const Change &c : changes)
        m.store(c.id, c.value);
}

int undoAll(History &h)
{
    int steps = 0;
    while (!h.undo().empty())
        ++steps;
    return steps;
}

} // namespace

class TestHistory : public QObject
{
    Q_OBJECT
private slots:
    void startsEmpty()
    {
        History h;
        QVERIFY(!h.canUndo());
        QVERIFY(!h.canRedo());
        QVERIFY(h.undo().empty());
        QVERIFY(h.redo().empty());
    }

    void undoThenRedoGivesTheExactValues()
    {
        History h;
        const double before = 0.1 + 0.2, after = 1.0 / 3.0;
        h.add({ { kA, after, before } }, 1, 5, 0);
        QVERIFY(h.canUndo());
        QCOMPARE(values(h.undo()).at(kA) == before, true);
        QVERIFY(!h.canUndo());
        QVERIFY(h.canRedo());
        QCOMPARE(values(h.redo()).at(kA) == after, true);
        QVERIFY(h.canUndo());
        QVERIFY(!h.canRedo());
    }

    void keeps200Steps()
    {
        History h;
        for (int i = 0; i < 300; ++i)
            h.add({ { kA, i + 1.0, double(i) } }, 1, i + 1, 0);
        for (int i = 299; i >= 100; --i)
            QCOMPARE(values(h.undo()), (Values{ { kA, double(i) } }));
        QVERIFY(!h.canUndo());
    }

    void joinKeepsFirstBeforeAndLatestValue()
    {
        History h;
        h.add({ { kA, 0.5, 1.0 } }, 1, 7, 0);
        // A later time does not matter with an edit number, nor does the control.
        h.add({ { kB, 0.3, 0.6 }, { kA, 0.4, 0.5 } }, 1, 7, 60000);
        QCOMPARE(values(h.undo()), (Values{ { kA, 1.0 }, { kB, 0.6 } }));
        QCOMPARE(values(h.redo()), (Values{ { kA, 0.4 }, { kB, 0.3 } }));
        QCOMPARE(undoAll(h), 1);
    }

    void backWhereItBeganLeavesNoStep()
    {
        History h;
        h.add({ { kA, 0.2, 1.0 } }, 1, 7, 0);
        h.add({ { kA, 1.0, 0.2 } }, 1, 7, 10);
        QVERIFY(!h.canUndo());
    }

    void backWhereItBeganLeavesTheStep()
    {
        History h;
        h.add({ { kA, 0.2, 1.0 }, { kB, 0.3, 0.6 } }, 1, 7, 0);
        h.add({ { kA, 1.0, 0.2 } }, 1, 7, 10);
        QCOMPARE(values(h.undo()), (Values{ { kB, 0.6 } }));
    }

    void withoutEditNumberJoinsWithinASecond()
    {
        History h;
        h.add({ { kA, 0.9, 1.0 } }, 1, 0, 0);
        h.add({ { kA, 0.8, 0.9 } }, 1, 0, 999);
        // Counted from when the step last grew.
        h.add({ { kA, 0.7, 0.8 } }, 1, 0, 1998);
        h.add({ { kA, 0.6, 0.7 } }, 1, 0, 2998);
        QCOMPARE(values(h.undo()), (Values{ { kA, 0.7 } }));
        QCOMPARE(values(h.undo()), (Values{ { kA, 1.0 } }));
        QVERIFY(!h.canUndo());
    }

    void doesNotJoin_data()
    {
        QTest::addColumn<int>("origin");
        QTest::addColumn<int>("first");
        QTest::addColumn<int>("edit");
        QTest::addColumn<int>("nextOrigin");
        QTest::addColumn<int>("nextEdit");
        QTest::newRow("another origin") << 1 << 0 << 7 << 2 << 7;
        QTest::newRow("another origin, no number") << 1 << 0 << 0 << 2 << 0;
        QTest::newRow("another edit") << 1 << 0 << 7 << 1 << 8;
        QTest::newRow("number after none") << 1 << 0 << 0 << 1 << 7;
        QTest::newRow("none after number") << 1 << 0 << 7 << 1 << 0;
        QTest::newRow("another first control") << 1 << 1 << 0 << 1 << 0;
    }

    void doesNotJoin()
    {
        QFETCH(int, origin);
        QFETCH(int, first);
        QFETCH(int, edit);
        QFETCH(int, nextOrigin);
        QFETCH(int, nextEdit);
        const ParamId next = first ? kB : kA;
        History h;
        h.add({ { kA, 0.5, 1.0 } }, origin, edit, 0);
        h.add({ { next, 0.4, 0.5 } }, nextOrigin, nextEdit, 1);
        QCOMPARE(undoAll(h), 2);
    }

    void joinsPastStepsThatDoNotHoldItsControls()
    {
        History h;
        h.add({ { kA, 0.5, 1.0 } }, 1, 7, 0);
        h.add({ { kB, 0.5, 1.0 } }, 2, 7, 0);
        h.add({ { kA, 0.4, 0.5 } }, 1, 7, 0);
        QCOMPARE(values(h.undo()), (Values{ { kB, 1.0 } }));
        QCOMPARE(values(h.undo()), (Values{ { kA, 1.0 } }));
        QVERIFY(!h.canUndo());
    }

    void aNewerStepWithAnyOfItsControlsIsInTheWay()
    {
        History h;
        h.add({ { kA, 0.5, 1.0 } }, 1, 7, 0);
        h.add({ { kB, 0.5, 1.0 } }, 2, 7, 0);
        h.add({ { kA, 0.4, 0.5 }, { kB, 0.4, 0.5 } }, 1, 7, 0);
        QCOMPARE(values(h.undo()), (Values{ { kA, 0.5 }, { kB, 0.5 } }));
        QCOMPARE(undoAll(h), 2);
    }

    void onlyTheNewest16StepsAreJoined_data()
    {
        QTest::addColumn<int>("others");
        QTest::addColumn<int>("steps");
        QTest::newRow("16th newest") << 15 << 16;
        QTest::newRow("17th newest") << 16 << 18;
    }

    void onlyTheNewest16StepsAreJoined()
    {
        QFETCH(int, others);
        QFETCH(int, steps);
        History h;
        h.add({ { kA, 0.5, 1.0 } }, 1, 7, 0);
        for (int i = 0; i < others; ++i)
            h.add({ { kB, i + 1.0, double(i) } }, 2, i + 1, 0);
        h.add({ { kA, 0.4, 0.5 } }, 1, 7, 0);
        QCOMPARE(undoAll(h), steps);
    }

    void aDragGoesOnInANewStepAfterUndo()
    {
        History h;
        h.add({ { kA, 0.8, 1.0 } }, 1, 7, 0);
        h.add({ { kA, 0.6, 0.8 } }, 1, 7, 10);
        QCOMPARE(values(h.undo()), (Values{ { kA, 1.0 } }));
        h.add({ { kA, 0.5, 1.0 } }, 1, 7, 20);
        QVERIFY(!h.canRedo());
        h.add({ { kA, 0.4, 0.5 } }, 1, 7, 30);
        QCOMPARE(values(h.undo()), (Values{ { kA, 1.0 } }));
        QVERIFY(!h.canUndo());
    }

    void quickEditsAroundUndoAndRedo_data()
    {
        QTest::addColumn<int>("edit");
        QTest::newRow("no number") << 0;
        QTest::newRow("same number") << 7;
    }

    void quickEditsAroundUndoAndRedo()
    {
        QFETCH(int, edit);
        History h;
        h.add({ { kA, 0.9, 1.0 } }, 1, edit, 0);
        h.add({ { kB, 0.9, 1.0 } }, 2, edit, 1);
        h.undo(); // kA's step is the newest again
        // What records nothing does not count as the next edit.
        h.add({ { { Dim }, 1.0, 0.0 } }, 1, edit, 2);
        h.add({ { kA, 0.8, 0.9 } }, 1, edit, 3);

        h.undo();
        h.redo();
        h.add({ { kA, 0.7, 0.8 } }, 1, edit, 5);
        // Back where the new step began: the redone step is still not joined.
        h.add({ { kA, 0.8, 0.7 } }, 1, edit, 6);
        h.add({ { kA, 0.6, 0.8 } }, 1, edit, 7);
        QCOMPARE(values(h.undo()), (Values{ { kA, 0.8 } }));
        QCOMPARE(values(h.undo()), (Values{ { kA, 0.9 } }));
        QCOMPARE(values(h.undo()), (Values{ { kA, 1.0 } }));
        QVERIFY(!h.canUndo());
    }

    void anEmptiedStepIsNoWayIntoOlderOnes()
    {
        History h;
        h.add({ { kA, 0.5, 1.0 } }, 1, 7, 0);
        h.add({ { kB, 0.9, 1.0 } }, 2, 7, 0);
        h.add({ { kB, 0.8, 0.9 } }, 1, 7, 0); // a second step of the gesture
        h.add({ { kB, 0.9, 0.8 } }, 1, 7, 0); // which goes away
        h.add({ { kA, 0.4, 0.5 } }, 1, 7, 0);
        QCOMPARE(values(h.undo()), (Values{ { kA, 0.5 } }));
        QCOMPARE(undoAll(h), 2);
    }

    // Undo of the newer step alone must not find the pair unequal.
    void aLinkChangeIsNotJoinedPast()
    {
        History h;
        const ParamId link{ Link, Input, 0 };
        h.add({ { kA, 0.5, 1.0 } }, 1, 7, 0);
        h.add({ { link, 0.0, 1.0 } }, 2, 7, 0);
        h.add({ { kA, 0.4, 0.5 } }, 1, 7, 0);
        QCOMPARE(undoAll(h), 3);
    }

    void aLinkChangeJoinsNoOlderStep()
    {
        History h;
        const ParamId link{ Link, Input, 0 };
        h.add({ { kA, 0.5, 1.0 } }, 1, 7, 0);
        h.add({ { kB, 0.5, 1.0 } }, 2, 7, 0);
        h.add({ { link, 1.0, 0.0 } }, 1, 7, 0);
        QCOMPARE(undoAll(h), 3);
        h.add({ { link, 1.0, 0.0 } }, 1, 7, 0);
        h.add({ { kA, 0.5, 1.0 } }, 1, 7, 0); // the newest step may still be joined
        QCOMPARE(undoAll(h), 1);
    }

    void addClearsRedo()
    {
        History h;
        h.add({ { kA, 0.5, 1.0 } }, 1, 1, 0);
        h.undo();
        h.add({ { kB, 0.5, 1.0 } }, 1, 2, 0);
        QVERIFY(!h.canRedo());
    }

    void onlyMixControlsAreRecorded()
    {
        History h;
        h.add({ { kA, 0.5, 1.0 } }, 1, 1, 0);
        h.undo();
        h.add({ { { Dim }, 1.0, 0.0 }, { { FaderGroup }, 0.0, 1.0 } }, 1, 2, 0);
        h.add({}, 1, 3, 0);
        QVERIFY(!h.canUndo());
        QVERIFY(h.canRedo());

        h.add({ { kA, 0.5, 1.0 }, { { Mono }, 1.0, 0.0 }, { { MuteMaster }, 0.0, 1.0 } }, 1, 4, 0);
        QCOMPARE(values(h.undo()), (Values{ { kA, 1.0 }, { { MuteMaster }, 1.0 } }));
    }

    void clearForgetsBoth()
    {
        History h;
        h.add({ { kA, 0.5, 1.0 } }, 1, 1, 0);
        h.add({ { kB, 0.5, 1.0 } }, 1, 2, 0);
        h.undo();
        h.clear();
        QVERIFY(!h.canUndo());
        QVERIFY(!h.canRedo());
    }

    // Someone else, linked strips included, changed the same controls in between.
    void stepsUndoneInOrderGiveTheEarlierValues()
    {
        Mixer m = mixer();
        m.set({ SendPan, Input, 0, 0 }, 0.3);
        m.set({ Link, Input, 0 }, 1.0);
        const auto start = values(m.all());
        History h;
        h.add(m.set({ SendPan, Input, 0, 0 }, 0.1), 1, 1, 0);
        const auto middle = values(m.all());
        h.add(m.set({ SendLevel, Input, 1, 0 }, 0.7), 2, 1, 0);
        h.add(m.set({ SendPan, Input, 1, 0 }, 0.45), 2, 2, 0);
        const auto end = values(m.all());

        store(m, h.undo());
        store(m, h.undo());
        QVERIFY(values(m.all()) == middle);
        store(m, h.undo());
        QVERIFY(values(m.all()) == start);
        for (int i = 0; i < 3; ++i)
            store(m, h.redo());
        QVERIFY(values(m.all()) == end);
    }
};

QTEST_APPLESS_MAIN(TestHistory)
#include "tst_history.moc"
