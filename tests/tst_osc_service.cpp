// SPDX-License-Identifier: GPL-2.0-or-later
// OSC in the whole service, over the protocol and real datagrams on the loopback.
#include "card/sim_card.h"
#include "ipc/frame.h"
#include "ipc/messages.h"
#include "osc/packet.h"
#include "service/service.h"

#include <QFile>
#include <QJsonDocument>
#include <QLocalSocket>
#include <QTemporaryDir>
#include <QUdpSocket>
#include <QtTest>

#include <optional>

using namespace hdsp;

namespace {

const QHostAddress kHere(QHostAddress::LocalHost);
const std::string kFader = "/input/1/send/1/level";

quint16 freePort()
{
    QUdpSocket socket;
    socket.bind(kHere, 0);
    return socket.localPort();
}

// One that a real UDP socket has
bool isTaken(quint16 port)
{
    return !QUdpSocket().bind(kHere, port, QAbstractSocket::DontShareAddress);
}

OscSettings settings(quint16 port)
{
    OscSettings s;
    s.on = true;
    s.interface = QStringLiteral("lo");
    s.network = QStringLiteral("127.0.0.0/8");
    s.port = port;
    s.devices = { { kHere, 0 } };
    return s;
}

struct Window {
    QLocalSocket socket;
    FrameReader reader;
    std::optional<OscEvent> osc;
    std::optional<State> state;
    QStringList errors;

    explicit Window(const QString &path)
    {
        QObject::connect(&socket, &QLocalSocket::readyRead, &socket, [this] { read(); });
        socket.connectToServer(path);
        send(Hello{});
    }
    void read()
    {
        reader.append(socket.readAll());
        while (const auto frame = reader.next()) {
            const auto event = parseEvent(frame->payload);
            QVERIFY(event);
            if (const auto *message = std::get_if<OscEvent>(&*event))
                osc = *message;
            if (const auto *message = std::get_if<State>(&*event)) {
                state = *message;
                osc = message->osc;
            }
            if (const auto *message = std::get_if<Error>(&*event))
                errors.append(message->text);
        }
    }
    void send(const Request &request) { socket.write(encodeFrame(FrameType::Json, buildRequest(request))); }
    bool shows(OscEvent::State wanted)
    {
        return QTest::qWaitFor([&] { return osc && osc->state == wanted; }, 3000);
    }
};

struct Device {
    QUdpSocket socket;
    const quint16 to;
    explicit Device(quint16 port) : to(port) { socket.bind(kHere, 0); }
    void say(const std::string &address, std::vector<osc::Argument> arguments = {})
    {
        const osc::Message message{ address, std::move(arguments) };
        for (const auto &packet : osc::encode(std::span(&message, 1)))
            socket.writeDatagram(reinterpret_cast<const char *>(packet.data()), qint64(packet.size()), kHere, to);
    }
    // Waits for the first message with this address; all before it are gone.
    std::optional<osc::Message> hear(const std::string &address)
    {
        std::optional<osc::Message> heard;
        (void)QTest::qWaitFor([&] {
            while (!heard && socket.hasPendingDatagrams()) {
                QByteArray data(int(socket.pendingDatagramSize()), 0);
                socket.readDatagram(data.data(), data.size());
                const auto messages = osc::decode(std::as_bytes(std::span(data.constData(), size_t(data.size()))));
                for (const osc::Message &message : messages.value())
                    if (message.address == address)
                        heard = message;
            }
            return heard.has_value();
        }, 2000);
        return heard;
    }
};

struct Rig {
    QTemporaryDir dir;
    QString path = dir.filePath(QStringLiteral("test.sock"));
    SimCard *card = nullptr;
    bool hasCard = true;
    std::unique_ptr<Service> service;

    Rig() { start(); }
    void start()
    {
        service.reset();
        service = std::make_unique<Service>(
            [this](QString *reason) -> std::unique_ptr<CardBackend> {
                if (!hasCard) {
                    *reason = QStringLiteral("none");
                    return nullptr;
                }
                auto made = std::make_unique<SimCard>();
                card = made.get();
                return made;
            },
            dir.path(), [] { return false; }, 30);
        QString error;
        QVERIFY2(service->listen(path, &error), qPrintable(error));
        service->start();
    }
    QString file() const { return dir.filePath(QStringLiteral("osc.json")); }
};

} // namespace

class TstOscService : public QObject {
    Q_OBJECT
private slots:
    void offUntilChosen()
    {
        Rig rig;
        Window window(rig.path);
        QVERIFY(window.shows(OscEvent::Off));
        QVERIFY(window.osc->at.isEmpty());
        QVERIFY(std::any_of(window.osc->choices.begin(), window.osc->choices.end(),
                            [](const NetworkChoice &choice) { return choice.loopback; }));
        QVERIFY(!QFile::exists(rig.file()));
    }

