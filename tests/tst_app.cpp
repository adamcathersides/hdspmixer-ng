// SPDX-License-Identifier: GPL-2.0-or-later
// The C++ types behind the user interface.
#include "app/held_key.h"
#include "app/levels.h"
#include "app/meter_ballistics.h"
#include "app/meter_item.h"
#include "app/strip_data.h"
#include "app/window_memory.h"
#include "core/gain.h"
#include "ipc/messages.h"

#include <QQuickWindow>
#include <QSGRendererInterface>
#include <QSignalSpy>
#include <QtTest>

#include <cmath>

using namespace hdsp;

namespace {

// Also when it is not started by ctest: no windows on somebody's desktop.
[[maybe_unused]] const bool offscreen =
    qEnvironmentVariableIsSet("QT_QPA_PLATFORM") || qputenv("QT_QPA_PLATFORM", "offscreen");

void near(double actual, double expected, double margin = 1e-6)
{
    QVERIFY2(std::abs(actual - expected) < margin,
             qPrintable(QStringLiteral("%1 is not %2").arg(actual).arg(expected)));
}

// A window with meters on a store of our own.
struct MeterRig {
    static constexpr int kMeters = 78;
    MeterStore store;
    QQuickWindow window;
    std::vector<MeterItem *> meters;
    std::vector<float> peak = std::vector<float>(kMeters), rms = peak;
    std::vector<uint8_t> over = std::vector<uint8_t>(kMeters);

    MeterRig()
    {
        store.setCount(kMeters);
        window.resize(kMeters * 10, 206); // 200 for the bar
        for (int i = 0; i < kMeters; ++i) {
            auto *meter = new MeterItem(window.contentItem());
            meter->setX(i * 10);
            meter->setSize({ 9, 206 });
            meter->setIndex(i);
            meter->setSource(&store);
            meters.push_back(meter);
        }
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QTest::qWait(100);
    }
    void send() { store.acceptFrame(encodeMeters(peak, rms, over)); }
    int paints() const
    {
        int sum = 0;
        for (const MeterItem *meter : meters)
            sum += meter->paintCount();
        return sum;
    }
};

} // namespace

class TestApp : public QObject {
    Q_OBJECT
private slots:
    void init() { QTest::failOnWarning(); }

    void levelText_data()
    {
        QTest::addColumn<double>("db");
        QTest::addColumn<QString>("text");
        QTest::newRow("0") << 0.0 << "0.0";
        QTest::newRow("just below 0") << -0.04 << "0.0";
        QTest::newRow("just above 0") << 0.04 << "0.0";
        QTest::newRow("up") << 3.46 << "+3.5";
        QTest::newRow("down") << -10.54 << "-10.5";
        QTest::newRow("off") << -double(INFINITY) << "off";
    }
    void levelText()
    {
        QFETCH(double, db);
        QTEST(Levels::text(dbToLevel(db)), "text");
    }

