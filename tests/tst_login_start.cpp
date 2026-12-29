// SPDX-License-Identifier: GPL-2.0-or-later
// Starting the service at login. SAFETY: systemctl is always FakeSystemctl's.
#include "app/login_start.h"
#include "app/service_launcher.h"
#include "fake_systemctl.h"

#include <QElapsedTimer>
#include <QSettings>
#include <QtTest>

using namespace hdsp;

namespace {

[[maybe_unused]] const bool offscreen =
    qEnvironmentVariableIsSet("QT_QPA_PLATFORM") || qputenv("QT_QPA_PLATFORM", "offscreen");

const QString kEnable = QStringLiteral("--user enable hdspmixerd.service");
const QString kDisable = QStringLiteral("--user disable hdspmixerd.service");

struct Login : LoginStart {
    explicit Login(const FakeSystemctl &fake, Timing timing = {})
        : LoginStart(fake.program(), fake.settingsFile(), timing)
    {
    }
    // Until it knows. Reading always ends with this signal.
    bool read()
    {
        QSignalSpy spy(this, &LoginStart::changed);
        refresh();
        return spy.count() > 0 || spy.wait(4000);
    }
};

} // namespace

class TestLoginStart : public QObject {
    Q_OBJECT
private slots:
    void whichProgram()
    {
        const QString usual = servicePlaces(false).socket;
        QCOMPARE(loginStartProgram(false, {}, false), QString("systemctl"));
        QCOMPARE(loginStartProgram(false, usual, false), QString("systemctl"));
        QCOMPARE(loginStartProgram(true, {}, false), QString());
        QCOMPARE(loginStartProgram(true, usual, false), QString());
        QCOMPARE(loginStartProgram(false, "/tmp/other.sock", false), QString()); // whatever is there
        QCOMPARE(loginStartProgram(false, {}, true), QString());
        QCOMPARE(loginStartProgram(false, {}, false, true), QString()); // in an AppImage
    }

    // As with the simulated card.
    void withoutAProgram()
    {
        FakeSystemctl fake;
        LoginStart login({}, fake.settingsFile());
        login.refresh();
        login.setOn(true);
        login.answer(true);
        login.answer(false);
        login.refresh();
        QTest::qWait(100);
        QVERIFY(!login.available() && !login.on() && !login.asking() && !login.busy());
        QCOMPARE(login.problem(), QString());
        QVERIFY(login.findChildren<QProcess *>().isEmpty());
        QVERIFY(!QFile::exists(fake.settingsFile()));
    }

    void states_data()
    {
        QTest::addColumn<QString>("state");
        QTest::addColumn<bool>("available");
        QTest::addColumn<bool>("on");
        QTest::newRow("disabled") << "disabled" << true << false;
        QTest::newRow("enabled") << "enabled" << true << true;
        QTest::newRow("until the next start") << "enabled-runtime" << true << false;
        QTest::newRow("linked") << "linked" << true << false;
        QTest::newRow("linked until the next start") << "linked-runtime" << true << false;
        for (const char *state : { "static", "masked", "masked-runtime", "indirect", "alias", "generated",
                                   "transient", "bad", "not-found", "", "something new" })
            QTest::newRow(state) << state << false << false;
    }
    void states()
    {
        QFETCH(QString, state);
        QFETCH(bool, available);
        QFETCH(bool, on);
        FakeSystemctl fake;
        fake.put(state);
        Login login(fake);
        QVERIFY(!login.available() && !login.asking());
        QTest::qWait(50);
        QCOMPARE(fake.calls(), QStringList()); // nothing before it is asked to
        QVERIFY(login.read());
        QCOMPARE(login.available(), available);
        QCOMPARE(login.on(), on);
        QCOMPARE(login.asking(), available && !on);
        QCOMPARE(login.problem(), QString());
        QCOMPARE(fake.calls(), QStringList({ "--user show --property=LoadState --value hdspmixerd.service",
                                             "--user is-enabled hdspmixerd.service" }));
    }

