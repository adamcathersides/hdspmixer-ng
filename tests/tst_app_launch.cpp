// SPDX-License-Identifier: GPL-2.0-or-later
// Starting the service, by the launcher and by the whole program.
//
// SAFETY: hdspmixerd uses the real card unless told otherwise. So every service
// here gets its arguments from simArguments(), hdspmixer-ng is only ever run by
// runApp(), which passes --sim, and systemctl is always a script of ours. What
// launchPlan says about the real card is looked at, and never carried out.
#include "app/look.h"
#include "app/qml_types.h"
#include "app/service_launcher.h"
#include "app/window_memory.h"
#include "client/mixer_client.h"
#include "ipc/frame.h"
#include "ipc/messages.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QLocalServer>
#include <QLocalSocket>
#include <QProcess>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include <pty.h>
#include <sys/file.h>
#include <sys/wait.h>
#include <unistd.h>

#include <csignal>
#include <memory>

using namespace hdsp;

namespace {

// Also when it is not started by ctest: no windows on somebody's desktop.
[[maybe_unused]] const bool offscreen =
    qEnvironmentVariableIsSet("QT_QPA_PLATFORM") || qputenv("QT_QPA_PLATFORM", "offscreen");

QByteArray readFile(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

// Everything that a test starts or writes is in here, and ends with it.
struct World {
    QTemporaryDir dir;

    World()
    {
        // For the programs we start, and for our own use of the same functions.
        for (const auto &[variable, name] : { std::pair("XDG_RUNTIME_DIR", "run"),
                                              std::pair("XDG_CONFIG_HOME", "config"),
                                              std::pair("XDG_STATE_HOME", "state"),
                                              std::pair("XDG_CACHE_HOME", "cache"),
                                              std::pair("HOME", "home"), std::pair("PATH", "bin") }) {
            const QString path = dir.filePath(QString::fromLatin1(name));
            QDir().mkpath(path);
            QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
            qputenv(variable, QFile::encodeName(path));
        }
        qunsetenv("DBUS_SESSION_BUS_ADDRESS");
        script("bin/systemctl", "echo not-found");
    }
    ~World()
    {
        for (const qint64 pid : services())
            ::kill(pid_t(pid), SIGTERM);
        if (!QTest::qWaitFor([this] { return services().isEmpty(); }, 3000))
            for (const qint64 pid : services())
                ::kill(pid_t(pid), SIGKILL);
    }
    QString path(const QString &name) const { return dir.filePath(name); }
    QString socket() const { return path("run/test.sock"); }

    // A program that notes how it was called, in <name>.calls.
    QString script(const QString &name, const QString &text) const
    {
        const QString file = path(name);
        QFile f(file);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
            qFatal("%s", qPrintable(f.errorString()));
        f.write(QStringLiteral("#!/bin/sh\necho \"$*\" >> '%1.calls'\n%2\n").arg(file, text).toUtf8());
        f.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        return file;
    }
    QByteArrayList calls(const QString &name) const
    {
        const QByteArray text = readFile(path(name + ".calls")).trimmed();
        return text.isEmpty() ? QByteArrayList() : text.split('\n');
    }

    QStringList simArguments() const
    {
        return { "--card", "sim", "--socket", socket(), "--config", path("config/test") };
    }
    LaunchPlan plan(const QStringList &programs = { HDSPMIXERD_PATH }) const
    {
        return { .unit = {}, .programs = programs, .arguments = simArguments(),
                 .logFile = path("state/logs/test.log"),
                 .environment = {},
                 .stopCommand = "hdspmixerd --stop",
                 .systemctl = path("no systemctl"), .journalctl = path("no journalctl") };
    }

    // The processes of hdspmixerd that have to do with this directory.
    QList<qint64> services() const
    {
        QList<qint64> pids;
        for (const QString &pid : QDir("/proc").entryList({ "[0-9]*" }, QDir::Dirs)) {
            const QByteArray comm = readFile("/proc/" + pid + "/comm").trimmed();
            if (comm == "hdspmixerd"
                && readFile("/proc/" + pid + "/cmdline").contains(QFile::encodeName(dir.path())))
                pids.append(pid.toLongLong());
        }
        return pids;
    }
};

// A window of its own, as far as the service is concerned.
struct App {
    MixerClient client;
    ServiceLauncher launcher;
    App(const World &world, const LaunchPlan &plan, ServiceLauncher::Timing timing = {})
        : client(world.socket()), launcher(client, plan, timing)
    {
        client.setStopCommand(plan.stopCommand);
    }
    bool failed() const { return !launcher.starting() && !launcher.problem().isEmpty(); }
};

// The whole program in a terminal of its own, with the simulated card.
struct Terminal {
    int master = -1;
    pid_t pid = -1;

    void runApp(const QStringList &extra = {})
    {
        QByteArrayList arguments{ HDSPMIXER_PATH, "--sim" };
        for (const QString &argument : extra)
            arguments.append(argument.toLocal8Bit());
        std::vector<char *> argv;
        for (QByteArray &argument : arguments)
            argv.push_back(argument.data());
        argv.push_back(nullptr);
        pid = ::forkpty(&master, nullptr, nullptr, nullptr);
        if (pid == 0) {
            ::execv(argv[0], argv.data());
            ::_exit(127);
        }
        QVERIFY(pid > 0);
    }
    void close()
    {
        if (master >= 0)
            ::close(std::exchange(master, -1));
    }
    bool ended()
    {
        if (pid > 0 && ::waitpid(pid, nullptr, WNOHANG) == pid)
            pid = -1;
        return pid < 0;
    }
    ~Terminal()
    {
        close();
        if (!QTest::qWaitFor([this] { return ended(); }, 3000)) {
            ::kill(pid, SIGKILL);
            ::waitpid(pid, nullptr, 0);
        }
    }
};

} // namespace

class TestAppLaunch : public QObject {
    Q_OBJECT
private slots:
    // --- What would be done, only looked at