    void parseLevel_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<double>("level");
        QTest::newRow("-6") << "-6" << dbToLevel(-6);
        QTest::newRow("unit") << " -6.5 dB " << dbToLevel(-6.5);
        QTest::newRow("comma") << "-6,5" << dbToLevel(-6.5);
        QTest::newRow("minus sign") << QStringLiteral("\u22126") << dbToLevel(-6);
        QTest::newRow("plus") << "+3" << dbToLevel(3);
        QTest::newRow("too much") << "40" << 2.0;
        QTest::newRow("-inf") << "-inf" << 0.0;
        QTest::newRow("off") << "OFF" << 0.0;
        for (const char *bad : { "abc", "", "-", "inf", "nan", "3 4", "dB" })
            QTest::newRow(bad) << bad << double(NAN);
    }
    void parseLevel()
    {
        QFETCH(QString, text);
        QFETCH(double, level);
        const double parsed = Levels::parse(text, 2.0);
        if (std::isnan(level))
            QVERIFY(std::isnan(parsed));
        else
            near(parsed, level);
        if (level > 1.0)
            QCOMPARE(Levels::parse(text, 1.0), 1.0); // an output's limit
    }

    void stepLevel()
    {
        for (double max : { 1.0, 2.0 }) {
            const double minus6 = Levels::toPosition(dbToLevel(-6), max);
            near(levelToDb(Levels::fromPosition(Levels::step(minus6, 0.5, max), max)), -5.5);
            near(levelToDb(Levels::fromPosition(Levels::step(minus6, -0.1, max), max)), -6.1);
            QCOMPARE(Levels::step(1.0, 0.5, max), 1.0);
            QCOMPARE(Levels::step(0.0, -0.5, max), 0.0);
            near(levelToDb(Levels::fromPosition(Levels::step(0.0, 0.5, max), max)), -59.5);
            const double lowest = Levels::toPosition(dbToLevel(-60), max);
            QCOMPARE(Levels::step(lowest, -0.5, max), 0.0);
            // A level below the steps' range does not jump up to it.
            const double below = Levels::toPosition(dbToLevel(-70), max);
            near(levelToDb(Levels::fromPosition(Levels::step(below, 0.5, max), max)), -69.5);
        }
    }

    // The same after the same time, in many steps or few.
    void ballistics_data()
    {
        QTest::addColumn<int>("framesPerSecond");
        for (int rate : { 5, 60, 144, 1000 })
            QTest::addRow("%d", rate) << rate;
    }
    void ballistics()
    {
        QFETCH(int, framesPerSecond);
        MeterBallistics meter;
        meter.advance(0.8, 0.9, 1.0 / framesPerSecond, 60);
        QCOMPARE(meter.bar, 0.8); // up at once
        QCOMPARE(meter.hold, 0.9);
        const auto pass = [&](double seconds) {
            for (int i = 0; i < std::lround(seconds * framesPerSecond); ++i)
                meter.advance(0, 0, 1.0 / framesPerSecond, 60);
        };
        pass(1);
        near(meter.bar, 0.8 - 27.0 / 60);
        near(meter.hold, 0.9);
        pass(1); // half a second after the hold ends
        near(meter.bar, 0);
        near(meter.hold, 0.9 - 0.5 * 30 / 60);
        QVERIFY(!meter.settled(0, 0));
        pass(2);
        QVERIFY(meter.settled(0, 0));
    }

    void meterRange()
    {
        QCOMPARE(MeterBallistics::fraction(1.0, 60), 1.0);
        QCOMPARE(MeterBallistics::fraction(0.0, 60), 0.0);
        near(MeterBallistics::fraction(dbToLevel(-30), 60), 0.5);
        near(MeterBallistics::fraction(dbToLevel(-30), 40), 0.25);
        QCOMPARE(MeterBallistics::fraction(dbToLevel(-61), 60), 0.0);
        QCOMPARE(MeterBallistics::fraction(1.5, 60), 1.0);
    }

    void stripData()
    {
        Mixer mixer(*layoutFor(CardType::H9652, Speed::Single));
        std::vector<QString> names(26, QStringLiteral("x"));
        names[3] = QStringLiteral("Kick");
        StripModel model(Row::Input);
        StripData strip, neighbour;
        QVERIFY(!strip.valid());
        QCOMPARE(strip.meterIndex(), -1);
        for (StripData *s : { &strip, &neighbour }) {
            s->setModel(&model);
            s->setChannel(s == &strip ? 3 : 4);
        }
        QVERIFY(!strip.valid());
        model.reset(mixer, 0, names);
        QVERIFY(strip.valid() && strip.linkable());
        QCOMPARE(strip.name(), QStringLiteral("Kick"));
        QCOMPARE(strip.path(), QStringLiteral("/input/4"));
        QCOMPARE(strip.meterIndex(), 3);

        QSignalSpy position(&strip, &StripData::positionChanged);
        QSignalSpy pan(&strip, &StripData::panChanged);
        QSignalSpy audible(&strip, &StripData::audibleChanged);
        QSignalSpy neighboursPosition(&neighbour, &StripData::positionChanged);
        mixer.set({ Kind::SendLevel, Row::Input, 3, 0 }, 1.0);
        model.refresh(mixer, 0);
        QCOMPARE(position.count(), 1);
        QCOMPARE(strip.position(), levelToPos(1.0));
        // A drag must cost the other strips nothing.
        QCOMPARE(pan.count() + audible.count() + neighboursPosition.count(), 0);

        QSignalSpy role(&strip, &StripData::roleChanged);
        Roles roles;
        roles.talkInput = 3;
        mixer.setRoles(roles);
        model.refresh(mixer, 0);
        QCOMPARE(role.count(), 1);
        QCOMPARE(strip.role(), QStringLiteral("talk"));
        strip.setChannel(4); // another strip has another role
        QCOMPARE(role.count(), 2);
        QCOMPARE(strip.role(), QString());

        QSignalSpy muteGroups(&strip, &StripData::muteGroupsChanged);
        QSignalSpy faderGroups(&strip, &StripData::faderGroupsChanged);
        Groups groups;
        groups.members[size_t(GroupKind::Mute)][1] = { { Row::Input, 4 } };
        groups.members[size_t(GroupKind::Solo)][2] = { { Row::Input, 4 } };
        groups.members[size_t(GroupKind::Fader)][0] = { { Row::Input, 3 } };
        model.setGroups(groups);
        QCOMPARE(muteGroups.count(), 1);
        QCOMPARE(faderGroups.count(), 0);
        QCOMPARE(strip.muteGroups(), 2);
        QCOMPARE(strip.soloGroups(), 4);
        QCOMPARE(strip.faderGroups(), 0);
        strip.setChannel(3);
        QCOMPARE(muteGroups.count(), 2);
        QCOMPARE(faderGroups.count(), 1);
        QCOMPARE(strip.faderGroups(), 1);

        strip.setChannel(26);
        QVERIFY(!strip.valid());
        QCOMPARE(strip.name(), QString());
        QCOMPARE(strip.level(), 0.0);
    }

    void windowMemoryOfThePanel()
    {
        QTemporaryDir dir;
        const QString file = dir.filePath(QStringLiteral("window.ini"));
        {
            WindowMemory memory(file);
            QCOMPARE(memory.property("panel"), QVariant(true)); // the first time
            memory.setProperty("panel", false);
        }
        QCOMPARE(WindowMemory(file).property("panel"), QVariant(false));
    }

    // Keys by their place on the keyboard: with another layout, or with Shift, they
    // are called something else.
    void heldKey()
    {
        QQuickWindow window;
        window.show();
        window.requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(&window));
        struct Others : QObject {
            int repeats = 0;
            bool eventFilter(QObject *, QEvent *event) override
            {
                const bool press = event->type() == QEvent::KeyPress || event->type() == QEvent::ShortcutOverride;
                repeats += press && static_cast<QKeyEvent *>(event)->isAutoRepeat();
                return false;
            }
        } others;
        window.installEventFilter(&others); // gets what the one after it lets through
        HeldKey key;
        key.setWindow(&window);
        const auto send = [&](QEvent::Type type, int which, quint32 scanCode, bool repeat = false) {
            QKeyEvent event(type, which, Qt::NoModifier, scanCode, 0, 0, QString(), repeat);
            QCoreApplication::sendEvent(&window, &event);
        };
        key.hold();
        QVERIFY(!key.held()); // nothing is down
        for (const QEvent::Type press : { QEvent::KeyPress, QEvent::ShortcutOverride }) {
            send(press, Qt::Key_T, 28);
            key.hold();
            QVERIFY(key.held());
            send(QEvent::KeyRelease, Qt::Key_T, 28, true); // key repeat on X11
            others.repeats = 0;
            send(QEvent::ShortcutOverride, Qt::Key_T, 28, true);
            send(QEvent::KeyPress, Qt::Key_T, 28, true);
            QCOMPARE(others.repeats, 0);
            send(QEvent::KeyPress, Qt::Key_D, 40);
            send(QEvent::KeyPress, Qt::Key_D, 40, true);
            QCOMPARE(others.repeats, 1);
            send(QEvent::KeyRelease, Qt::Key_D, 40);
            QVERIFY(key.held());
            QSignalSpy changed(&key, &HeldKey::heldChanged);
            send(QEvent::KeyRelease, 0x6b5, 28);
            QVERIFY(!key.held());
            QCOMPARE(changed.count(), 1);
            send(QEvent::KeyPress, Qt::Key_T, 28, true);
            QCOMPARE(others.repeats, 2); // it is not held any more
        }
        // Let go before anybody asked: it would never be let go again.
        send(QEvent::KeyPress, Qt::Key_T, 28);
        send(QEvent::KeyRelease, Qt::Key_T, 28);
        key.hold();
        QVERIFY(!key.held());
        // Without places, as from a remote keyboard
        send(QEvent::KeyPress, Qt::Key_T, 0);
        key.hold();
        send(QEvent::KeyRelease, Qt::Key_D, 0);
        QVERIFY(key.held());
        send(QEvent::KeyRelease, Qt::Key_T, 0);
        QVERIFY(!key.held());
        send(QEvent::KeyPress, Qt::Key_T, 28);
        key.hold();
        key.setWindow(nullptr); // no more keys from there
        QVERIFY(!key.held());
    }

    void metersMoveTogetherAndRest()
    {
        MeterRig rig;
        QSignalSpy frames(&rig.window, &QQuickWindow::afterAnimating);
        const int before = rig.paints();
        for (int i = 0; i < 10; ++i) {
            rig.send(); // silence
            QTest::qWait(10);
        }
        QCOMPARE(frames.count(), 0);
        QCOMPARE(rig.paints(), before);

        std::fill(rig.peak.begin(), rig.peak.end(), float(dbToLevel(-15)));
        std::fill(rig.rms.begin(), rig.rms.end(), float(dbToLevel(-30)));
        rig.send();
        QTRY_COMPARE(rig.meters[77]->drawn().bar, 100);
        QCOMPARE(rig.meters[0]->drawn().hold, 150);
        QTest::qWait(100);
        frames.clear();
        const int steady = rig.paints();
        QCOMPARE(steady, before + MeterRig::kMeters); // each of them once
        for (int i = 0; i < 10; ++i) {
            rig.send();
            QTest::qWait(10);
        }
        QCOMPARE(frames.count(), 0);
        QCOMPARE(rig.paints(), steady);

        // One falls, the others stay.
        rig.peak[5] = rig.rms[5] = 0;
        rig.send();
        QTRY_VERIFY(rig.meters[5]->drawn().bar < 90);
        QCOMPARE(rig.meters[5]->drawn().hold, 150);
        const int others = rig.paints() - rig.meters[5]->paintCount();
        QTRY_COMPARE(rig.meters[5]->drawn().bar, 0);
        QCOMPARE(rig.paints() - rig.meters[5]->paintCount(), others);
        QCOMPARE(rig.meters[4]->drawn().bar, 100);
    }

    void hiddenMetersDoNotTick()
    {
        MeterRig rig;
        for (MeterItem *meter : rig.meters)
            meter->setVisible(false);
        QTest::qWait(100);
        QSignalSpy frames(&rig.window, &QQuickWindow::afterAnimating);
        rig.peak[3] = rig.rms[3] = 1;
        rig.send();
        QTest::qWait(100);
        QCOMPARE(frames.count(), 0);
        rig.meters[3]->setVisible(true);
        QTRY_COMPARE(rig.meters[3]->drawn().bar, 200);
    }

    void overLight()
    {
        MeterRig rig;
        rig.over[1] = 1;
        rig.send();
        QTRY_VERIFY(rig.meters[1]->drawn().over);
        QVERIFY(!rig.meters[0]->drawn().over);
        rig.over[1] = 0;
        rig.send();
        QTest::qWait(50);
        QVERIFY(rig.meters[1]->drawn().over);
        rig.store.clearOvers();
        QTRY_VERIFY(!rig.meters[1]->drawn().over);
    }

    // It shows the other channel at once, not a fall from this one.
    void anotherChannel()
    {
        MeterRig rig;
        rig.peak[0] = rig.rms[0] = 1;
        rig.send();
        QTRY_COMPARE(rig.meters[0]->drawn().bar, 200);
        rig.meters[0]->setIndex(1);
        QTRY_COMPARE(rig.meters[0]->drawn(), MeterItem::Drawn{});
    }

    void colours()
    {
        MeterRig rig;
        // Run it with QT_QUICK_BACKEND=rhi QSG_RHI_BACKEND=opengl to see it.
        if (rig.window.rendererInterface()->graphicsApi() == QSGRendererInterface::Software)
            QSKIP("Qt's software renderer draws no meters.");
        rig.peak[0] = rig.rms[0] = 1;
        rig.over[0] = 1;
        rig.send();
        QTRY_VERIFY(rig.meters[0]->drawn().over);
        const QImage image = rig.window.grabWindow();
        const auto at = [&](int x, int y) {
            return image.pixelColor(QPointF(x, y).toPoint() * image.devicePixelRatio());
        };
        QCOMPARE(at(4, 2), QColor(0xef5b45)); // over
        const QColor low = at(4, 190), high = at(4, 13);
        QVERIFY2(low.green() > low.red() && low.green() > low.blue(), qPrintable(low.name()));
        QVERIFY2(high.red() > high.green(), qPrintable(high.name()));
        QCOMPARE(at(14, 100), QColor(0x15171a)); // silent
    }
};

QTEST_MAIN(TestApp)
#include "tst_app.moc"
