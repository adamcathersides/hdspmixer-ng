// SPDX-License-Identifier: GPL-2.0-or-later
// The C++ types behind the user interface.
#include "app/held_key.h"
#include "app/levels.h"
#include "app/look.h"
#include "app/meter_ballistics.h"
#include "app/meter_item.h"
#include "app/peak_level.h"
#include "app/strip_data.h"
#include "app/window_memory.h"
#include "core/gain.h"
#include "ipc/messages.h"

#include <QDirIterator>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QSGRendererInterface>
#include <QSignalSpy>
#include <QTemporaryDir>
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

constexpr QColor kWell(0x15, 0x17, 0x1a), kOver(0xef, 0x5b, 0x45);

// A window with meters on a store of our own.
struct MeterRig {
    static constexpr int kMeters = 78;
    MeterStore store;
    Look look{ {} };
    MeterColors colors;
    QQuickWindow window;
    std::vector<MeterItem *> meters;
    std::vector<float> peak = std::vector<float>(kMeters), rms = peak;
    std::vector<uint8_t> over = std::vector<uint8_t>(kMeters);

    MeterRig()
    {
        store.setCount(kMeters);
        colors.well = kWell;
        colors.unlit = QColor(0x22262a);
        colors.low = QColor(0x2fa572);
        colors.mid = QColor(0x4cc38a);
        colors.high = QColor(0xe6c34a);
        colors.top = colors.over = kOver;
        colors.line = QColor(0xeceae4);
        window.resize(kMeters * 10, 206); // 200 for the bar
        for (int i = 0; i < kMeters; ++i) {
            auto *meter = new MeterItem(window.contentItem());
            meter->setX(i * 10);
            meter->setSize({ 9, 206 });
            meter->setIndex(i);
            meter->setLook(&look);
            meter->setColors(&colors);
            meter->setSource(&store);
            meters.push_back(meter);
        }
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QTest::qWait(100);
    }
    void send() { store.acceptFrame(encodeMeters(peak, rms, over)); }
    // To every meter the same, from now on.
    void play(double peakDb, double rmsDb)
    {
        std::fill(peak.begin(), peak.end(), float(dbToLevel(peakDb)));
        std::fill(rms.begin(), rms.end(), float(dbToLevel(rmsDb)));
        send();
    }
    void silence()
    {
        std::fill(peak.begin(), peak.end(), 0.0f);
        rms = peak;
        send();
    }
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
    bool hasOpenGl_ = true; // if it is wanted: without it, a window ends the program
private slots:
    void initTestCase()
    {
        if (qgetenv("QSG_RHI_BACKEND") != "opengl")
            return;
        QOffscreenSurface surface;
        surface.create();
        QOpenGLContext context;
        hasOpenGl_ = context.create() && context.makeCurrent(&surface);
    }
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
        QTest::addColumn<double>("fall");
        for (int rate : { 5, 30, 60, 144, 1000 })
            for (double fall : { 8.3, 15.0, 23.7 })
                QTest::addRow("%d, %.1f dB/s", rate, fall) << rate << fall;
    }
    void ballistics()
    {
        QFETCH(int, framesPerSecond);
        QFETCH(double, fall);
        const MeterStyle style{ .fallDb = fall, .holdSeconds = 1 };
        MeterBallistics meter;
        meter.advance(0.8, 0.9, 1.0 / framesPerSecond, style);
        QCOMPARE(meter.bar, 0.8); // up at once
        QCOMPARE(meter.hold, 0.9);
        const auto pass = [&](double seconds) {
            for (int i = 0; i < std::lround(seconds * framesPerSecond); ++i)
                meter.advance(0, 0, 1.0 / framesPerSecond, style);
        };
        pass(1);
        near(meter.bar, 0.8 - fall / 60);
        near(meter.hold, 0.9);
        pass(1); // after the hold
        near(meter.bar, std::max(0.0, 0.8 - 2 * fall / 60));
        near(meter.hold, 0.9 - fall / 60);
        QVERIFY(!meter.settled(0, 0));
        pass(8);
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

    // Each window saves what was changed in it, and nothing else.
    void twoWindowsSave()
    {
        QTemporaryDir dir;
        const QString file = dir.filePath(QStringLiteral("window.ini"));
        const QStringList outputs{ "playback/adat1.1=adat1.3" };
        {
            WindowMemory first(file);
            Look firstLook(file);
            {
                WindowMemory second(file);
                Look secondLook(file);
                second.setProperty("stripOutputs", outputs);
                second.setProperty("panel", false);
                secondLook.setMeterRange(90);
                secondLook.setTheme("classic");
            }
            first.setProperty("size", QSize(900, 700));
            firstLook.setMeterFall("slow");
        }
        const WindowMemory memory(file);
        QCOMPARE(memory.property("stripOutputs").toStringList(), outputs);
        QCOMPARE(memory.property("panel"), QVariant(false));
        QCOMPARE(memory.property("size").toSize(), QSize(900, 700));
        const Look look(file);
        QCOMPARE(look.meterRange(), 90);
        QCOMPARE(look.theme(), "classic");
        QCOMPARE(look.meterFall(), "slow");
    }
    // Classic brings its segments. Another window that leaves it does not know of them.
    void segmentsGoWithTheThemeInAnotherWindow()
    {
        QTemporaryDir dir;
        const QString file = dir.filePath(QStringLiteral("window.ini"));
        {
            Look first(file);
            {
                Look second(file);
                second.setTheme("classic");
            }
            first.setTheme("light");
        }
        {
            Look look(file);
            QCOMPARE(look.theme(), "light");
            QCOMPARE(look.meterSegments(), false);
            look.setMeterSegments(true); // now it is the user's choice
        }
        QCOMPARE(Look(file).meterSegments(), true);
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

    // Where something else has the light, the bar is longer instead.
    void withoutOverLight()
    {
        MeterRig rig;
        rig.meters[1]->setOverLight(false);
        rig.play(0, 0);
        QTRY_COMPARE(rig.meters[0]->drawn().bar, 200);
        QTRY_COMPARE(rig.meters[1]->drawn().bar, 206);
        rig.colors.frame = 2;
        rig.meters[1]->setOverLight(true);
        QTRY_COMPARE(rig.meters[1]->drawn().bar, 196);
    }

    void peakLevel()
    {
        MeterStore store;
        store.setCount(2);
        const auto send = [&](double db, uint8_t over) {
            store.acceptFrame(encodeMeters(std::vector<float>{ 0, float(dbToLevel(db)) }, std::vector<float>(2),
                                           std::vector<uint8_t>{ 0, over }));
        };
        PeakLevel level;
        QSignalSpy changed(&level, &PeakLevel::changed);
        QCOMPARE(level.text(), "");
        level.setSource(&store);
        level.setIndex(1);
        QCOMPARE(changed.count(), 0);
        send(-12.34, 0);
        QCOMPARE(level.text(), "-12.3");
        send(-20, 0); // the highest stays
        send(-12.33, 0); // the same in words
        QCOMPARE(level.text(), "-12.3");
        QCOMPARE(changed.count(), 1);
        send(-0.01, 1);
        QCOMPARE(level.text(), "0.0");
        QVERIFY(level.over());
        QCOMPARE(changed.count(), 2);
        store.clearOvers();
        QVERIFY(!level.over());
        QCOMPARE(level.text(), "0.0");
        send(-40, 0);
        store.clearHeld();
        QCOMPARE(level.text(), "-40.0");
        level.setIndex(0);
        QCOMPARE(level.text(), "");
        level.setIndex(1);
        level.setSource(nullptr);
        QCOMPARE(level.text(), "");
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

    // --- What the user chose

    void lookDefaults()
    {
        const Look look({});
        QCOMPARE(look.meterShows(), "both");
        QCOMPARE(look.meterRange(), 60);
        QCOMPARE(look.meterFall(), "fast");
        QCOMPARE(look.meterHold(), 1.5);
        QCOMPARE(look.meterRmsPlus3(), false);
        QCOMPARE(look.meterSegments(), false);
        QCOMPARE(look.peakReadout(), true);
        QCOMPARE(look.overSamples(), 1);
        QCOMPARE(look.overHold(), "click");
        QCOMPARE(look.theme(), "dark");
        QCOMPARE(look.faderDoubleClick(), true);
        QCOMPARE(look.perStripOutputs(), false);
        QCOMPARE(look.viewButtons(), false);
        QCOMPARE(look.inputsPostFader(), false);
        QCOMPARE(look.playbacksPostFader(), false);
        QCOMPARE(look.sizing(), "traditional");
        QCOMPARE(look.zoom(), 100);
    }

    void lookSurvivesARestart()
    {
        const QTemporaryDir dir;
        const QString file = dir.filePath("window.ini");
        const QVariantMap chosen{
            { "meterShows", "peak" },    { "meterRange", 90 },      { "meterFall", "slow" },
            { "meterHold", -1.0 },       { "meterRmsPlus3", true }, { "meterSegments", true },
            { "overSamples", 15 },       { "overHold", "3" },       { "theme", "solarizedLight" },
            { "faderDoubleClick", false }, { "perStripOutputs", true }, { "viewButtons", true },
            { "inputsPostFader", true }, { "playbacksPostFader", true },
            { "sizing", "scaled" },      { "zoom", 170 },
            { "trayIcon", true },       { "peakReadout", false },
        };
        {
            WindowMemory memory(file);
            Look look(file);
            memory.setProperty("size", QSize(700, 500));
            emit memory.changed();
            for (const auto &[name, value] : chosen.asKeyValueRange())
                QVERIFY(look.setProperty(name.toLatin1(), value));
        }
        WindowMemory memory(file);
        QCOMPARE(memory.property("size").toSize(), QSize(700, 500));
        Look look(file);
        for (const auto &[name, value] : chosen.asKeyValueRange())
            QCOMPARE(look.property(name.toLatin1()), value);
        QSignalSpy changed(&look, &Look::changed);
        look.resetMeters();
        QCOMPARE(changed.count(), 1);
        for (const auto &[name, value] : chosen.asKeyValueRange())
            if (name != "theme" && name != "faderDoubleClick" && name != "perStripOutputs" && name != "viewButtons" && name != "sizing" && name != "zoom" && name != "trayIcon" && !name.endsWith("PostFader")) // are none of the meters' settings
                QCOMPARE(look.property(name.toLatin1()), Look({}).property(name.toLatin1()));
        QCOMPARE(look.theme(), "solarizedLight");
        QCOMPARE(look.faderDoubleClick(), false);
        look.resetMeters();
        QCOMPARE(changed.count(), 1);
    }

    // One bad value costs only itself.
    void damagedLook_data()
    {
        QTest::addColumn<QByteArray>("line");
        QTest::addColumn<QByteArray>("name");
        for (const char *line :
             { "meterShows=loud", "meterShows=", "meterRange=50", "meterRange=-60", "meterRange=x",
               "meterFall=8.3", "meterHold=2", "meterHold=nan", "meterHold=forever",
               "meterRmsPlus3=perhaps", "meterSegments=2", "overSamples=0", "overSamples=16",
               "overSamples=99999999999", "overHold=5", "overHold=1, 2", "meterRange=@Size(1 2)",
               "theme=Dark", "theme=", "theme=1", "faderDoubleClick=", "faderDoubleClick=perhaps",
               "sizing=", "sizing=huge", "zoom=0", "zoom=49", "zoom=301", "zoom=-100", "zoom=large",
               "meterHold=@Variant(\\0\\xff)" }) {
            const QByteArray bytes(line);
            QTest::newRow(line) << bytes << bytes.left(bytes.indexOf('='));
        }
    }
    void damagedLook()
    {
        QFETCH(QByteArray, line);
        QFETCH(QByteArray, name);
        const QTemporaryDir dir;
        const QString path = dir.filePath("window.ini");
        QFile file(path);
        QVERIFY(file.open(QFile::WriteOnly));
        const QByteArray good = name == "meterFall" ? "meterShows=rms" : "meterFall=medium";
        file.write("[General]\n" + line + '\n' + good + '\n');
        file.close();
        const Look look(path);
        QCOMPARE(look.property(name), Look({}).property(name));
        QCOMPARE(name == "meterFall" ? look.meterShows() : look.meterFall(),
                 name == "meterFall" ? "rms" : "medium");
    }
    void damagedFile()
    {
        const QTemporaryDir dir;
        const QString path = dir.filePath("window.ini");
        QFile file(path);
        QVERIFY(file.open(QFile::WriteOnly));
        file.write(QByteArray("\0\xff[[[\n=\nmeterRange\n]", 21));
        file.close();
        const Look look(path);
        QCOMPARE(look.meterRange(), 60);
        QCOMPARE(look.meterShows(), "both");
    }

    void unknownValueBecomesTheDefault()
    {
        Look look({});
        look.setMeterRange(90);
        look.setMeterRange(70);
        QCOMPARE(look.meterRange(), 60);
        look.setMeterShows("peak");
        look.setMeterShows("nothing");
        QCOMPARE(look.meterShows(), "both");
        look.setMeterHold(NAN);
        QCOMPARE(look.meterHold(), 1.5);
    }

    // Classic has segments, unless the user wants none.
    void classicHasSegments()
    {
        const QTemporaryDir dir;
        const QString file = dir.filePath("window.ini");
        {
            Look look(file);
            QSignalSpy changed(&look, &Look::changed);
            look.setTheme("classic");
            QCOMPARE(changed.count(), 1);
            QVERIFY(look.meterSegments());
            QVERIFY(look.metersAreDefault()); // nobody has changed them
            look.setTheme("light");
            QVERIFY(!look.meterSegments());
            look.setTheme("classic");
        }
        {
            Look look(file); // it remembers whose choice they were
            QVERIFY(look.meterSegments());
            look.setTheme("dark");
            QVERIFY(!look.meterSegments());
            // Chosen before, or since: then they stay.
            look.setMeterSegments(true);
            look.setTheme("classic");
            look.setTheme("dark");
            QVERIFY(look.meterSegments());
            look.setMeterSegments(false);
            look.setTheme("classic");
            look.setMeterSegments(false);
            QVERIFY(!look.metersAreDefault());
            look.setTheme("contrast");
            QVERIFY(!look.meterSegments());
            look.setTheme("classic");
            look.setMeterSegments(false);
            look.setMeterSegments(true);
        }
        Look look(file);
        look.setTheme("dark");
        QVERIFY(look.meterSegments());
        // The defaults are those of the theme.
        look.setTheme("classic");
        look.setMeterSegments(false);
        look.resetMeters();
        QVERIFY(look.meterSegments());
        look.setTheme("dark");
        QVERIFY(!look.meterSegments());
        look.setTheme("blue");
        QCOMPARE(look.theme(), "dark");
    }

    // All colours belong into the themes.
    void coloursOnlyInThemes()
    {
        QStringList names = QColor::colorNames();
        names.removeOne("transparent");
        const QString always = QStringLiteral(R"re("#[0-9a-fA-F]{3,8}"|"(%1)")re").arg(names.join('|'));
        const QRegularExpression inQml(always + R"re(|Qt\.(rgba|hsla|hsva|darker|lighter|color)\()re");
        const QRegularExpression inCpp(
            always + R"re(|\b0x([fF]{2})?[0-9a-fA-F]{6}\b|QColor(\s+\w+)?\s*[({]\s*\d|qRgba?\(\s*\d)re"
            + R"re(|Qt::(white|black|(dark|light)?(red|green|blue|cyan|magenta|yellow|gray))\b)re",
            QRegularExpression::CaseInsensitiveOption);
        for (const char *line : { "color: \"#0effffff\"", "color: \"white\"", "Qt.rgba(1, 1, 1, 1)" })
            QVERIFY2(inQml.match(line).hasMatch(), line);
        for (const char *line : { "color: \"transparent\"", "Qt.alpha(Theme.ink, 0.2)" })
            QVERIFY2(!inQml.match(line).hasMatch(), line);
        for (const char *line : { "rgb(0x15171a)", "QColor kInk(0x0f, 0x11, 0x14)", "QColor(0, 0, 0, 34)",
                                  "QRgb kEmpty = 0xff282c31;", "Qt::darkGray" })
            QVERIFY2(inCpp.match(line).hasMatch(), line);
        QDirIterator files(SOURCE_DIR "/src/app", { "*.qml", "*.cpp", "*.h" }, QDir::Files,
                           QDirIterator::Subdirectories);
        int seen = 0;
        QStringList found;
        while (files.hasNext()) {
            QFile file(files.next());
            if (file.fileName().contains("/qml/themes/"))
                continue;
            QVERIFY(file.open(QFile::ReadOnly));
            ++seen;
            const QStringList lines = QString::fromUtf8(file.readAll()).split('\n');
            for (int i = 0; i < lines.size(); ++i)
                if ((file.fileName().endsWith(".qml") ? inQml : inCpp).match(lines[i]).hasMatch())
                    found << QStringLiteral("%1:%2: %3").arg(QFileInfo(file).fileName()).arg(i + 1)
                                 .arg(lines[i].trimmed());
        }
        QVERIFY(seen > 40);
        QVERIFY2(found.isEmpty(), qPrintable('\n' + found.join('\n')));
    }

    void whatMetersShow()
    {
        MeterRig rig;
        rig.play(-15, -30);
        const auto drawn = [&] { return rig.meters[3]->drawn(); };
        const MeterItem::Drawn both{ 100, 150, false }, peak{ 150, 150, false }, rms{ 100, 0, false };
        QTRY_COMPARE(drawn(), both);
        rig.look.setMeterShows("peak");
        QTRY_COMPARE(drawn(), peak);
        rig.look.setMeterShows("rms");
        QTRY_COMPARE(drawn(), rms);
        rig.look.setMeterShows("both");
        QTRY_COMPARE(drawn(), both);
    }

    void ranges()
    {
        MeterRig rig;
        rig.play(-10, -20);
        for (const auto &[range, bar, hold] :
             { std::tuple(40, 100, 150), std::tuple(90, 156, 178), std::tuple(60, 133, 167) }) {
            rig.look.setMeterRange(range);
            QTRY_COMPARE(rig.meters[0]->drawn(), (MeterItem::Drawn{ bar, hold, false }));
        }
    }

    // Shown, a peak keeps its level when the range changes.
    void heldPeakInAnotherRange()
    {
        MeterRig rig;
        rig.look.setMeterHold(5);
        rig.play(-10, -20);
        QTRY_COMPARE(rig.meters[0]->drawn().hold, 167);
        rig.silence();
        rig.look.setMeterRange(40);
        QTRY_COMPARE(rig.meters[0]->drawn().hold, 150);
        rig.look.setMeterRange(90);
        QTRY_COMPARE(rig.meters[0]->drawn().hold, 178);
    }

    void fallTakesItsTime()
    {
        MeterRig rig;
        rig.look.setMeterFall("slow");
        rig.look.setMeterHold(0);
        rig.play(0, 0);
        QTRY_COMPARE(rig.meters[0]->drawn().bar, 200);
        QElapsedTimer time;
        time.start();
        rig.silence();
        QTest::qWait(1000);
        const double fallen = (200 - rig.meters[0]->drawn().bar) * 60 / 200.0;
        const double seconds = double(time.elapsed()) / 1000;
        QVERIFY2(fallen > 5 && fallen < 8.3 * seconds + 0.5, qPrintable(QString::number(fallen)));
        // Without a hold, the peak falls together with the bar.
        QVERIFY(std::abs(rig.meters[0]->drawn().hold - rig.meters[0]->drawn().bar) <= 1);
    }

    void rmsPlus3()
    {
        MeterRig rig;
        rig.play(0, 20 * std::log10(std::sqrt(0.5))); // a sine at full scale
        QTRY_COMPARE(rig.meters[0]->drawn().bar, 190);
        rig.look.setMeterRmsPlus3(true);
        QTRY_COMPARE(rig.meters[0]->drawn().bar, 200);
        QCOMPARE(rig.meters[0]->drawn().hold, 200);
        rig.play(0, 0);
        QTest::qWait(50);
        QCOMPARE(rig.meters[0]->drawn().bar, 200);
        // Peaks are as they were, and silence stays silence.
        rig.look.setMeterShows("peak");
        rig.play(-15, -30);
        QTRY_COMPARE(rig.meters[0]->drawn().bar, 150);
        rig.look.setMeterShows("rms");
        rig.silence();
        QTRY_COMPARE(rig.meters[0]->drawn().bar, 0);
    }

    // A strip whose card measures no RMS has the peak in its place: nothing to add.
    void rmsPlus3LeavesPeaksAlone()
    {
        MeterRig rig;
        rig.look.setMeterRmsPlus3(true);
        rig.play(-15, -15);
        QTRY_COMPARE(rig.meters[1]->drawn().bar, 160);
        rig.store.setRmsCount(1);
        QTRY_COMPARE(rig.meters[1]->drawn().bar, 150);
        QCOMPARE(rig.meters[0]->drawn().bar, 160);
        rig.store.setRmsCount(MeterRig::kMeters);
        QTRY_COMPARE(rig.meters[1]->drawn().bar, 160);
    }

    void peaksHeldUntilClicked()
    {
        MeterRig rig;
        rig.look.setMeterHold(-1);
        rig.look.setMeterFall("fast");
        rig.store.setHoldPeaks(true);
        rig.play(-15, -30);
        QTRY_COMPARE(rig.meters[0]->drawn().hold, 150);
        rig.silence();
        QTRY_COMPARE_WITH_TIMEOUT(rig.meters[0]->drawn().bar, 0, 3000);
        QTest::qWait(1700); // longer than the usual hold
        QCOMPARE(rig.meters[0]->drawn().hold, 150);
        // At rest, with the lines standing.
        QSignalSpy frames(&rig.window, &QQuickWindow::afterAnimating);
        rig.send();
        QTest::qWait(50);
        QCOMPARE(frames.count(), 0);
        // Another channel and back: it is the channel's peak, not the meter's.
        rig.meters[0]->setIndex(-1);
        QTRY_COMPARE(rig.meters[0]->drawn().hold, 0);
        rig.meters[0]->setIndex(0);
        QTRY_COMPARE(rig.meters[0]->drawn().hold, 150);
        const int before = rig.paints();
        rig.store.clearHeld();
        QTRY_COMPARE(rig.meters[7]->drawn().hold, 0);
        QTest::qWait(50);
        QCOMPARE(rig.paints(), before + MeterRig::kMeters); // no fall
    }

    void clickEndsATimedHold()
    {
        MeterRig rig;
        rig.look.setMeterHold(5);
        rig.play(-15, -30);
        QTRY_COMPARE(rig.meters[0]->drawn().hold, 150);
        rig.play(-30, -30);
        QTest::qWait(50);
        QCOMPARE(rig.meters[0]->drawn().hold, 150);
        rig.store.clearHeld();
        QTest::qWait(50);
        QCOMPARE(rig.meters[0]->drawn().hold, 100); // to what plays now
    }

    // Each setting, once with sound and once in silence.
    void aSettingRepaintsOnce()
    {
        MeterRig rig;
        for (bool sound : { true, false }) {
            rig.look.resetMeters();
            if (sound)
                rig.play(-15, -30);
            else
                rig.silence();
            QTest::qWait(sound ? 100 : 4500);
            QSignalSpy frames(&rig.window, &QQuickWindow::afterAnimating);
            const std::initializer_list<std::pair<const char *, QVariant>> settings{
                { "meterShows", "rms" }, { "meterRmsPlus3", true }, { "meterRmsPlus3", false },
                { "meterShows", "peak" }, { "meterShows", "both" }, { "meterRange", 90 },
                { "meterRange", 40 },     { "meterFall", "slow" },  { "meterHold", 5 },
                { "meterSegments", true }, { "meterSegments", false },
            };
            for (const auto &[name, value] : settings) {
                const int before = rig.paints();
                rig.look.setProperty(name, value);
                QTest::qWait(60);
                QVERIFY2(rig.paints() == before + MeterRig::kMeters,
                         qPrintable(QStringLiteral("%1: %2").arg(name).arg(rig.paints() - before)));
            }
            frames.clear();
            const int before = rig.paints();
            rig.look.setOverSamples(4); // nothing to draw anew
            rig.send();
            QTest::qWait(60);
            QCOMPARE(rig.paints(), before);
            QCOMPARE(frames.count(), 0);
        }
    }

    // --- Segments

    void segments_data()
    {
        QTest::addColumn<double>("ratio");
        for (double ratio : { 1.0, 1.25, 1.5, 1.75, 2.0, 3.0 })
            QTest::addRow("%g", ratio) << ratio;
    }
    void segments()
    {
        QFETCH(double, ratio);
        for (int length = 1; length < 1600; ++length) {
            const MeterSegments s = MeterSegments::of(length, ratio);
            QVERIFY(s.gap >= 1 && s.height > s.gap);
            QVERIFY(s.length() <= length);
            QVERIFY(length - s.length() < s.height + s.gap); // as many as fit
            QCOMPARE(s.top(0), 0);
            for (int lit = 1; lit <= s.count; ++lit)
                QCOMPARE(s.top(lit), lit * s.height + (lit - 1) * s.gap);
            QCOMPARE(s.lit(0.0), 0);
            QCOMPARE(s.lit(1.0), s.count);
        }
    }

    // Half of each is dark instead of a gap, and they fill the whole length.
    void shadedSegments_data() { segments_data(); }
    void shadedSegments()
    {
        QFETCH(double, ratio);
        for (int length = 1; length < 1600; ++length) {
            const MeterSegments s = MeterSegments::shaded(length, ratio);
            QCOMPARE(s.foot, s.height);
            QVERIFY(s.length() <= length && length - s.length() < s.foot + s.height);
            for (int lit = 0; lit <= s.count; ++lit)
                QCOMPARE(s.top(lit), lit * (s.foot + s.height));
        }
    }

    void segmentedBar()
    {
        MeterRig rig;
        rig.look.setMeterSegments(true);
        rig.play(-15.3, -30.3);
        const MeterSegments s = MeterSegments::of(200, 1);
        const MeterItem::Drawn expected{ s.top(25), s.top(37), false }; // of 50
        QTRY_COMPARE(rig.meters[0]->drawn(), expected);
        // A change within a segment draws nothing.
        QTest::qWait(50);
        const int before = rig.paints();
        rig.play(-15.25, -30.25);
        QTest::qWait(50);
        QCOMPARE(rig.paints(), before);
        rig.play(0, 0);
        QTRY_COMPARE(rig.meters[0]->drawn().bar, s.length());
    }

    // What is on the screen, pixel by pixel. See tst_app_pixels in CMakeLists.txt.
    void segmentPixels()
    {
        if (!hasOpenGl_)
            QSKIP("There is no OpenGL.");
        MeterRig rig;
        if (rig.window.rendererInterface()->graphicsApi() == QSGRendererInterface::Software)
            QSKIP("Qt's software renderer draws no meters.");
        rig.over[0] = 1;
        rig.play(-300, 0); // no line
        QTRY_COMPARE(rig.meters[0]->drawn().bar, rig.meters[1]->drawn().bar);
        // The offscreen platform shows only the lower left part of a scaled window.
        constexpr int kBottom = 900;
        rig.window.resize(rig.window.width(), kBottom);
        for (int i = 0; i < 6; ++i) // where a row or the scrolling may put it
            rig.meters[size_t(i)]->setY(kBottom - 206 - i);
        QTest::qWait(100);
        const QImage smooth = rig.window.grabWindow();
        rig.look.setMeterSegments(true);
        QTRY_COMPARE(rig.meters[0]->drawn().bar, MeterSegments::of(int(200 * smooth.devicePixelRatio()),
                                                                   smooth.devicePixelRatio()).length());
        QTest::qWait(100);
        const QImage image = rig.window.grabWindow();
        const double ratio = image.devicePixelRatio();
        const QColor well = kWell;
        for (int i = 0; i < 6; ++i) {
            // From the bottom: runs of lit and of dark pixels.
            const int x = int((i * 10 + 4) * ratio);
            std::vector<int> runs;
            bool dark = false;
            const int bottom = int(std::floor((kBottom - i) * ratio)) - 2;
            for (int y = bottom; y > bottom - int(200 * ratio); --y) {
                const bool now = image.pixelColor(x, y) == well;
                if (runs.empty() || now != dark)
                    runs.push_back(0);
                ++runs.back();
                dark = now;
                if (now)
                    continue;
                const QColor a = image.pixelColor(x, y), b = smooth.pixelColor(x, y);
                const int off = std::max({ std::abs(a.red() - b.red()), std::abs(a.green() - b.green()),
                                           std::abs(a.blue() - b.blue()) });
                QVERIFY2(off <= 12, qPrintable(QStringLiteral("%1 for %2 at %3")
                                                   .arg(a.name(), b.name()).arg(y)));
            }
            const MeterSegments s = MeterSegments::of(int(200 * ratio), ratio);
            QVERIFY(int(runs.size()) >= 2 * s.count - 1);
            for (int run = 1; run < 2 * s.count - 1; ++run)
                QCOMPARE(runs[size_t(run)], run % 2 ? s.gap : s.height);
        }
    }

    // A meter with a frame, a ramp, shaded segments and a peak line of several rows.
    void shadedPixels()
    {
        if (!hasOpenGl_)
            QSKIP("There is no OpenGL.");
        MeterRig rig;
        if (rig.window.rendererInterface()->graphicsApi() == QSGRendererInterface::Software)
            QSKIP("Qt's software renderer draws no meters.");
        const QColor low(0x204060), high(0xc08040), edge(0x808000), middle(0xffffa0);
        rig.colors.frame = 2;
        rig.colors.shaded = 0.5;
        rig.colors.unlit = kWell;
        rig.colors.ramp = { low, high };
        rig.colors.rampAt = { 0, 1 };
        rig.colors.lineRows = { edge, middle, edge };
        rig.look.setMeterSegments(true);
        constexpr int kTop = 700; // in the part that can be seen, as above
        rig.window.resize(rig.window.width(), kTop + 206);
        for (int i : { 0, 1 }) {
            rig.meters[size_t(i)]->setOverLight(false);
            rig.meters[size_t(i)]->setY(kTop);
        }
        rig.peak[0] = 1;
        rig.rms[0] = float(dbToLevel(-30));
        rig.send();
        QTRY_VERIFY(rig.meters[0]->drawn().hold > 0);
        QTest::qWait(100);
        const QImage image = rig.window.grabWindow();
        const double ratio = image.devicePixelRatio();
        const auto at = [&](double x, double y) { return image.pixelColor(int(x * ratio), int((kTop + y) * ratio)); };
        const auto near = [](QColor a, QColor b) {
            return std::max({ std::abs(a.red() - b.red()), std::abs(a.green() - b.green()),
                              std::abs(a.blue() - b.blue()) }) <= 6;
        };
        QCOMPARE(at(0.5, 0.5), kWell); // a square corner
        QCOMPARE(at(1, 190), kWell); // the frame
        QCOMPARE(at(4, 205), kWell);
        // The lowest segment: dark, then bright
        QVERIFY2(near(at(4, 203), QColor(0x102030)), qPrintable(at(4, 203).name()));
        QVERIFY2(near(at(4, 200.6), low), qPrintable(at(4, 200.6).name()));
        QCOMPARE(at(4, 60), kWell); // above the bar
        QVERIFY(std::abs(rig.meters[0]->drawn().bar - 101 * ratio) <= 4 * ratio);
        const int top = int(std::lround((206 - 2) * ratio)) - rig.meters[0]->drawn().hold;
        const QColor first = image.pixelColor(int(4 * ratio), int(kTop * ratio) + top),
                     second = image.pixelColor(int(4 * ratio), int((kTop + 1.5) * ratio) + top);
        QCOMPARE(first, edge);
        QCOMPARE(second, middle);
        QCOMPARE(at(14, 100), kWell); // silent
    }

    void colours()
    {
        if (!hasOpenGl_)
            QSKIP("There is no OpenGL.");
        MeterRig rig;
        if (rig.window.rendererInterface()->graphicsApi() == QSGRendererInterface::Software)
            QSKIP("Qt's software renderer draws no meters.");
        constexpr int kTop = 700; // in the part that can be seen, as above
        rig.window.resize(rig.window.width(), kTop + 206);
        for (int i : { 0, 1 })
            rig.meters[size_t(i)]->setY(kTop);
        rig.peak[0] = rig.rms[0] = 1;
        rig.over[0] = 1;
        rig.send();
        QTRY_VERIFY(rig.meters[0]->drawn().over);
        QTest::qWait(100);
        const QImage image = rig.window.grabWindow();
        const auto at = [&](int x, int y) {
            return image.pixelColor((QPointF(x, kTop + y) * image.devicePixelRatio()).toPoint());
        };
        QCOMPARE(at(4, 2), kOver); // over
        const QColor low = at(4, 190), high = at(4, 13);
        QVERIFY2(low.green() > low.red() && low.green() > low.blue(), qPrintable(low.name()));
        QVERIFY2(high.red() > high.green(), qPrintable(high.name()));
        QCOMPARE(at(14, 100), kWell); // silent
    }
};

QTEST_MAIN(TestApp)
#include "tst_app.moc"