    void theWholeWay()
    {
        Rig rig;
        Window one(rig.path), two(rig.path);
        const quint16 port = freePort();
        one.send(SetOsc{ settings(port) });
        QVERIFY(one.shows(OscEvent::Listening) && two.shows(OscEvent::Listening));
        QCOMPARE(two.osc->at, QStringLiteral("127.0.0.1:%1").arg(port));
        QVERIFY(two.osc->settings == settings(port));
        QVERIFY(!one.osc->heard);

        Device fader(port), other(port);
        other.say("/subscribe", { kFader });
        QVERIFY(other.hear(kFader));
        QTRY_VERIFY(one.osc->heard);
        fader.say(kFader + "/db", { 0.0f });
        const auto told = other.hear(kFader);
        QVERIFY(told && std::abs(*osc::number(told->arguments[0]) - 0.785) < 0.001);
        QTRY_VERIFY(*rig.card->readGain(0, 0) > 0);

        rig.start();
        Window again(rig.path);
        QVERIFY(again.shows(OscEvent::Listening));
        QVERIFY(again.osc->settings == settings(port));
        OscSettings off = settings(port);
        off.on = false;
        again.send(SetOsc{ off });
        QVERIFY(again.shows(OscEvent::Off));
        QVERIFY(!isTaken(port));
    }

    void refusals()
    {
        Rig rig;
        Window window(rig.path);
        QVERIFY(window.shows(OscEvent::Off));
        const QByteArray before = "{\"t\":\"setOsc\",\"on\":true,\"interface\":\"lo\",";
        for (const char *rest : { "\"network\":\"0.0.0.0/0\"}", "\"network\":\"192.0.2.0/24\"}",
                                  "\"network\":\"127.0.0.0/8\",\"port\":80}", "\"network\":\"\"}", "\"port\":9000}" }) {
            window.errors.clear();
            window.socket.write(encodeFrame(FrameType::Json, before + rest));
            QTRY_COMPARE(window.errors.size(), 1);
        }
        OscSettings many = settings(freePort());
        many.devices.clear();
        for (int i = 1; i <= 17; ++i)
            many.devices.push_back({ QHostAddress(QStringLiteral("127.0.0.%1").arg(i)), 0 });
        window.errors.clear();
        window.send(SetOsc{ many });
        QTRY_COMPARE(window.errors.size(), 1);
        window.send(GetOsc{});
        QTest::qWait(50);
        QCOMPARE(window.osc->state, OscEvent::Off);
        QVERIFY(!QFile::exists(rig.file()));
    }

    void aStrangerAsks()
    {
        Rig rig;
        Window window(rig.path);
        const quint16 port = freePort();
        OscSettings nobody = settings(port);
        nobody.devices.clear();
        window.send(SetOsc{ nobody });
        QVERIFY(window.shows(OscEvent::Listening));
        Device device(port);
        device.say("/ping");
        QTRY_COMPARE(window.osc->strangers, std::vector{ kHere });
        QVERIFY(!device.socket.hasPendingDatagrams());
        window.send(SetOsc{ settings(port) });
        QTRY_VERIFY(window.osc->strangers.empty());
        device.say("/ping");
        QVERIFY(device.hear("/pong"));
    }

    void talkEndsWhenOscDoes()
    {
        Rig rig;
        Window window(rig.path);
        QTRY_VERIFY(window.state);
        const auto request = [&](const Request &r) {
            window.socket.write(encodeFrame(FrameType::Json, buildRequest(r, { 0, window.state->g, 0 })));
        };
        request(SetRole{ 0, Role::Main });
        request(SetRole{ 12, Role::Phones1 });
        request(SetTalkInput{ 25 });
        const quint16 port = freePort();
        window.send(SetOsc{ settings(port) });
        QVERIFY(window.shows(OscEvent::Listening));
        const auto micIsOpen = [&] { return *rig.card->readGain(25, 24) > 0; };
        // Another port, off, or the device taken away
        for (int way = 0; way < 3; ++way) {
            window.send(SetOsc{ settings(port) });
            QVERIFY(window.shows(OscEvent::Listening));
            Device device(port);
            QTRY_VERIFY((device.say("/ping"), device.hear("/pong")));
            device.say("/talkback/on", { 1 });
            QTRY_VERIFY(micIsOpen());
            OscSettings next = settings(way == 0 ? freePort() : port);
            next.on = way != 1;
            if (way == 2)
                next.devices.clear();
            window.send(SetOsc{ next });
            QTRY_VERIFY(!micIsOpen());
        }
    }

    void damagedFile()
    {
        Rig rig;
        rig.service.reset();
        QFile file(rig.file());
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("{\"version\":1,\"on\":true,\"interface\":\"lo\",\"network\":\"127.0.0.0/8\",\"port\":\"x\"}");
        file.close();
        rig.start();
        Window window(rig.path);
        QVERIFY(window.shows(OscEvent::Off));
        QVERIFY(!window.osc->problem.isEmpty());
        QVERIFY(QFile::exists(rig.file() + QStringLiteral(".bad")));
    }

    void waitsForACard()
    {
        Rig rig;
        rig.hasCard = false;
        rig.start();
        Window window(rig.path);
        const quint16 port = freePort();
        window.send(SetOsc{ settings(port) });
        QVERIFY(window.shows(OscEvent::Waiting));
        QVERIFY(!isTaken(port));
        rig.hasCard = true;
        QVERIFY(window.shows(OscEvent::Listening));
    }
};

QTEST_GUILESS_MAIN(TstOscService)
#include "tst_osc_service.moc"