    void places()
    {
        World world;
        const ServicePlaces real = servicePlaces(false), sim = servicePlaces(true);
        QCOMPARE(real.socket, defaultSocketPath());
        QCOMPARE(real.configDir, world.path("config/hdspmixer-ng"));
        QCOMPARE(real.logFile, world.path("state/hdspmixer-ng/hdspmixerd.log"));
        QCOMPARE(sim.socket, world.path("run/hdspmixer-ng-sim.sock"));
        QCOMPARE(sim.configDir, world.path("config/hdspmixer-ng-sim"));
        QCOMPARE(sim.logFile, world.path("state/hdspmixer-ng/hdspmixerd-sim.log"));
    }

    void plans()
    {
        World world;
        QDir().mkpath(world.path("app"));
        const QString app = world.path("app"), beside = world.script("app/hdspmixerd", "exit 1");
        const QString installed = world.script("bin/hdspmixerd", "exit 1");
        const auto card = [](const LaunchPlan &plan) {
            return plan.arguments.value(plan.arguments.indexOf("--card") + 1);
        };
        const auto socket = [](const LaunchPlan &plan) {
            return plan.arguments.value(plan.arguments.indexOf("--socket") + 1);
        };

        LaunchPlan plan = launchPlan(false, app);
        QCOMPARE(plan.unit, QString("hdspmixerd.service"));
        QCOMPARE(plan.programs, QStringList({ beside, installed }));
        QCOMPARE(card(plan), QString("alsa"));
        QCOMPARE(socket(plan), defaultSocketPath());
        QCOMPARE(launchPlan(false, app, defaultSocketPath()).arguments, plan.arguments);
        // Never a second service for the real card
        QVERIFY(launchPlan(false, app, world.socket()).isEmpty());

        plan = launchPlan(true, app);
        QVERIFY(plan.unit.isEmpty()); // that is the one for the real card
        QCOMPARE(card(plan), QString("sim"));
        QCOMPARE(socket(plan), servicePlaces(true).socket);
        QCOMPARE(socket(launchPlan(true, app, world.socket())), world.socket());

        // In a build directory, what was built with the program
        QFile cache(world.path("app/CMakeCache.txt"));
        QVERIFY(cache.open(QIODevice::WriteOnly));
        plan = launchPlan(false, app);
        QVERIFY(plan.unit.isEmpty());
        QCOMPARE(plan.programs.value(0), beside);
        QVERIFY(QFile::remove(beside));
        QCOMPARE(launchPlan(false, app).unit, QString("hdspmixerd.service"));
    }

