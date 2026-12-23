// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/control_value.h"

#include <QtTest>

#include <cmath>
#include <limits>

using namespace hdsp;

namespace {

ParamId id(const char *path)
{
    return fromPath(path).value();
}

} // namespace

class TestControlValue : public QObject {
    Q_OBJECT
private slots:
    void positionsAndValues()
    {
        for (const char *path : { "/input/1/send/2/level", "/output/3/level", "/master/dimLevel",
                                  "/talkback/level", "/input/1/send/2/pan" })
            for (int i = 0; i <= 1000; ++i)
                QVERIFY(std::abs(positionOf(id(path), valueAt(id(path), i / 1000.0)) - i / 1000.0)
                        < 1e-12);
        QCOMPARE(valueAt(id("/input/1/send/1/level"), 7.0), 2.0);
        QCOMPARE(valueAt(id("/output/1/level"), 1.0), 1.0);
        for (const char *path : { "/output/1/level", "/input/1/send/1/pan", "/input/1/mute" })
            for (double bad : { std::numeric_limits<double>::quiet_NaN(), -1.0 })
                QCOMPARE(valueAt(id(path), bad), 0.0);
        QCOMPARE(valueAt(id("/input/1/mute"), 0.5), 1.0);
        QCOMPARE(valueAt(id("/input/1/mute"), 0.49), 0.0);
    }

    void controllerValues()
    {
        const ParamId send = id("/input/1/send/1/level"), pan = id("/input/1/send/1/pan");
        // To the last bit: QCOMPARE would let nearly the same pass.
        QVERIFY(valueAt(send, midiPosition(send, 100, 127)) == 1.0);
        QVERIFY(valueAt(send, midiPosition(send, 99, 127)) < 0.99);
        QVERIFY(valueAt(send, midiPosition(send, 101, 127)) > 1.01);
        QVERIFY(midiPosition(pan, 64, 127) == 0.5);
        QVERIFY(midiPosition(pan, 8192, 16383) == 0.5);
        for (int steps : { 127, 16383 })
            for (const ParamId &control : { send, pan, id("/output/1/level") }) {
                QVERIFY(midiPosition(control, 0, steps) == 0.0);
                QVERIFY(midiPosition(control, steps, steps) == 1.0);
                for (int value = 1; value <= steps; ++value)
                    QVERIFY(midiPosition(control, value, steps)
                            > midiPosition(control, value - 1, steps));
            }
    }

    void targets()
    {
        for (const char *path : { "/snapshot/1/recall", "/snapshot/8/store", "/undo", "/redo",
                                  "/input/3/mute", "/master/dim" }) {
            const std::optional<Target> target = targetFromPath(path);
            QVERIFY2(target, path);
            QCOMPARE(toPath(*target), std::string(path));
        }
        for (const char *bad : { "", "/snapshot/0/recall", "/snapshot/9/recall", "/snapshot/01/recall",
                                 "/snapshot/1", "/snapshot/1/clear", "/undo/", "undo" })
            QVERIFY2(!targetFromPath(bad), bad);
        QVERIFY(shapeOf(*targetFromPath("/undo")) == ControlShape::Press);
        QVERIFY(shapeOf(*targetFromPath("/talkback/on")) == ControlShape::Hold);
    }
};

QTEST_APPLESS_MAIN(TestControlValue)
#include "tst_control_value.moc"