    void noSystemd_data()
    {
        QTest::addColumn<QString>("script");
        QTest::newRow("no systemctl") << QString();
        QTest::newRow("no manager") << "echo 'Failed to connect to bus: No medium found' >&2; exit 1";
        // Without a manager it may look at the files by itself.
        QTest::newRow("no manager, but files") << "[ $2 = show ] && exit 1";
        QTest::newRow("not installed") << "[ $2 = show ] && echo not-found && exit";
        QTest::newRow("masked") << "[ $2 = show ] && echo masked && exit";
        QTest::newRow("hangs") << "exec sleep 5";
        QTest::newRow("hangs later") << "[ $2 = is-enabled ] && exec sleep 5";
    }
    void noSystemd()
    {
        QFETCH(QString, script);
        FakeSystemctl fake;
        if (!script.isEmpty())
            fake.put("disabled", script);
        Login login(fake, { .readMs = 300 });
        QVERIFY(login.read());
        QVERIFY(!login.available() && !login.on() && !login.asking());
        QCOMPARE(login.problem(), QString());
        login.setOn(true);
        login.answer(true);
        login.answer(false);
        QTest::qWait(50);
        QCOMPARE(fake.changes(), QStringList());
    }

    void yes()
    {
        FakeSystemctl fake;
        fake.put("disabled");
        {
            Login login(fake);
            QVERIFY(login.read());
            login.answer(true);
            QVERIFY(login.on() && login.busy());
            QVERIFY(login.asking()); // it might fail
            login.answer(true); // a double-click
            QTRY_VERIFY(!login.busy());
            QVERIFY(login.on() && !login.asking());
            QCOMPARE(login.problem(), QString());
        }
        QCOMPARE(fake.changes(), QStringList(kEnable));
        // Turned off elsewhere later. That is an answer, too.
        fake.setState("disabled");
        Login login(fake);
        QVERIFY(login.read());
        QVERIFY(login.available() && !login.on() && !login.asking());
    }

    void notNow()
    {
        FakeSystemctl fake;
        fake.put("disabled");
        {
            Login login(fake);
            QVERIFY(login.read());
            login.answer(false);
            QVERIFY(!login.asking() && !login.on());
            QTRY_VERIFY(!login.busy());
            QCOMPARE(login.problem(), QString());
        }
        QCOMPARE(fake.changes(), QStringList(kDisable));
        QCOMPARE(QSettings(fake.settingsFile(), QSettings::IniFormat).allKeys(), QStringList("startAtLogin"));
        Login login(fake);
        QVERIFY(login.read());
        QVERIFY(login.available() && !login.asking());
    }

    // "disable" would remove the unit itself.
    void notNowKeepsALinkedUnit()
    {
        FakeSystemctl fake;
        fake.put("linked");
        Login login(fake);
        QVERIFY(login.read());
        login.answer(false);
        QVERIFY(!login.asking() && !login.busy());
        QTest::qWait(50);
        QCOMPARE(fake.changes(), QStringList());
        // But it can be turned on and off.
        login.setOn(true);
        QTRY_VERIFY(!login.busy());
        login.setOn(false);
        QTRY_VERIFY(!login.busy());
        QCOMPARE(fake.changes(), QStringList({ kEnable, kDisable }));
    }

    void notAnsweredYet()
    {
        FakeSystemctl fake;
        fake.put("disabled");
        QSettings(fake.settingsFile(), QSettings::IniFormat).setValue("startAtLogin", "perhaps");
        for (int i = 0; i < 2; ++i) {
            Login login(fake);
            QVERIFY(login.read());
            QVERIFY(login.asking());
        }
        QCOMPARE(fake.changes(), QStringList());
    }

    void theSwitch()
    {
        FakeSystemctl fake;
        fake.put("disabled");
        Login login(fake);
        QVERIFY(login.read());
        login.setOn(true);
        QVERIFY(login.on() && !login.asking()); // answered
        QTRY_VERIFY(!login.busy());
        QVERIFY(login.on());
        login.setOn(false);
        QVERIFY(!login.on());
        QTRY_VERIFY(!login.busy());
        QCOMPARE(fake.changes(), QStringList({ kEnable, kDisable }));
        // Another program changes it.
        fake.setState("enabled");
        QVERIFY(login.read());
        QVERIFY(login.on());
    }

    // A change of mind while it works. The last word counts.
    void changeOfMind()
    {
        FakeSystemctl fake;
        fake.put("disabled", "[ $2 = enable ] && sleep 0.2");
        Login login(fake);
        QVERIFY(login.read());
        login.answer(true);
        QTRY_COMPARE(fake.changes().size(), 1);
        login.refresh(); // does not disturb it
        login.answer(false);
        QVERIFY(!login.asking() && !login.on());
        QTRY_VERIFY(!login.busy());
        QVERIFY(!login.on());
        QCOMPARE(fake.changes(), QStringList({ kEnable, kDisable }));
        QCOMPARE(fake.state(), QString("disabled"));

        login.setOn(true);
        login.setOn(false);
        login.setOn(true);
        QTRY_VERIFY(!login.busy());
        QCOMPARE(fake.changes().size(), 3);
        QCOMPARE(fake.state(), QString("enabled"));
    }