    void whichAppImage()
    {
        World world;
        for (const char *dir : { "mount/usr/bin", "mount2/usr/bin", "appimage_extracted_1a/usr/bin", "installed" })
            QDir().mkpath(world.path(dir));
        const QString file = world.script("our mixer.AppImage", "exit 1");
        const QString inside = world.path("mount/usr/bin");
        AppImage own = ownAppImage(inside, world.path("mount"), file);
        QCOMPARE(own.file, file);
        QVERIFY(!own.unpacked);
        own = ownAppImage(world.path("appimage_extracted_1a/usr/bin"), world.path("appimage_extracted_1a"), file);
        QCOMPARE(own.file, file);
        QVERIFY(own.unpacked);
        // TMPDIR may be a link.
        QVERIFY(QFile::link(world.path("mount"), world.path("link")));
        QCOMPARE(ownAppImage(inside, world.path("link"), file).file, file);

        // Inherited from another AppImage, such as a terminal
        QCOMPARE(ownAppImage(world.path("installed"), world.path("mount"), file).file, QString());
        QCOMPARE(ownAppImage(world.path("mount2/usr/bin"), world.path("mount"), file).file, QString());
        QCOMPARE(ownAppImage(inside, world.path("gone"), file).file, QString());
        QCOMPARE(ownAppImage(inside, {}, file).file, QString());
        QCOMPARE(ownAppImage(inside, world.path("mount"), {}).file, QString());
        QCOMPARE(ownAppImage(inside, world.path("mount"), world.path("gone.AppImage")).file, QString());
        QCOMPARE(ownAppImage(inside, world.path("mount"), world.path("mount")).file, QString());
        QVERIFY(QFile::setPermissions(file, QFile::ReadOwner));
        QCOMPARE(ownAppImage(inside, world.path("mount"), file).file, QString());
    }

    void plansInAnAppImage()
    {
        World world;
        QDir().mkpath(world.path("app"));
        world.script("app/hdspmixerd", "exit 1"); // goes when the window does
        world.script("bin/hdspmixerd", "exit 1"); // another version
        const QString app = world.path("app"), file = "/opt/our mixer.AppImage";

        LaunchPlan plan = launchPlan(false, app, {}, { file });
        QCOMPARE(plan.unit, QString());
        QCOMPARE(plan.programs, QStringList(file));
        QCOMPARE(plan.arguments, QStringList("--service") + launchPlan(false, app).arguments);
        QCOMPARE(plan.environment, QStringList());
        QCOMPARE(plan.stopCommand, QString("'/opt/our mixer.AppImage' --service --stop"));
        QCOMPARE(launchPlan(true, app, {}, { file }).stopCommand,
                 QString("'/opt/our mixer.AppImage' --service --stop --sim"));
        // Never a second service for the real card
        QVERIFY(launchPlan(false, app, world.socket(), { file }).isEmpty());

        plan = launchPlan(false, app, {}, { file, true });
        QCOMPARE(plan.programs, QStringList(file));
        QCOMPARE(plan.environment, QStringList({ "APPIMAGE_EXTRACT_AND_RUN=1",
                                                 "TMPDIR=" + world.path("cache/hdspmixer-ng") }));
        QCOMPARE(plan.stopCommand,
                 QString("'/opt/our mixer.AppImage' --appimage-extract-and-run --service --stop"));
        QCOMPARE(launchPlan(false, app).environment, QStringList());
    }

    void startsTheServiceOfAnAppImage()
    {
        World world;
        // Does what AppRun does, and notes its environment.
        const QString file = world.script("mixer.AppImage",
            QStringLiteral("echo \"$TMPDIR\" > '%1'\n[ \"$1\" = --service ] || exit 9\nshift\nexec '%2' \"$@\"")
                .arg(world.path("tmpdir"), HDSPMIXERD_PATH));
        LaunchPlan plan = world.plan({ file });
        plan.arguments.prepend("--service");
        plan.environment = { "TMPDIR=" + world.path("a=b") };
        App app(world, plan);
        app.launcher.start();
        QTRY_VERIFY_WITH_TIMEOUT(app.client.connected(), 6000);
        QCOMPARE(readFile(world.path("tmpdir")).trimmed(), QFile::encodeName(world.path("a=b")));
        QVERIFY(QFileInfo(world.path("a=b")).isDir());
    }

