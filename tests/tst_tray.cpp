// SPDX-License-Identifier: GPL-2.0-or-later
// What the program needs to live in the system tray: knowing whether there is one, and
// being called back by another start.
#include "app/background.h"
#include "app/tray.h"

#include <QDBusConnection>
#include <QDBusArgument>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDBusVariant>
#include <QFile>
#include <QGuiApplication>
#include <QProcess>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QThread>
#include <QtTest>

#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <cstring>
#include <memory>

using namespace hdsp;

// As the desktop has it
class Watcher : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.kde.StatusNotifierWatcher")
    Q_PROPERTY(bool IsStatusNotifierHostRegistered MEMBER host)
public:
    bool host = false;
    QStringList items;
public slots:
    void RegisterStatusNotifierItem(const QString &item) { items.append(item); }
signals:
    void StatusNotifierHostRegistered();
    void StatusNotifierHostUnregistered();
};

class TestTray : public QObject {
    Q_OBJECT

    // As another start of the program does it
    static bool call(const QString &socket, const QByteArray &token = {}, int limitMs = 1000)
    {
        bool answered = false;
        const std::unique_ptr<QThread> thread(
            QThread::create([&] { answered = Background::call(socket, token, limitMs); }));
        thread->start();
        while (!thread->isFinished())
            QTest::qWait(5);
        return answered;
    }

private slots:
    void cleanup() { qunsetenv("XDG_ACTIVATION_TOKEN"); }

    void callsBack()
    {
        const QTemporaryDir dir;
        const QString socket = dir.filePath("window");
        QVERIFY(!call(socket));
        Background background(socket);
        QSignalSpy called(&background, &Background::called);
        QVERIFY(!call(socket)); // it is off
        QVERIFY(QGuiApplication::quitOnLastWindowClosed());

        background.setOn(true);
        QVERIFY(!QGuiApplication::quitOnLastWindowClosed());
        QVERIFY(call(socket, "token-1"));
        QCOMPARE(called.count(), 1);
        QCOMPARE(qgetenv("XDG_ACTIVATION_TOKEN"), "token-1");
        QVERIFY(call(socket, "two\nlines")); // is none
        QCOMPARE(called.count(), 2);
        QCOMPARE(qgetenv("XDG_ACTIVATION_TOKEN"), "token-1");

        background.setOn(false);
        QVERIFY(QGuiApplication::quitOnLastWindowClosed());
        QVERIFY(!call(socket));
        QVERIFY(!QFile::exists(socket));
    }
    void socketOfACrashedOne()
    {
        const QTemporaryDir dir;
        const QString socket = dir.filePath("window");
        const int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
        sockaddr_un address{};
        address.sun_family = AF_UNIX;
        std::strncpy(address.sun_path, QFile::encodeName(socket), sizeof address.sun_path - 1);
        QCOMPARE(::bind(fd, reinterpret_cast<sockaddr *>(&address), sizeof address), 0);
        ::close(fd);
        QVERIFY(!call(socket));
        Background background(socket);
        background.setOn(true);
        QVERIFY(call(socket));
    }
    void secondLeavesTheFirstAlone()
    {
        const QTemporaryDir dir;
        const QString socket = dir.filePath("window");
        Background first(socket);
        first.setOn(true);
        {
            Background second(socket);
            second.setOn(true);
        }
        QSignalSpy called(&first, &Background::called);
        QVERIFY(call(socket));
        QCOMPARE(called.count(), 1);
        first.setOn(false);
    }
    // Then there had better be a new window.
    void oneThatHangs()
    {
        const QTemporaryDir dir;
        QLocalServer server;
        QVERIFY(server.listen(dir.filePath("window")));
        QVERIFY(!Background::call(server.fullServerName(), {}, 200));
    }

