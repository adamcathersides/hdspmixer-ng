// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/control_value.h"
#include "core/takeover.h"

#include <QtTest>

#include <cmath>
#include <random>

using namespace hdsp;
using Result = Takeover::Result;

namespace {

constexpr double kStep = 1.0 / 127;

// A knob on a control whose value is its position. The mixer does what it is told.
struct Hand {
    Takeover takeover;
    double control = 0.5;
    int64_t now = 0;

    Result turn(double position, int64_t afterMs = 1000, double step = kStep)
    {
        now += afterMs;
        const Result result = takeover.move(position, step, control, control, now);
        if (result == Result::Follow || result == Result::TakeOver) {
            control = position;
            takeover.follow(control);
        }
        return result;
    }
};

} // namespace

class TestTakeover : public QObject {
    Q_OBJECT
private slots:
    void waitsUntilTheKnobIsThere()
    {
        Hand hand;
        QCOMPARE(hand.turn(0.9), Result::Wait);
        QCOMPARE(hand.turn(0.45), Result::Wait); // past it, but too far for one step
        QCOMPARE(hand.turn(0.40), Result::Wait);
        QCOMPARE(hand.control, 0.5);
        QCOMPARE(hand.turn(0.48), Result::Wait);
        QCOMPARE(hand.turn(0.55), Result::TakeOver); // passed between two messages
        QCOMPARE(hand.turn(0.6), Result::Follow);
        QCOMPARE(hand.control, 0.6);
    }

    void firstMessage()
    {
        Hand near, there, far;
        QCOMPARE(near.turn(0.505), Result::TakeOver);
        QCOMPARE(there.turn(0.503), Result::Same);
        QCOMPARE(there.control, 0.5); // as fine as it was
        QCOMPARE(there.turn(0.511), Result::Follow);
        QCOMPARE(far.turn(0.52), Result::Wait);
    }

    void endsThatAreNeverSent()
    {
        for (const bool top : { false, true }) {
            const auto at = [&](int value) { return (top ? 127 - value : value) / 127.0; };
            Hand hand;
            hand.control = at(0);
            QCOMPARE(hand.turn(at(9)), Result::Wait);
            QCOMPARE(hand.turn(at(7)), Result::Wait);
            QCOMPARE(hand.turn(at(3)), Result::TakeOver);
            QCOMPARE(hand.turn(at(20), 100), Result::Follow);

            Hand told; // not turned: the device tells where the knob is
            told.control = at(0);
            QCOMPARE(told.turn(at(3)), Result::Wait);
            QCOMPARE(told.turn(at(3)), Result::Wait);
        }
    }

    void somethingElseMovesTheControl()
    {
        Hand hand;
        hand.turn(0.505);
        hand.control = 0.7;
        QCOMPARE(hand.turn(0.51, 1), Result::Wait);
        QCOMPARE(hand.turn(0.95, 1), Result::Wait); // however quickly
        QCOMPARE(hand.control, 0.7);
        // Also back to where the knob had it once.
        hand.control = 0.51;
        QCOMPARE(hand.turn(0.9, 1), Result::Wait);
    }

    void longSteps()
    {
        Hand rested, quick;
        rested.turn(0.505);
        QCOMPARE(rested.turn(0.805), Result::Wait); // a bank switch
        QCOMPARE(rested.control, 0.505);
        quick.turn(0.505);
        QCOMPARE(quick.turn(0.805, 100), Result::Follow);
        // That it is there by chance does not make it a hand that turns the knob.
        Hand chance;
        QCOMPARE(chance.turn(0.1), Result::Wait);
        QCOMPARE(chance.turn(0.5, 10), Result::Same);
        QCOMPARE(chance.turn(0.9, 10), Result::Wait);
        // Nor does a device that repeats where its knob is.
        Hand repeats;
        repeats.turn(0.505);
        QCOMPARE(repeats.turn(0.505), Result::Same);
        QCOMPARE(repeats.turn(0.9, 10), Result::Wait);
    }

    // The control goes elsewhere while the hand turns, and the device returns that.
    void returnedValuesAreNoHand()
    {
        for (const bool byHand : { true, false }) {
            Hand hand;
            hand.turn(0.505);
            QCOMPARE(hand.turn(0.52, 20), Result::Follow);
            hand.control = 0.2;
            QCOMPARE(hand.takeover.move(0.2, kStep, 0.2, 0.2, hand.now += 20, byHand), Result::Same);
            QCOMPARE(hand.turn(0.45, 20), Result::Wait);
            QCOMPARE(hand.control, 0.2);
        }
        // Nor do several of them make a turn
        Hand hand;
        hand.control = 0.2;
        QCOMPARE(hand.takeover.move(0.2, kStep, 0.2, 0.2, hand.now += 20, false), Result::Same);
        QCOMPARE(hand.takeover.move(0.25, kStep, 0.2, 0.2, hand.now += 20, false), Result::Follow);
        QCOMPARE(hand.turn(0.45, 20), Result::Wait);
        // But a hand that turns can pass one.
        Hand turns;
        turns.turn(0.505);
        QCOMPARE(turns.turn(0.52, 20), Result::Follow);
        QCOMPARE(turns.takeover.move(0.52, kStep, 0.52, 0.52, turns.now += 20, false), Result::Same);
        QCOMPARE(turns.turn(0.7, 20), Result::Follow);
    }

    void oneWrongValue()
    {
        Hand hand;
        hand.control = 0.2;
        hand.turn(0.2);
        QCOMPARE(hand.turn(0.22, 20), Result::Follow);
        QCOMPARE(hand.turn(1.0, 20), Result::Wait);
        QCOMPARE(hand.control, 0.22);
        QCOMPARE(hand.turn(0.23, 20), Result::TakeOver); // the hand has not let go
        QCOMPARE(hand.turn(0.5, 20), Result::Follow); // quick, but no more than that
        QCOMPARE(hand.turn(0.05, 20), Result::Follow); // down is safe
    }

    void releasedAndForgotten()
    {
        Hand hand;
        hand.turn(0.505);
        hand.takeover.release();
        QCOMPARE(hand.turn(0.53, 10), Result::TakeOver); // it knows where the knob was
        hand.takeover.forget();
        QCOMPARE(hand.turn(0.45, 10), Result::Wait);
        QCOMPARE(hand.turn(std::nan(""), 10), Result::Wait);
    }

    // Controllers of every resolution, other hands, rests and jumps, at random: unless
    // the knob is being turned quickly, the control never moves by more than a step.
    void neverJumps()
    {
        std::mt19937 random(1);
        const auto chance = [&](double p) { return std::bernoulli_distribution(p)(random); };
        std::uniform_real_distribution<double> anywhere(0.0, 1.0), little(-0.12, 0.12);
        int followed = 0;
        for (int steps : { 16, 127, 16383 }) {
            Hand hand;
            double knob = 0.0;
            for (int i = 0; i < 100'000; ++i) {
                if (chance(0.02))
                    hand.control = anywhere(random);
                if (chance(0.01))
                    hand.takeover.forget();
                knob = chance(0.02) ? anywhere(random) : std::clamp(knob + little(random), 0.0, 1.0);
                const double before = hand.control;
                const Result result = hand.turn(std::round(knob * steps) / steps, 200, 1.0 / steps);
                followed += result == Result::Follow;
                QVERIFY(std::abs(hand.control - before) <= 0.112 + 1e-6);
                if (result == Result::Same || result == Result::Wait)
                    QCOMPARE(hand.control, before);
            }
        }
        QVERIFY(followed > 10'000);
    }
};

QTEST_APPLESS_MAIN(TestTakeover)
#include "tst_takeover.moc"