    void appImageGone()
    {
        World world;
        LaunchPlan plan = world.plan({ world.path("gone.AppImage") });
        plan.arguments.prepend("--service");
        App app(world, plan);
        app.launcher.start();
        QTRY_VERIFY(app.failed());
        QVERIFY2(app.launcher.problem().startsWith(world.path("gone.AppImage")), qPrintable(app.launcher.problem()));
    }

    void stopCommands()
    {
        World world;
        QDir().mkpath(world.path("my app"));
        const QString app = world.path("my app"), beside = world.script("my app/hdspmixerd", "exit 1");
        const QString quoted = u'\'' + beside + u'\'';
        QCOMPARE(launchPlan(false, app).stopCommand, quoted + " --stop");
        QCOMPARE(launchPlan(true, app).stopCommand, quoted + " --stop --sim");
        QCOMPARE(launchPlan(false, app, "/tmp/a.sock").stopCommand, quoted + " --stop --socket /tmp/a.sock");
        QCOMPARE(launchPlan(true, app, "/tmp/a.sock").stopCommand, quoted + " --stop --socket /tmp/a.sock");
        // Installed, the name will do.
        const QString installed = world.script("bin/hdspmixerd", "exit 1");
        QCOMPARE(launchPlan(false, world.path("bin")).stopCommand, QString("hdspmixerd --stop"));
        QCOMPARE(launchPlan(false, world.path("none")).stopCommand, QString("hdspmixerd --stop"));
    }

    // --- The launcher

    void startsTheService()
    {
        World world;
        QElapsedTimer time;
        time.start();
        App app(world, world.plan());
        QVERIFY(!app.launcher.starting());
        app.launcher.start();
        QVERIFY(app.launcher.starting());
        QTRY_VERIFY_WITH_TIMEOUT(app.client.connected(), 2000);
        qInfo("connected after %lld ms", time.elapsed());
        QVERIFY(!app.launcher.starting());
        QCOMPARE(app.launcher.problem(), QString());
        QCOMPARE(world.services().size(), 1);
        QVERIFY(readFile(world.path("state/logs/test.log")).contains("started on"));
        // Nobody else's business
        QCOMPARE(QFile::permissions(world.path("state/logs/test.log"))
                     & (QFile::ReadGroup | QFile::WriteGroup | QFile::ReadOther | QFile::WriteOther),
                 QFile::Permissions());
        app.launcher.start(); // there is one already
        QVERIFY(!app.launcher.starting());
    }

    void usesTheServiceThatRuns()
    {
        World world;
        QProcess service;
        service.start(HDSPMIXERD_PATH, world.simArguments());
        QVERIFY(service.waitForStarted());
        QTRY_VERIFY(QFile::exists(world.socket()));
        App app(world, world.plan({ world.script("bin/other", "exit 1") }));
        app.launcher.start();
        QTRY_VERIFY(app.client.connected());
        QTest::qWait(300);
        QCOMPARE(world.calls("bin/other"), QByteArrayList());
        service.terminate();
        QVERIFY(service.waitForFinished());
        QTRY_VERIFY(!app.client.connected());
        // The user may have stopped it on purpose.
        QTest::qWait(300);
        QVERIFY(!app.launcher.starting());
        QCOMPARE(world.calls("bin/other"), QByteArrayList());
    }

    void startsAnotherAtOnce()
    {
        World world;
        App app(world, world.plan());
        app.launcher.start();
        QTRY_VERIFY(app.client.connected());
        const QList<qint64> first = world.services();
        ::kill(pid_t(first.value(0)), SIGTERM);
        QTRY_VERIFY(!app.client.connected());
        app.launcher.start(); // the client has not noticed yet that there is none
        QTRY_VERIFY_WITH_TIMEOUT(app.client.connected(), 2000);
        QTRY_COMPARE(world.services().size(), 1);
        QVERIFY(world.services() != first);
    }

    void startsTheUnit()
    {
        World world;
        LaunchPlan plan = world.plan({ world.script("bin/other", "exit 1") });
        plan.unit = "hdspmixerd.service";
        plan.systemctl = world.script(
            "bin/systemctl", QStringLiteral("case \"$2\" in\n"
                                            "show) echo loaded ;;\n"
                                            "start) '%1' '%2' > /dev/null 2>&1 < /dev/null & ;;\n"
                                            "esac").arg(HDSPMIXERD_PATH, world.simArguments().join("' '")));
        App app(world, plan);
        app.launcher.start();
        QTRY_VERIFY_WITH_TIMEOUT(app.client.connected(), 2000);
        QCOMPARE(world.calls("bin/systemctl"),
                 QByteArrayList({ "--user show --property=LoadState --value hdspmixerd.service",
                                  "--user start hdspmixerd.service" }));
        QCOMPARE(world.calls("bin/other"), QByteArrayList());
        QCOMPARE(world.services().size(), 1);
    }

