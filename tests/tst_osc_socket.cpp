// SPDX-License-Identifier: GPL-2.0-or-later
#include "ipc/osc_settings.h"
#include "osc/packet.h"
#include "service/osc_socket.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QSignalSpy>
#include <QUdpSocket>
#include <QtTest>

#include <atomic>
#include <ctime>
#include <thread>

using namespace hdsp;

namespace {

const QHostAddress kHere(QHostAddress::LocalHost);
constexpr int kLookMs = 20;

// "test0" with this network, whatever it is called: it always is loopback.
NetworkChoice choice(const char *network)
{
    return { QStringLiteral("test0"), QLatin1String(network), kHere, false };
}

OscSettings settings(const char *network = "127.0.0.0/8")
{
    OscSettings s;
    s.on = true;
    s.interface = QStringLiteral("test0");
    s.network = QLatin1String(network);
    s.port = 0;
    return s;
}

struct Rig {
    std::vector<NetworkChoice> choices{ choice("127.0.0.0/8") };
    OscSocket socket{ [this] { return choices; }, kLookMs };
    QSignalSpy received{ &socket, &OscSocket::received };
    QUdpSocket device;

    Rig() { device.bind(kHere, 0); }
    void send(const QByteArray &data) { device.writeDatagram(data, socket.address(), socket.port()); }
};

QJsonObject object(QByteArray json)
{
    return QJsonDocument::fromJson(json.replace('\'', '"')).object();
}

} // namespace

class TstOscSocket : public QObject {
    Q_OBJECT
private slots:
    void settingsSurvive()
    {
        QVERIFY(oscFromJson({}) == OscSettings());
        QVERIFY(!OscSettings().on);
        OscSettings all = settings("192.0.2.0/24");
        all.port = 9001;
        all.anyDevice = true;
        all.pickup = OscPickup::Never;
        all.devices = { { QHostAddress(QStringLiteral("192.0.2.7")), 9000 },
                        { QHostAddress(QStringLiteral("192.0.2.8")), 0 } };
        QVERIFY(oscFromJson(toJson(all)) == all);
    }

    void nonsenseIsOff_data()
    {
        QTest::addColumn<QByteArray>("member");
        for (const char *member : { "'port':80", "'port':8000.5", "'port':'8000'", "'port':70000", "'interface':3", "'interface':''",
                                    "'network':'0.0.0.0'", "'network':'2001:db8::/32'", "'network':'x'", "'any':1",
                                    "'pickup':'x'", "'devices':{}", "'devices':[{}]", "'devices':[{'address':'0.0.0.0'}]",
                                    "'devices':[{'address':'255.255.255.255'}]", "'devices':[{'address':'224.0.0.1'}]",
                                    "'devices':[{'address':'192.0.2.7','feedbackPort':80}]", "'on':1" })
            QTest::newRow(member) << QByteArray(member);
    }
    void nonsenseIsOff()
    {
        QFETCH(QByteArray, member);
        const QByteArray good = "{'on':true,'interface':'eth0','network':'192.0.2.0/24'";
        QVERIFY(oscFromJson(object(good + "}")).on);
        const OscSettings read = oscFromJson(object(good + "," + member + "}")); // the last one counts
        QVERIFY(!read.on);
        QCOMPARE(read.port, quint16(8000));
        QVERIFY(read.devices.empty() && !read.anyDevice);
    }

    void notMoreThan16Devices()
    {
        QJsonArray devices;
        for (int i = 1; i <= 17; ++i)
            devices.append(QJsonObject{ { "address", QStringLiteral("192.0.2.%1").arg(i) } });
        const OscSettings read = oscFromJson(
            { { "on", true }, { "interface", "eth0" }, { "network", "192.0.2.0/24" }, { "devices", devices } });
        QCOMPARE(read.devices.size(), size_t(16));
        QVERIFY(!read.on);
    }

    void closedUntilChosen()
    {
        Rig rig;
        rig.socket.use(OscSettings());
        QCOMPARE(rig.socket.state(), OscSocket::Off);
        OscSettings noInterface = settings();
        noInterface.interface.clear();
        rig.socket.use(noInterface);
        QCOMPARE(rig.socket.state(), OscSocket::Off);
        QCOMPARE(rig.socket.port(), quint16(0));
    }

    void onlyOnTheChosenAddress()
    {
        Rig rig;
        rig.socket.use(settings());
        QCOMPARE(rig.socket.state(), OscSocket::Listening);
        QCOMPARE(rig.socket.address(), kHere);
        const quint16 port = rig.socket.port();
        QVERIFY(port > 0);
        QUdpSocket other; // would fail if we had all addresses
        QVERIFY(other.bind(QHostAddress(QStringLiteral("127.0.0.2")), port, QAbstractSocket::DontShareAddress));

        rig.send("hello");
        QTRY_COMPARE(rig.received.count(), 1);
        QCOMPARE(rig.received[0][0].toByteArray(), QByteArray("hello"));
        QCOMPARE(rig.received[0][2].value<quint16>(), rig.device.localPort());
        const std::byte answer[] = { std::byte('a') };
        QVERIFY(rig.socket.send(kHere, rig.device.localPort(), answer));
        QTRY_VERIFY(rig.device.hasPendingDatagrams());

        rig.socket.use(OscSettings());
        QCOMPARE(rig.socket.state(), OscSocket::Off);
        QUdpSocket next;
        QVERIFY(next.bind(kHere, port, QAbstractSocket::DontShareAddress));
    }