    void noBus()
    {
        Tray tray(QDBusConnection("nowhere"));
        tray.setShown(true);
        QVERIFY(!tray.available() && !tray.shown());
    }
    void trayComesAndGoes()
    {
        if (QStandardPaths::findExecutable("dbus-daemon").isEmpty())
            QSKIP("There is no dbus-daemon.");
        QProcess daemon;
        daemon.start("dbus-daemon", { "--session", "--nofork", "--print-address" });
        QVERIFY(daemon.waitForReadyRead(5000));
        const QString address = QString::fromLatin1(daemon.readLine().trimmed());
        QDBusConnection ours = QDBusConnection::connectToBus(address, "ours");
        QDBusConnection desktop = QDBusConnection::connectToBus(address, "desktop");
        QVERIFY(ours.isConnected() && desktop.isConnected());
        const QString name = "org.kde.StatusNotifierWatcher";

        Tray host(ours, 300);
        QSignalSpy changed(&host, &Tray::availableChanged);
        QTest::qWait(50);
        QVERIFY(!host.available());

        Watcher watcher;
        QVERIFY(desktop.registerObject("/StatusNotifierWatcher", &watcher,
                                       QDBusConnection::ExportAllProperties | QDBusConnection::ExportAllSignals
                                           | QDBusConnection::ExportAllSlots));
        QVERIFY(desktop.registerService(name));
        QTest::qWait(50);
        QVERIFY(!host.available()); // nothing shows the icons yet
        watcher.host = true;
        emit watcher.StatusNotifierHostRegistered();
        QTRY_VERIFY(host.available());
        QCOMPARE(changed.count(), 1);

        host.setTitle("Card");
        host.setEntries({ QVariantMap{ { "name", "show" }, { "text", "Show_it" } }, QVariantMap(),
                          QVariantMap{ { "name", "off" }, { "text", "Off" }, { "enabled", false } } });
        host.setShown(true);
        QTRY_COMPARE(watcher.items.size(), 1);
        const QString item = watcher.items.first();
        const auto ask = [&](const QString &path, const QString &interface, const QString &method, const QVariantList &arguments) {
            QDBusMessage message = QDBusMessage::createMethodCall(item, path, interface, method);
            message.setArguments(arguments);
            const QDBusPendingCall call = desktop.asyncCall(message);
            if (!QTest::qWaitFor([&] { return call.isFinished(); }))
                return QDBusMessage();
            return call.reply();
        };
        const QString kItem = "org.kde.StatusNotifierItem", kMenu = "com.canonical.dbusmenu";
        const QDBusMessage all = ask("/StatusNotifierItem", "org.freedesktop.DBus.Properties", "GetAll", { kItem });
        QCOMPARE(all.type(), QDBusMessage::ReplyMessage);
        const auto properties = qdbus_cast<QVariantMap>(all.arguments().first());
        QCOMPARE(properties["Title"].toString(), "Card");
        QCOMPARE(properties["Status"].toString(), "Active");
        const QDBusMessage layout = ask("/MenuBar", kMenu, "GetLayout", { 0, -1, QStringList() });
        QCOMPARE(layout.signature(), "u(ia{sv}av)");
        QSignalSpy activated(&host, &Tray::activated), chosen(&host, &Tray::chosen);
        ask("/StatusNotifierItem", kItem, "Activate", { 0, 0 });
        QTRY_COMPARE(activated.count(), 1);
        for (const int id : { 0, 2, 3, 4, -1, 1 }) // only the last can be chosen
            ask("/MenuBar", kMenu, "Event", { id, "clicked", QVariant::fromValue(QDBusVariant("")), 0u });
        ask("/MenuBar", kMenu, "Event", { 1, "hovered", QVariant::fromValue(QDBusVariant("")), 0u });
        QTRY_COMPARE(chosen.count(), 1);
        QCOMPARE(chosen.first().first().toString(), "show");

        // The desktop's part starts anew.
        QVERIFY(desktop.unregisterService(name));
        QVERIFY(desktop.registerService(name));
        QTRY_COMPARE(watcher.items.size(), 2);

        // The panel is restarted.
        watcher.host = false;
        emit watcher.StatusNotifierHostUnregistered();
        QTest::qWait(50);
        watcher.host = true;
        emit watcher.StatusNotifierHostRegistered();
        QTest::qWait(500);
        QCOMPARE(changed.count(), 1);

        QVERIFY(desktop.unregisterService(name));
        QTRY_VERIFY(!host.available());
        QCOMPARE(changed.count(), 2);

        QDBusConnection::disconnectFromBus("ours");
        QDBusConnection::disconnectFromBus("desktop");
        daemon.kill();
        daemon.waitForFinished();
    }
};

QTEST_MAIN(TestTray)
#include "tst_tray.moc"