    void withoutTheUnit_data()
    {
        QTest::addColumn<QString>("systemctl");
        QTest::newRow("not installed") << "echo not-found";
        QTest::newRow("masked") << "echo masked";
        QTest::newRow("no systemd") << "echo 'Failed to connect to bus' >&2; exit 1";
        QTest::newRow("no systemctl") << QString();
    }
    void withoutTheUnit()
    {
        QFETCH(QString, systemctl);
        World world;
        LaunchPlan plan = world.plan();
        plan.unit = "hdspmixerd.service";
        if (!systemctl.isEmpty())
            plan.systemctl = world.script("bin/systemctl", systemctl);
        App app(world, plan);
        app.launcher.start();
        QTRY_VERIFY_WITH_TIMEOUT(app.client.connected(), 2000);
        QVERIFY(world.calls("bin/systemctl").size() == !systemctl.isEmpty());
    }

    void unitFails()
    {
        World world;
        LaunchPlan plan = world.plan({ world.script("bin/other", "exit 1") });
        plan.unit = "hdspmixerd.service";
        plan.systemctl = world.script("bin/systemctl", "[ \"$2\" = show ] && echo loaded && exit\n"
                                                       "echo 'Unit is broken.' >&2; exit 1");
        App app(world, plan);
        app.launcher.start();
        QTRY_VERIFY(app.failed());
        QVERIFY2(app.launcher.problem().contains("Unit is broken."), qPrintable(app.launcher.problem()));
        QVERIFY(app.launcher.problem().contains("journalctl"));
        QCOMPARE(world.calls("bin/other"), QByteArrayList());
    }

    void unitDoesNotAnswer()
    {
        World world;
        LaunchPlan plan = world.plan();
        plan.unit = "hdspmixerd.service";
        plan.systemctl = world.script("bin/systemctl", "[ \"$2\" = show ] && echo loaded; exit 0");
        plan.journalctl = world.script("bin/journalctl", "echo 'hdspmixerd: No room.'");
        App app(world, plan, { 20, 300 });
        app.launcher.start();
        QTRY_VERIFY(app.failed());
        QVERIFY2(app.launcher.problem().contains("“No room.”"), qPrintable(app.launcher.problem()));
        QCOMPARE(world.services().size(), 0);
    }

    void programFails()
    {
        World world;
        const QString program = world.script("bin/broken", "echo 'hdspmixerd: First.' >&2; exit 1");
        App app(world, world.plan({ world.path("bin/none"), program }));
        app.launcher.start();
        QTRY_VERIFY(app.failed());
        QVERIFY2(app.launcher.problem().contains("“First.”"), qPrintable(app.launcher.problem()));
        QVERIFY(app.launcher.problem().contains(world.path("state/logs/test.log")));
        QCOMPARE(world.calls("bin/broken").size(), 1);

        // What an earlier one said is no longer true.
        world.script("bin/broken", "exit 1");
        app.launcher.start();
        QCOMPARE(app.launcher.problem(), QString());
        QTRY_VERIFY(app.failed());
        QVERIFY2(!app.launcher.problem().contains("First."), qPrintable(app.launcher.problem()));

        world.script("bin/broken", QStringLiteral("exec '%1' \"$@\"").arg(HDSPMIXERD_PATH));
        app.launcher.start();
        QTRY_VERIFY(app.client.connected());
        QCOMPARE(app.launcher.problem(), QString());
    }

    void noProgram()
    {
        World world;
        App app(world, world.plan({ world.path("bin/none") }));
        app.launcher.start();
        QTRY_VERIFY(app.failed());
        QVERIFY(app.launcher.problem().contains("not found"));
    }

    // Not a reason to leave the user without a service.
    void logCannotBeWritten()
    {
        World world;
        LaunchPlan plan = world.plan();
        plan.logFile = "/proc/no/such.log";
        App app(world, plan);
        app.launcher.start();
        QTRY_VERIFY_WITH_TIMEOUT(app.client.connected(), 2000);
    }