    void anotherNetwork()
    {
        Rig rig;
        rig.choices = { choice("192.0.2.0/24") };
        rig.socket.use(settings("192.0.2.0/24"));
        QCOMPARE(rig.socket.state(), OscSocket::Listening);
        const quint16 port = rig.socket.port();
        rig.choices = { choice("198.51.100.0/24") };
        QTRY_COMPARE(rig.socket.state(), OscSocket::Waiting);
        QVERIFY(!rig.socket.problem().isEmpty());
        QUdpSocket next;
        QVERIFY(next.bind(kHere, port, QAbstractSocket::DontShareAddress));
        rig.choices = { choice("192.0.2.0/24") };
        QTRY_COMPARE(rig.socket.state(), OscSocket::Listening);
        rig.choices.clear();
        QTRY_COMPARE(rig.socket.state(), OscSocket::Waiting);
    }

    // As with a VPN or a USB adapter: the same name and address, but the packets have
    // another number, and those of the old one never come.
    void interfaceMadeAnew()
    {
        Rig rig;
        rig.socket.use(settings());
        QCOMPARE(rig.socket.state(), OscSocket::Listening);
        const quint16 before = rig.socket.port(); // the system picks it, as 0 was asked for
        QTest::qWait(3 * kLookMs);
        QCOMPARE(rig.socket.port(), before);
        rig.choices[0].index = 7;
        QTRY_VERIFY(rig.socket.port() != before);
        QCOMPARE(rig.socket.state(), OscSocket::Listening);
        rig.send("hello");
        QTRY_COMPARE(rig.received.count(), 1);
    }

    void takenPort()
    {
        Rig rig;
        auto other = std::make_unique<QUdpSocket>();
        QVERIFY(other->bind(kHere, 0, QAbstractSocket::DontShareAddress));
        OscSettings wanted = settings();
        wanted.port = other->localPort();
        rig.socket.use(wanted);
        QCOMPARE(rig.socket.state(), OscSocket::Failed);
        QVERIFY(rig.socket.problem().contains(QString::number(wanted.port)));
        other.reset();
        QTRY_COMPARE(rig.socket.state(), OscSocket::Listening);
    }

    void outsidersAndGiants()
    {
        Rig rig;
        rig.choices = { choice("192.0.2.0/24") };
        rig.socket.use(settings("192.0.2.0/24"));
        rig.send("from 127.0.0.1");
        QTest::qWait(50);
        QCOMPARE(rig.received.count(), 0);
        const std::byte data[] = { std::byte('a') };
        QVERIFY(rig.socket.send(kHere, rig.device.localPort(), data));
        QTest::qWait(20);
        QVERIFY(!rig.device.hasPendingDatagrams());

        rig.choices = { choice("127.0.0.0/8") };
        rig.socket.use(settings());
        rig.send(QByteArray(int(osc::kMaxPacket) + 1, 'x'));
        rig.send(QByteArray());
        rig.send(QByteArray(int(osc::kMaxPacket), 'x'));
        QTRY_COMPARE(rig.received.count(), 1);
        QCOMPARE(rig.received[0][0].toByteArray().size(), qsizetype(osc::kMaxPacket));
    }

    void closedByWhoeverIsTold()
    {
        Rig rig;
        rig.socket.use(settings());
        connect(&rig.socket, &OscSocket::received, &rig.socket, [&] { rig.socket.use(OscSettings()); });
        rig.send("1");
        rig.send("2");
        QTRY_COMPARE(rig.socket.state(), OscSocket::Off);
        QTest::qWait(20);
        QCOMPARE(rig.received.count(), 1);
    }

    void floodLeavesTimeForOthers()
    {
        OscSocket socket([] { return std::vector{ choice("127.0.0.0/8") }; });
        socket.use(settings());
        int packets = 0, ticks = 0;
        connect(&socket, &OscSocket::received, this, [&] { ++packets; });
        std::atomic<bool> stop = false;
        std::thread flood([&stop, port = socket.port()] {
            QUdpSocket sender;
            while (!stop)
                sender.writeDatagram("12345678", kHere, port);
        });
        QTimer timer;
        connect(&timer, &QTimer::timeout, this, [&] { ++ticks; });
        timer.start(5);
        // In time that this thread had the processor: other programs may need it as well.
        const auto used = [] {
            timespec time;
            clock_gettime(CLOCK_THREAD_CPUTIME_ID, &time);
            return time.tv_sec * 1000 + time.tv_nsec / 1'000'000;
        };
        const auto before = used();
        const bool busy = QTest::qWaitFor([&] { return packets > 1000 && used() - before >= 250; }, 30'000);
        const qint64 ms = used() - before;
        stop = true;
        flood.join();
        QVERIFY(busy);
        QVERIFY2(ticks >= ms / 20, qPrintable(QStringLiteral("%1 in %2 ms").arg(ticks).arg(ms)));
    }
};

QTEST_GUILESS_MAIN(TstOscSocket)
#include "tst_osc_socket.moc"