    // The page has just been opened, and is still reading.
    void changeWhileReading()
    {
        FakeSystemctl fake;
        fake.put("disabled");
        Login login(fake);
        QVERIFY(login.read());
        fake.put("disabled", "[ $2 = show ] && [ ! -e slow ] && touch slow && exec sleep 5");
        login.refresh();
        QTest::qWait(50);
        login.setOn(true);
        QTRY_VERIFY(!login.busy());
        QVERIFY(login.on() && login.available());
        QCOMPARE(fake.state(), QString("enabled"));
    }

    void failure()
    {
        FakeSystemctl fake;
        fake.put("disabled", "[ $2 = enable ] && printf 'Hm.\\nAccess denied\\n' >&2 && exit 1");
        Login login(fake);
        QVERIFY(login.read());
        login.answer(true);
        QTRY_VERIFY(!login.busy());
        QVERIFY(!login.on() && login.available());
        QVERIFY2(login.problem().contains("Access denied"), qPrintable(login.problem()));
        QVERIFY(!login.problem().contains("Hm."));
        QVERIFY(login.asking());
        fake.put("disabled");
        login.answer(true);
        QCOMPARE(login.problem(), QString());
        QTRY_VERIFY(!login.busy());
        QVERIFY(login.on() && !login.asking());

        fake.put("enabled", "[ $2 = disable ] && exit 1");
        login.setOn(false);
        QTRY_VERIFY(!login.busy());
        QVERIFY(login.on());
        QVERIFY(!login.problem().isEmpty());
        QVERIFY(login.read()); // the page is opened again
        QCOMPARE(login.problem(), QString());
    }

    // It cannot even say any more how things are.
    void failureBecauseSystemdHasGone()
    {
        FakeSystemctl fake;
        fake.put("disabled");
        Login login(fake);
        QVERIFY(login.read());
        fake.put("disabled", "echo 'Failed to connect to bus' >&2; exit 1");
        login.answer(true);
        QTRY_VERIFY(!login.busy());
        QVERIFY(!login.on() && login.available() && login.asking());
        QVERIFY(login.problem().contains("Failed to connect to bus"));
        QFile::remove(fake.program());
        login.setOn(true);
        QTRY_VERIFY(!login.busy());
        QVERIFY(!login.on() && login.available());
        QVERIFY(!login.problem().isEmpty());
    }

    void changeHangs()
    {
        FakeSystemctl fake;
        fake.put("disabled", "[ $2 = enable ] && exec sleep 5");
        Login login(fake, { .changeMs = 1000 });
        QVERIFY(login.read());
        QElapsedTimer time;
        time.start();
        login.setOn(true);
        QVERIFY(time.elapsed() < 1000); // it does not wait
        QVERIFY(login.busy());
        QTRY_VERIFY(!login.busy());
        QVERIFY(!login.on());
        QVERIFY2(login.problem().contains("did not respond"), qPrintable(login.problem()));
    }

    // The administrator has turned it on for everybody.
    void staysOn()
    {
        FakeSystemctl fake;
        fake.put("enabled", "[ $2 = disable ] && exit 0");
        Login login(fake);
        QVERIFY(login.read());
        login.setOn(false);
        QTRY_VERIFY(!login.busy());
        QVERIFY(login.on());
        QVERIFY2(login.problem().contains("all users"), qPrintable(login.problem()));
    }

    // The window is closed right after the click.
    void quittingLetsItFinish()
    {
        FakeSystemctl fake;
        fake.put("disabled", "[ $2 = enable ] && sleep 0.2");
        {
            Login login(fake);
            QVERIFY(login.read());
            login.answer(true);
        }
        QCOMPARE(fake.state(), QString("enabled"));

        fake.put("disabled", "exec sleep 5");
        QElapsedTimer time;
        time.start();
        {
            Login login(fake, { .quitMs = 200 });
            login.refresh();
        }
        QVERIFY(time.elapsed() < 1000);
    }
};

QTEST_MAIN(TestLoginStart)
#include "tst_login_start.moc"