    void programDoesNotAnswer()
    {
        World world;
        App app(world, world.plan({ world.script("bin/slow", "exec /bin/sleep 1") }), { 20, 300 });
        app.launcher.start();
        QTRY_VERIFY(app.failed());
        QVERIFY(app.launcher.problem().contains("does not respond"));
        // It may still come.
        QProcess service;
        service.start(HDSPMIXERD_PATH, world.simArguments());
        QTRY_VERIFY(app.client.connected());
        QCOMPARE(app.launcher.problem(), QString());
        service.terminate();
        QVERIFY(service.waitForFinished());
    }

    void noSecondServiceBesideOne_data()
    {
        QTest::addColumn<bool>("old");
        QTest::newRow("hangs") << false;
        QTest::newRow("older") << true;
    }
    void noSecondServiceBesideOne()
    {
        QFETCH(bool, old);
        World world;
        QLocalServer server;
        QVERIFY(server.listen(world.socket()));
        connect(&server, &QLocalServer::newConnection, &server, [&] {
            QLocalSocket *const socket = server.nextPendingConnection();
            if (!old)
                return;
            socket->write(encodeFrame(FrameType::Json, buildEvent(Error{ "Old.", 0 })));
            socket->disconnectFromServer();
        });
        if (old)
            QTest::ignoreMessage(QtWarningMsg, "The mixer service says: Old.");
        App app(world, world.plan({ world.script("bin/other", "exit 1") }), { 50, 400 });
        app.launcher.start();
        QTRY_VERIFY(!app.launcher.starting());
        QCOMPARE(app.launcher.problem().contains("hdspmixerd --stop"), !old);
        QCOMPARE(app.client.lastError().contains("hdspmixerd --stop"), old);
        QCOMPARE(world.calls("bin/other"), QByteArrayList());
    }

    void severalAtOnce()
    {
        for (int round = 0; round < 5; ++round) {
            World world;
            std::vector<std::unique_ptr<App>> apps;
            for (int i = 0; i < 4; ++i)
                apps.push_back(std::make_unique<App>(world, world.plan()));
            for (const auto &app : apps)
                app->launcher.start();
            for (const auto &app : apps) {
                QTRY_VERIFY_WITH_TIMEOUT(app->client.connected(), 3000);
                QCOMPARE(app->launcher.problem(), QString());
            }
            QTRY_COMPARE(world.services().size(), 1);
        }
    }

    // One that is on its way out still has the lock, but answers nobody.
    void waitsForAnotherToEnd()
    {
        World world;
        QFile lock(world.socket() + ".lock");
        QVERIFY(lock.open(QIODevice::ReadWrite));
        QCOMPARE(::flock(lock.handle(), LOCK_EX | LOCK_NB), 0);
        App app(world, world.plan());
        app.launcher.start();
        QTest::qWait(400);
        QVERIFY(app.launcher.starting());
        lock.close();
        QTRY_VERIFY_WITH_TIMEOUT(app.client.connected(), 2000);
        QCOMPARE(world.services().size(), 1);
    }

    // --- The window

    void closingTheWindowLeavesTheService()
    {
        World world;
        {
            App app(world, world.plan());
            MixerForeign::instance = &app.client;
            LauncherForeign::instance = &app.launcher;
            WindowMemory memory(world.path("config/window.ini"));
            Look look(world.path("config/window.ini"));
            Look::instance = &look;
            QElapsedTimer time;
            time.start();
            app.launcher.start();
            QQmlApplicationEngine engine;
            engine.setInitialProperties({ { "memory", QVariant::fromValue(&memory) } });
            engine.loadFromModule("Hdspmixer", "Main");
            QCOMPARE(engine.rootObjects().size(), 1);
            QCOMPARE(engine.singletonInstance<Look *>("Hdspmixer", "Look"), &look);
            auto *const window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
            // It is there before the service is.
            QVERIFY(window->isVisible());
            QVERIFY(!window->property("ready").toBool());
            QVERIFY(!app.client.connected());
            qInfo("window after %lld ms", time.elapsed());
            QTRY_VERIFY_WITH_TIMEOUT(window->property("ready").toBool(), 2000);
            qInfo("mixer after %lld ms", time.elapsed());
            QVERIFY(window->close());
        }
        QTest::qWait(200);
        QCOMPARE(world.services().size(), 1);
        MixerClient next(world.socket());
        QTRY_VERIFY(next.connected());
        QVERIFY(QFile::exists(world.path("config/window.ini")));
    }

    // --- The whole program

    void theServiceOutlivesTheTerminal_data()
    {
        QTest::addColumn<bool>("hangUp");
        QTest::newRow("Ctrl+C") << false;
        QTest::newRow("closed") << true;
    }
    void theServiceOutlivesTheTerminal()
    {
        QFETCH(bool, hangUp);
        World world;
        const QString socket = servicePlaces(true).socket;
        Terminal terminal;
        terminal.runApp();
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(socket), 5000);
        const QList<qint64> pids = world.services();
        QCOMPARE(pids.size(), 1);
        const QString proc = QStringLiteral("/proc/%1/").arg(pids[0]);
        QVERIFY(readFile(proc + "cmdline").contains(QByteArray("--card\0sim\0", 11)));
        QCOMPARE(::getsid(pid_t(pids[0])), pid_t(pids[0]));
        QCOMPARE(QFile::symLinkTarget(proc + "fd/0"), QString("/dev/null"));
        for (const char *output : { "fd/1", "fd/2" })
            QCOMPARE(QFile::symLinkTarget(proc + output), servicePlaces(true).logFile);

        if (hangUp)
            terminal.close();
        else
            QCOMPARE(::write(terminal.master, "\x03", 1), 1);
        QTRY_VERIFY(terminal.ended());
        QTest::qWait(200);
        QCOMPARE(world.services(), pids);
        MixerClient next(socket);
        QTRY_VERIFY(next.connected());
    }

    void simulationKeepsToItself()
    {
        World world;
        world.script("bin/hdspmixerd", "exit 1");
        Terminal terminal;
        terminal.runApp();
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(servicePlaces(true).socket), 5000);
        MixerClient client(servicePlaces(true).socket);
        QTRY_VERIFY(client.connected());
        client.set("/input/1/mute", 1);
        client.rename(0, 0, "Vox");
        QTRY_VERIFY(!QDir(world.path("config/hdspmixer-ng-sim")).isEmpty());
        QCOMPARE(QDir(world.path("config")).entryList(QDir::AllEntries | QDir::NoDotAndDotDot),
                 QStringList("hdspmixer-ng-sim"));
        QCOMPARE(QDir(world.path("run")).entryList({ "hdspmixer*" }, QDir::AllEntries | QDir::System),
                 QStringList({ "hdspmixer-ng-sim.sock", "hdspmixer-ng-sim.sock.lock" }));
        QCOMPARE(world.calls("bin/systemctl"), QByteArrayList());
        QCOMPARE(world.calls("bin/hdspmixerd"), QByteArrayList()); // the one beside it is used
    }

    // Not to ask about starting at login, either. The one that it would find is
    // ours, and would say that there is something to ask.
    void simulationNeverRunsSystemctl_data()
    {
        QTest::addColumn<bool>("ownSocket");
        QTest::newRow("usual socket") << false;
        QTest::newRow("another socket") << true;
    }
    void simulationNeverRunsSystemctl()
    {
        QFETCH(bool, ownSocket);
        World world;
        world.script("bin/systemctl", "[ \"$2\" = show ] && echo loaded || echo disabled");
        const QString socket = ownSocket ? world.socket() : servicePlaces(true).socket;
        Terminal terminal;
        terminal.runApp(ownSocket ? QStringList{ "--socket", socket } : QStringList());
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(socket), 5000);
        MixerClient client(socket);
        QTRY_VERIFY(client.connected());
        QTest::qWait(1500); // the window is connected long before
        QVERIFY(!terminal.ended());
        QCOMPARE(world.calls("bin/systemctl"), QByteArrayList());
    }

    void twoProgramsAtOnce()
    {
        World world;
        Terminal first, second;
        first.runApp();
        second.runApp();
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(servicePlaces(true).socket), 5000);
        QTest::qWait(1000);
        QCOMPARE(world.services().size(), 1);
        QVERIFY(!first.ended() && !second.ended());
    }
};

QTEST_MAIN(TestAppLaunch)
#include "tst_app_launch.moc"
