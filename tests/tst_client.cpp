// SPDX-License-Identifier: GPL-2.0-or-later
#include "card/sim_card.h"
#include "client/mixer_client.h"
#include "core/gain.h"
#include "ipc/frame.h"
#include "service/engine.h"
#include "service/server.h"
#include "service/store.h"

#include <QElapsedTimer>
#include <QLocalServer>
#include <QLocalSocket>
#include <QRandomGenerator>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include <cmath>
#include <limits>
#include <memory>

using namespace hdsp;

namespace {

constexpr int kInput = 0, kPlayback = 1, kOutput = 2;
const QString kLevel1 = QStringLiteral("/input/1/send/1/level");
const QString kLevel2 = QStringLiteral("/input/2/send/1/level");
const QString kLevel5 = QStringLiteral("/input/5/send/1/level");
const QString kPan1 = QStringLiteral("/input/1/send/1/pan");
const QString kMute1 = QStringLiteral("/input/1/mute");
const QString kLink1 = QStringLiteral("/input/1/link");

ParamId id(const QString &path)
{
    return fromPath(path.toStdString()).value();
}

QVariant role(const StripModel *model, int row, StripModel::Role role)
{
    return model->data(model->index(row), role);
}

double level(const MixerClient &client, int ch)
{
    return role(client.inputs(), ch, StripModel::LevelRole).toDouble();
}

bool sameValues(const Mixer &a, const Mixer &b, bool quiet = false)
{
    const std::vector<Change> x = a.all(), y = b.all();
    if (x.size() != y.size())
        return false;
    for (size_t i = 0; i < x.size(); ++i) {
        if (x[i].id == y[i].id && std::abs(x[i].value - y[i].value) < 1e-9)
            continue;
        if (!quiet)
            qWarning("%s: %g and %g", toPath(x[i].id).c_str(), x[i].value, y[i].value);
        return false;
    }
    return true;
}

// The real service on a simulated card; can be stopped and started again.
struct Rig {
    QTemporaryDir dir;
    QString path = dir.filePath("test.sock");
    SimCard card;
    Store store{ dir.path() };
    std::unique_ptr<Engine> engine;
    std::unique_ptr<Server> server;

    Rig() { start(); }
    void start()
    {
        engine = std::make_unique<Engine>(card, store, [] { return false; });
        engine->start();
        server = std::make_unique<Server>();
        server->setEngine(*engine, card);
        QString error;
        QVERIFY2(server->listen(path, &error), qPrintable(error));
    }
    void stop()
    {
        server.reset();
        engine.reset();
    }
    double value(const QString &path) const { return engine->mixer().get(id(path)).value_or(-1); }
};

// A service that says only what the test tells it to, to get the timing right.
struct Script {
    struct Received {
        Request request;
        Numbers numbers;
    };

    QTemporaryDir dir;
    QString path = dir.filePath("test.sock");
    QLocalServer server;
    QLocalSocket *socket = nullptr;
    FrameReader reader;
    Speed speed = Speed::Single;
    Mixer mixer{ *layoutFor(CardType::H9652, speed) };
    qint64 g = 1; // the layout's number
    QList<Received> received; // all but hello
    int hellos = 0;

    Script()
    {
        QObject::connect(&server, &QLocalServer::newConnection, &server, [this] {
            socket = server.nextPendingConnection();
            reader = {};
            QObject::connect(socket, &QLocalSocket::readyRead, &server, [this] { read(); });
        });
        QVERIFY(server.listen(path));
    }
    void read()
    {
        reader.append(socket->readAll());
        while (const auto frame = reader.next()) {
            Numbers numbers;
            QString error;
            const auto request = parseRequest(frame->payload, &numbers, &error);
            QVERIFY2(request, qPrintable(error));
            if (std::holds_alternative<Hello>(*request)) {
                ++hellos;
                send(state());
            } else {
                received.append({ *request, numbers });
            }
        }
    }
    State state() const
    {
        return { { CardType::H9652, speed, {}, "Card", true },
                 mixer.layout(), {}, mixer.all(), {}, g };
    }
    void changeSpeed(Speed to)
    {
        speed = to;
        mixer = Mixer(*layoutFor(CardType::H9652, speed));
        ++g;
    }
    void send(const Event &event, qint64 ack = 0)
    {
        socket->write(encodeFrame(FrameType::Json, buildEvent(event, ack)));
    }
    // Returns once the client has dealt with it.
    void deliver(MixerClient &client, const Event &event, qint64 ack)
    {
        send(event, ack);
        // Nothing else warns, so this is a marker.
        const QString marker = QStringLiteral("m%1").arg(++markers);
        send(Status{ true, Speed::Single, { marker } });
        QTRY_COMPARE(client.warnings(), QStringList{ marker });
    }
    void change(MixerClient &client, std::initializer_list<std::pair<QString, double>> values,
                qint64 ack)
    {
        Changed changed;
        for (const auto &[path, value] : values)
            changed.changes.push_back({ id(path), value });
        deliver(client, changed, ack);
    }
    // "path=value" for every set received.
    QStringList sets() const
    {
        QStringList out;
        for (const Received &r : received)
            if (const auto *set = std::get_if<SetParam>(&r.request))
                out += QString::fromStdString(toPath(set->id)) + '=' + QString::number(set->value);
        return out;
    }
    int markers = 0;
};

#define CONNECT(client) QTRY_VERIFY_WITH_TIMEOUT((client).connected(), 3000)

} // namespace

class TestClient : public QObject {
    Q_OBJECT
private slots:
    // --- Connecting

    void showsTheState()
    {
        Rig rig;
        rig.engine->set(id(kLevel1), 0.5, 0);
        rig.engine->set(id("/playback/3/mute"), 1, 0);
        rig.engine->set(id("/input/3/send/2/level"), 0.25, 0);
        rig.engine->set(id("/input/3/link"), 1, 0);
        rig.engine->set(id("/input/3/send/2/pan"), 0.2, 0);
        rig.engine->setName(Row::Input, 0, "Vox", 0);
        MixerClient client(rig.path);
        QVERIFY(!client.connected());
        QCOMPARE(client.inputs()->rowCount(), 0);
        CONNECT(client);
        QVERIFY(client.cardPresent());
        QCOMPARE(client.cardName(), rig.card.displayName());
        QCOMPARE(client.sampleSpeed(), QString("single"));
        QCOMPARE(client.warnings(), QStringList());
        QCOMPARE(client.selectedPair(), 0);
        QCOMPARE(client.pairNames().size(), 13);
        QCOMPARE(client.pairNames().first(), QString("ADAT1 1+2"));
        QVERIFY(sameValues(client.mixer(), rig.engine->mixer()));

        const StripModel *in = client.inputs();
        QCOMPARE(in->rowCount(), 26);
        QCOMPARE(role(in, 0, StripModel::NameRole).toString(), QString("Vox"));
        QCOMPARE(role(in, 0, StripModel::OriginalNameRole).toString(), QString("ADAT1 1"));
        QCOMPARE(role(in, 0, StripModel::PathRole).toString(), QString("/input/1"));
        QCOMPARE(role(in, 0, StripModel::LevelRole).toDouble(), 0.5);
        QCOMPARE(role(in, 0, StripModel::PosRole).toDouble(), levelToPos(0.5));
        QCOMPARE(role(in, 0, StripModel::DbRole).toDouble(), levelToDb(0.5));
        QCOMPARE(role(in, 1, StripModel::DbRole).toDouble(),
                 -std::numeric_limits<double>::infinity());
        QCOMPARE(role(in, 1, StripModel::PanRole).toDouble(), 1.0);
        QCOMPARE(role(in, 2, StripModel::LinkedRole).toBool(), true);
        QCOMPARE(role(in, 3, StripModel::LinkedRole).toBool(), true);
        QCOMPARE(role(in, 2, StripModel::PartnerRowRole).toInt(), 3);
        QCOMPARE(role(in, 3, StripModel::PartnerRowRole).toInt(), 2);
        QCOMPARE(role(client.playbacks(), 2, StripModel::MutedRole).toBool(), true);
        QCOMPARE(role(client.playbacks(), 2, StripModel::AudibleRole).toBool(), false);
        QCOMPARE(role(client.playbacks(), 2, StripModel::MeterIndexRole).toInt(), 28);
        QCOMPARE(role(client.outputs(), 25, StripModel::MeterIndexRole).toInt(), 77);
        QCOMPARE(role(client.outputs(), 25, StripModel::PathRole).toString(), QString("/output/26"));
        QCOMPARE(role(client.outputs(), 0, StripModel::LevelRole).toDouble(), 1.0);
        QCOMPARE(role(client.outputs(), 0, StripModel::PosRole).toDouble(), 1.0);
        QCOMPARE(role(client.outputs(), 0, StripModel::AudibleRole).toBool(), true);
        QCOMPARE(in->roleNames().value(StripModel::OriginalNameRole), QByteArray("originalName"));
        QCOMPARE(in->roleNames().size(), 13);
        QVERIFY(!role(in, 26, StripModel::NameRole).isValid());
    }

    void withoutServiceNothingHappens()
    {
        QTemporaryDir dir;
        QElapsedTimer elapsed;
        elapsed.start();
        MixerClient client(dir.filePath("nobody.sock"));
        QVERIFY(elapsed.elapsed() < 100);
        QTest::qWait(700); // one more try
        client.set("/master/mute", 0);
        client.set(kLevel1, 0.5);
        client.beginEdit(kLevel1);
        client.endEdit(kLevel1);
        client.setCell(0, 0, 0, 1);
        client.rename(0, 0, "x");
        client.renamePair(0, 0, "x");
        client.readFromCard();
        client.setSelectedPair(3);
        QVERIFY(!client.connected());
        QCOMPARE(client.cell(0, 0, 0), 0.0);
        QCOMPARE(client.pairName(0, 0), QString());
        QCOMPARE(client.selectedPair(), 0);
        QCOMPARE(client.mixer().get(id("/master/mute")), std::optional(1.0));
    }

    void findsAServiceThatStartsLater()
    {
        Rig rig;
        rig.stop();
        MixerClient client(rig.path);
        QTest::qWait(50);
        rig.start();
        QTRY_VERIFY_WITH_TIMEOUT(client.connected(), 1000);
    }

    // Review Focus 5
    void serviceDiesInMidDrag()
    {
        Rig rig;
        MixerClient client(rig.path);
        CONNECT(client);
        client.beginEdit(kLevel1);
        client.set(kLevel1, 0.5);
        QTRY_COMPARE(rig.value(kLevel1), 0.5);
        client.set(kLevel1, 0.7); // not sent yet
        client.rename(0, 0, "Lost");
        rig.stop();
        QTRY_VERIFY(!client.connected());
        client.set(kLevel1, 0.9);
        client.setCell(0, 1, 1, 0.9);
        client.rename(0, 0, "Lost too");
        client.readFromCard();
        QVERIFY(level(client, 0) != 0.9);
        QCOMPARE(client.cell(0, 1, 1), 0.0);

        rig.start();
        const double before = rig.value(kLevel1);
        QSignalSpy changed(rig.engine.get(), &Engine::changed);
        QSignalSpy named(rig.engine.get(), &Engine::nameChanged);
        QTRY_VERIFY_WITH_TIMEOUT(client.connected(), 1000);
        QVERIFY(sameValues(client.mixer(), rig.engine->mixer()));
        QCOMPARE(level(client, 0), before);
        QCOMPARE(role(client.inputs(), 0, StripModel::NameRole).toString(), QString("ADAT1 1"));
        QTest::qWait(100);
        QCOMPARE(changed.count(), 0);
        QCOMPARE(named.count(), 0);
        // The drag is over: nothing is held back.
        rig.engine->set(id(kLevel1), 0.3, 0);
        QTRY_COMPARE(level(client, 0), 0.3);
        // Numbers start again, so new edits work as before.
        client.set(kLevel1, 0.4);
        QTRY_COMPARE(rig.value(kLevel1), 0.4);
    }

    void nonsenseFromTheServiceReconnects()
    {
        Script script;
        MixerClient client(script.path);
        CONNECT(client);
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("cannot be understood"));
        script.socket->write(encodeFrame(FrameType::Json, "{\"t\":\"changed\",\"c\":[[1]]}"));
        QTRY_VERIFY(!client.connected());
        CONNECT(client);
    }

    void withoutCard()
    {
        Rig rig;
        rig.stop();
        Server waiting;
        waiting.setNoCardReason("No card");
        QString error;
        QVERIFY(waiting.listen(rig.path, &error));
        MixerClient client(rig.path);
        CONNECT(client);
        QVERIFY(!client.cardPresent());
        QCOMPARE(client.warnings(), QStringList("No card"));
        QCOMPARE(client.sampleSpeed(), QString());
        QCOMPARE(client.inputs()->rowCount(), 0);
        QCOMPARE(client.pairNames(), QStringList());
        client.set("/master/mute", 0);
        client.set(kLevel1, 1);
        client.setCell(0, 0, 0, 1);
        client.rename(0, 0, "x");
        client.setSelectedPair(2);
        QCOMPARE(client.selectedPair(), 0);
        QCOMPARE(client.mixer().get(id("/master/mute")), std::optional(1.0));

        Engine engine(rig.card, rig.store, [] { return false; });
        engine.start();
        waiting.setEngine(engine, rig.card);
        QTRY_COMPARE(client.inputs()->rowCount(), 26);
        QVERIFY(client.cardPresent());
        QCOMPARE(client.warnings(), QStringList());
        rig.card.setPresent(false);
        QTRY_VERIFY(!client.cardPresent());
        QCOMPARE(client.inputs()->rowCount(), 26);
    }

    // --- Edits

    void setIsImmediate()
    {
        Rig rig;
        MixerClient client(rig.path);
        CONNECT(client);
        QSignalSpy changed(client.inputs(), &StripModel::dataChanged);
        QSignalSpy others(client.playbacks(), &StripModel::dataChanged);
        QSignalSpy cells(&client, &MixerClient::cellsChanged);
        client.set(kLevel1, 0.5);
        QCOMPARE(level(client, 0), 0.5);
        QCOMPARE(client.cell(0, 0, 0), 0.5);
        QCOMPARE(changed.count(), 1);
        QCOMPARE(cells.count(), 1);
        QCOMPARE(changed[0][0].toModelIndex().row(), 0);
        QCOMPARE(changed[0][1].toModelIndex().row(), 0);
        QCOMPARE(changed[0][2].value<QList<int>>(),
                 QList<int>({ StripModel::LevelRole, StripModel::PosRole, StripModel::DbRole }));
        QCOMPARE(others.count(), 0);
        QTRY_COMPARE(rig.value(kLevel1), 0.5);

        // Of another submix: only the matrix shows it.
        client.set("/input/1/send/2/level", 0.5);
        QCOMPARE(changed.count(), 1);
        QCOMPARE(cells.count(), 2);
        // Clamped here already.
        client.set(kLevel1, 7);
        QCOMPARE(level(client, 0), 2.0);
        // Useless ones do nothing.
        changed.clear();
        for (const char *path : { "", "/", "/input/99/mute", "/input/1/send/14/level", "nonsense" })
            client.set(path, 1);
        client.set(kLevel1, std::numeric_limits<double>::quiet_NaN());
        client.set(kLevel1, std::numeric_limits<double>::infinity());
        QCOMPARE(changed.count(), 0);
        QTRY_COMPARE(rig.value(kLevel1), 2.0);
        QVERIFY(sameValues(client.mixer(), rig.engine->mixer()));
    }

    void onlyWhatChangedIsReported()
    {
        Rig rig;
        MixerClient client(rig.path);
        CONNECT(client);
        QSignalSpy inputs(client.inputs(), &StripModel::dataChanged);
        QSignalSpy playbacks(client.playbacks(), &StripModel::dataChanged);
        QSignalSpy outputs(client.outputs(), &StripModel::dataChanged);
        QSignalSpy cells(&client, &MixerClient::cellsChanged);
        client.set("/input/3/solo", 1);
        const auto range = [](const QList<QVariant> &signal) {
            return std::pair(signal[0].toModelIndex().row(), signal[1].toModelIndex().row());
        };
        QCOMPARE(inputs.count(), 3);
        QCOMPARE(range(inputs[0]), std::pair(0, 1));
        QCOMPARE(inputs[0][2].value<QList<int>>(), QList<int>{ StripModel::AudibleRole });
        QCOMPARE(range(inputs[1]), std::pair(2, 2));
        QCOMPARE(inputs[1][2].value<QList<int>>(), QList<int>{ StripModel::SoloedRole });
        QCOMPARE(range(inputs[2]), std::pair(3, 25));
        QCOMPARE(playbacks.count(), 1);
        QCOMPARE(range(playbacks[0]), std::pair(0, 25));
        QCOMPARE(outputs.count(), 0);
        QCOMPARE(cells.count(), 0);
        client.set("/output/2/level", 0.5);
        QCOMPARE(outputs.count(), 1);
        QCOMPARE(range(outputs[0]), std::pair(1, 1));
        QCOMPARE(role(client.outputs(), 1, StripModel::PosRole).toDouble(), outputToPos(0.5));
    }

    void linkedStripsMoveTogether()
    {
        Rig rig;
        MixerClient client(rig.path);
        CONNECT(client);
        client.set(kLevel1, 0.5);
        client.set("/input/2/link", 1);
        QCOMPARE(level(client, 1), 0.5);
        QSignalSpy changed(client.inputs(), &StripModel::dataChanged);
        client.set(kLevel2, 0.25);
        QCOMPARE(level(client, 0), 0.25);
        QCOMPARE(changed.count(), 1); // both rows at once
        client.set(kPan1, 0.3);
        QCOMPARE(role(client.inputs(), 1, StripModel::PanRole).toDouble(), 0.7);
        QTRY_COMPARE(rig.value(kPan1), 0.3);
        QVERIFY(sameValues(client.mixer(), rig.engine->mixer()));
    }

    void manySetsAreOneFrame()
    {
        Script script;
        MixerClient client(script.path);
        CONNECT(client);
        for (int i = 1; i <= 60; ++i) {
            client.set(kLevel5, i / 60.0);
            client.set(kLevel1, i / 120.0);
            client.set(kPan1, i / 60.0);
            client.setCell(1, 0, 0, i / 60.0);
        }
        QTRY_COMPARE(script.received.size(), 4);
        QCOMPARE(script.sets(), QStringList({ kLevel5 + "=1", kLevel1 + "=0.5", kPan1 + "=1" }));
        QCOMPARE(std::get<SetCell>(script.received[3].request).gain, 1.0);
        for (int i = 0; i < 4; ++i)
            QCOMPARE(script.received[i].numbers.n, i + 1);
        QTest::qWait(20);
        QCOMPARE(script.received.size(), 4);
        client.set(kLevel1, 0.1);
        QTRY_COMPARE(script.received.size(), 5);
        QCOMPARE(script.received[4].numbers.n, 5);
    }

    void orderIsKeptWhereItMatters_data()
    {
        QTest::addColumn<QStringList>("edits"); // the same is expected, unless given
        QTest::addColumn<QStringList>("expected");
        const QString mute2 = "/input/2/mute", level2 = kLevel2, pan2 = "/input/2/send/1/pan";
        const auto row = [](const char *name, const QStringList &edits,
                            const QStringList &expected = {}) {
            QTest::newRow(name) << edits << (expected.isEmpty() ? edits : expected);
        };
        row("level, mute, level", { kLevel1 + "=0.5", kMute1 + "=1", kLevel1 + "=0.25" });
        row("mute, level, mute", { kMute1 + "=1", kLevel1 + "=0.25", kMute1 + "=0" });
        row("mute twice", { kMute1 + "=1", kMute1 + "=0" }, { kMute1 + "=0" });
        row("mute of another strip", { kLevel1 + "=0.5", "/input/3/mute=1", kLevel1 + "=0.25" },
            { kLevel1 + "=0.25", "/input/3/mute=1" });
        row("link on and off", { kLevel1 + "=0.5", kLink1 + "=1", kLink1 + "=0" });
        row("level around a link", { level2 + "=0.75", kLink1 + "=1", level2 + "=0.25" });
        row("both of a pair",
            { kLink1 + "=1", kLevel1 + "=0.5", level2 + "=0.75", kLevel1 + "=0.25" });
        row("mute of the partner", { kLink1 + "=1", kLevel1 + "=0.5", mute2 + "=1", kLevel1 + "=0.25" });
        row("dim around a link", { "/master/dim=1", kLink1 + "=1", "/master/dim=0" },
            { "/master/dim=0", kLink1 + "=1" });
        row("both of two strips", { kLevel1 + "=0.5", level2 + "=0.75", kLevel1 + "=0.25" },
            { kLevel1 + "=0.25", level2 + "=0.75" });
        row("pan of the partner",
            { kLink1 + "=1", kLevel1 + "=0.5", pan2 + "=0.75", kLevel1 + "=0.25" },
            { kLink1 + "=1", kLevel1 + "=0.25", pan2 + "=0.75" });
    }
    void orderIsKeptWhereItMatters()
    {
        QFETCH(QStringList, edits);
        QFETCH(QStringList, expected);
        Script script;
        MixerClient client(script.path);
        CONNECT(client);
        for (const QString &edit : edits)
            client.set(edit.section('=', 0, 0), edit.section('=', 1).toDouble());
        QTRY_COMPARE(script.received.size(), expected.size());
        QCOMPARE(script.sets(), expected);
        // The service gets to where we are.
        for (const Script::Received &r : script.received)
            script.mixer.set(std::get<SetParam>(r.request).id, std::get<SetParam>(r.request).value);
        QVERIFY(sameValues(script.mixer, client.mixer()));
    }

    void cellsAndSendsKeepTheirOrder()
    {
        Rig rig;
        MixerClient client(rig.path);
        CONNECT(client);
        client.setCell(0, 0, 0, 0.5);
        client.set(kPan1, 0.5);
        client.setCell(0, 0, 0, 0.5);
        client.setCell(0, 0, 1, 1.0);
        client.set(kLevel1, 1.0);
        client.setCell(0, 0, 0, 2.0);
        const Mixer shown = client.mixer();
        QTest::qWait(50);
        QVERIFY(sameValues(rig.engine->mixer(), shown));
        QVERIFY(sameValues(client.mixer(), shown));
    }

    void setCell()
    {
        Rig rig;
        MixerClient client(rig.path);
        CONNECT(client);
        client.setCell(0, 4, 1, 0.5);
        QCOMPARE(client.cell(0, 4, 1), 0.5);
        client.setCell(0, 4, 0, 9); // the pair holds 2.0
        QCOMPARE(client.cell(0, 4, 0), 1.5);
        QTRY_COMPARE(rig.engine->mixer().cell(Row::Input, 4, 0), 1.5);
        QVERIFY(sameValues(client.mixer(), rig.engine->mixer()));
        for (const auto &[row, ch, out] : { std::tuple(-1, 0, 0), std::tuple(3, 0, 0),
                                           std::tuple(2, 0, 0), std::tuple(0, -1, 0),
                                           std::tuple(0, 26, 0), std::tuple(0, 0, -1),
                                           std::tuple(0, 0, 26) }) {
            client.setCell(row, ch, out, 1);
            QCOMPARE(client.cell(row, ch, out), 0.0);
        }
        client.setCell(0, 4, 0, std::numeric_limits<double>::quiet_NaN());
        QCOMPARE(client.cell(0, 4, 0), 1.5);
    }

    // --- Errors

    void lastError()
    {
        Script script;
        MixerClient client(script.path);
        QSignalSpy changed(&client, &MixerClient::lastErrorChanged);
        CONNECT(client);
        QCOMPARE(client.lastError(), QString());
        QTest::ignoreMessage(QtWarningMsg, "The mixer service says: Not like that.");
        script.send(Error{ "Not like that." });
        QTRY_COMPARE(client.lastError(), QString("Not like that."));
        QCOMPARE(changed.count(), 1);
        QVERIFY(client.connected());

        // It is about the service that said it.
        script.server.close();
        script.socket->abort();
        QTRY_COMPARE(client.lastError(), QString());
        QCOMPARE(changed.count(), 2);
        QVERIFY(!client.reached());
    }

    void otherVersion_data()
    {
        QTest::addColumn<int>("version");
        QTest::addColumn<QString>("expected");
        QTest::newRow("older") << kProtocolVersion - 1 << "An older mixer service is running";
        QTest::newRow("newer") << kProtocolVersion + 1 << "A newer mixer service is running";
    }
    void otherVersion()
    {
        QFETCH(int, version);
        QFETCH(QString, expected);
        QTemporaryDir dir;
        QLocalServer server;
        QVERIFY(server.listen(dir.filePath("test.sock")));
        connect(&server, &QLocalServer::newConnection, &server, [&] {
            QLocalSocket *const socket = server.nextPendingConnection();
            connect(socket, &QLocalSocket::readyRead, socket, [=] {
                socket->write(encodeFrame(FrameType::Json, buildEvent(Error{ "Version!", version })));
                socket->disconnectFromServer();
            });
        });
        QTest::ignoreMessage(QtWarningMsg, "The mixer service says: Version!");
        MixerClient client(dir.filePath("test.sock"));
        client.setStopCommand("/some/hdspmixerd --stop");
        QTRY_VERIFY(!client.lastError().isEmpty());
        QVERIFY2(client.lastError().startsWith(expected), qPrintable(client.lastError()));
        QCOMPARE(client.lastError().contains("/some/hdspmixerd --stop"),
                 version < kProtocolVersion);
        QVERIFY(!client.connected());
        QVERIFY(client.reached());
        // It stays for as long as that service answers, and is logged once.
        QSignalSpy changed(&client, &MixerClient::lastErrorChanged);
        QTest::qWait(1200);
        QCOMPARE(changed.count(), 0);
        server.close();
        QTRY_COMPARE(client.lastError(), QString());
    }

    void triesAtOnceWhenAsked()
    {
        QTemporaryDir dir;
        MixerClient client(dir.filePath("test.sock"));
        QVERIFY(!client.reached());
        QTest::qWait(20);
        QLocalServer server;
        QVERIFY(server.listen(dir.filePath("test.sock")));
        client.tryNow();
        QVERIFY(QTest::qWaitFor([&] { return client.reached(); }, 100));
    }

    // --- What the service says

    void olderValuesAreIgnored()
    {
        Script script;
        MixerClient client(script.path);
        CONNECT(client);
        client.set(kLevel1, 0.5); // 1
        script.change(client, { { kLevel1, 0.9 }, { kLevel5, 0.8 } }, 0);
        QCOMPARE(level(client, 0), 0.5);
        QCOMPARE(level(client, 4), 0.8);
        script.change(client, { { kLevel1, 0.4 } }, 1);
        QCOMPARE(level(client, 0), 0.4);
        // Not even sent yet.
        client.set(kLevel1, 0.6);
        script.send(Changed{ { { id(kLevel1), 0.9 } } }, 1);
        QTRY_COMPARE(script.received.size(), 2);
        QTest::qWait(20);
        QCOMPARE(level(client, 0), 0.6);
        // The same for a whole state,
        script.mixer.set(id(kLevel1), 0.1);
        script.mixer.set(id(kLevel5), 0.2);
        script.deliver(client, script.state(), 1);
        QCOMPARE(level(client, 0), 0.6);
        QCOMPARE(level(client, 4), 0.2);
        script.deliver(client, script.state(), 2);
        QCOMPARE(level(client, 0), 0.1);
        // for both controls of a cell,
        client.setCell(0, 0, 1, 0.3); // 3
        const double shown = level(client, 0);
        script.change(client, { { kLevel1, 1 }, { kPan1, 1 } }, 2);
        QCOMPARE(level(client, 0), shown);
        QCOMPARE(client.cell(0, 0, 1), 0.3);
        script.change(client, { { kLevel1, 1 }, { kPan1, 1 } }, 3);
        QCOMPARE(client.cell(0, 0, 1), 1.0);
        // and for names.
        client.rename(0, 0, "Mine"); // 4
        script.deliver(client, ChannelName{ Row::Input, 0, "Theirs" }, 3);
        QCOMPARE(role(client.inputs(), 0, StripModel::NameRole).toString(), QString("Mine"));
        script.deliver(client, ChannelName{ Row::Input, 0, "Theirs" }, 4);
        QCOMPARE(role(client.inputs(), 0, StripModel::NameRole).toString(), QString("Theirs"));
    }

    // The two strips' links are one control.
    void linkIsOneControl()
    {
        Script script;
        MixerClient client(script.path);
        CONNECT(client);
        client.set("/input/2/link", 1);
        script.change(client, { { "/input/1/link", 0 }, { "/input/2/link", 0 } }, 0);
        QCOMPARE(role(client.inputs(), 0, StripModel::LinkedRole).toBool(), true);
        client.beginEdit(kLink1);
        script.change(client, { { "/input/1/link", 0 }, { "/input/2/link", 0 } }, 1);
        QCOMPARE(role(client.inputs(), 1, StripModel::LinkedRole).toBool(), true);
        client.endEdit("/input/2/link");
        QCOMPARE(role(client.inputs(), 1, StripModel::LinkedRole).toBool(), false);
    }

    // The answers to a drag's older steps must not pull the partner back.
    void answersDoNotPullThePartnerBack()
    {
        Script script;
        script.mixer.set(id(kLink1), 1);
        MixerClient client(script.path);
        CONNECT(client);
        client.set(kLevel1, 0.5); // 1
        QTRY_COMPARE(script.received.size(), 1);
        client.set(kLevel1, 0.6); // 2
        QTRY_COMPARE(script.received.size(), 2);
        script.change(client, { { kLevel2, 0.5 } }, 1);
        QCOMPARE(level(client, 0), 0.6);
        QCOMPARE(level(client, 1), 0.6);
        script.change(client, { { kLevel2, 0.6 } }, 2);
        QCOMPARE(level(client, 1), 0.6);
        // Now nothing is under way, so the next value is the service's own.
        script.change(client, { { kLevel2, 0.7 } }, 2);
        QCOMPARE(level(client, 1), 0.7);
    }

    void olderAnswerThenUnlinked()
    {
        Script script;
        script.mixer.set(id(kLink1), 1);
        MixerClient client(script.path);
        CONNECT(client);
        client.set(kLevel1, 0.5); // 1
        QTRY_COMPARE(script.received.size(), 1);
        client.set(kLevel1, 0.6); // 2
        script.change(client, { { kLevel2, 0.5 } }, 1);
        QCOMPARE(level(client, 1), 0.6);
        script.change(client, { { kLink1, 0 }, { "/input/2/link", 0 } }, 1);
        QCOMPARE(level(client, 0), 0.6);
        QCOMPARE(level(client, 1), 0.5); // what was held back
    }

    void partnerFollowsADrag_data()
    {
        QTest::addColumn<QString>("strip");
        QTest::addColumn<QString>("control");
        QTest::newRow("output level") << "/output/%1" << "/level";
        QTest::newRow("input level") << "/input/%1" << "/send/1/level";
        QTest::newRow("input pan") << "/input/%1" << "/send/1/pan"; // mirrored
    }
    void partnerFollowsADrag()
    {
        QFETCH(QString, strip);
        QFETCH(QString, control);
        const QString path = strip.arg(1) + control, partner = strip.arg(2) + control;
        const bool pan = control.endsWith("pan");
        Rig rig;
        MixerClient client(rig.path);
        CONNECT(client);
        client.set(strip.arg(1) + "/link", 1);
        client.set(path, 0);
        QTRY_COMPARE(rig.value(path), 0.0);
        QTest::qWait(20);
        const auto shown = [&](const QString &path) { return client.mixer().get(id(path)).value(); };
        double last = 0;
        int backwards = 0, apart = 0;
        for (int i = 1; i <= 500; ++i) {
            client.set(path, i / 500.0);
            QCoreApplication::processEvents();
            const double now = pan ? 1.0 - shown(partner) : shown(partner);
            backwards += now < last - 1e-9;
            apart += std::abs(now - shown(path)) > 1e-9;
            last = now;
        }
        QCOMPARE(backwards, 0);
        QCOMPARE(apart, 0);
        QTRY_COMPARE(rig.value(path), 1.0);
        QTest::qWait(20);
        QVERIFY(sameValues(client.mixer(), rig.engine->mixer()));
    }

    void unlinkedWhileTheLinkIsHeld()
    {
        Script script;
        script.mixer.set(id(kLevel1), 0.4);
        script.mixer.set(id(kLink1), 1);
        MixerClient client(script.path);
        CONNECT(client);
        client.beginEdit(kLink1);
        script.change(client, { { kLink1, 0 }, { "/input/2/link", 0 } }, 0);
        client.set(kLevel1, 0.5); // still shown as linked, so both move
        QCOMPARE(level(client, 1), 0.5);
        client.endEdit(kLink1);
        QCOMPARE(level(client, 0), 0.5);
        QCOMPARE(level(client, 1), 0.4);
    }

    void unlinkedMeanwhile()
    {
        Script script;
        script.mixer.set(id(kLevel1), 0.4);
        script.mixer.set(id(kLink1), 1);
        MixerClient client(script.path);
        CONNECT(client);
        client.set(kLevel1, 0.5); // 1
        script.change(client, { { kLevel2, 0.5 } }, 1);
        client.set(kLevel1, 0.6); // 2, but the service has unlinked them
        client.set(kMute1, 1);    // 3
        QCOMPARE(level(client, 1), 0.6);
        script.change(client, { { "/input/2/link", 0 }, { kLink1, 0 } }, 1);
        QCOMPARE(level(client, 0), 0.6);
        QCOMPARE(level(client, 1), 0.5); // not 0.4
        QCOMPARE(role(client.inputs(), 1, StripModel::MutedRole).toBool(), false);
        QCOMPARE(role(client.inputs(), 0, StripModel::MutedRole).toBool(), true);
    }

    void unlinkedMeanwhileWithEditsOfBoth()
    {
        Script script;
        script.mixer.set(id(kLink1), 1);
        MixerClient client(script.path);
        CONNECT(client);
        client.set(kLevel2, 0.7); // 1
        client.set(kLevel1, 0.5); // 2, moves both
        script.change(client, { { kLink1, 0 }, { "/input/2/link", 0 } }, 0);
        QCOMPARE(level(client, 0), 0.5);
        QCOMPARE(level(client, 1), 0.7); // what we set it to ourselves
    }

    // The service unlinks, then handles our edit, then our unlinking, and has
    // nothing more to say about the partner.
    void unlinkedOnBothSides()
    {
        Script script;
        script.mixer.set(id(kLevel1), 0.4);
        script.mixer.set(id(kLink1), 1);
        MixerClient client(script.path);
        CONNECT(client);
        client.set(kLevel1, 0.5);
        client.set(kLink1, 0);
        script.change(client, { { kLink1, 0 }, { "/input/2/link", 0 } }, 0);
        QCOMPARE(level(client, 0), 0.5);
        QCOMPARE(level(client, 1), 0.4);
    }

    // We link while the odd strip's new level is on its way to us. The service
    // copies that, finds the even strip has it already and tells nothing.
    void linkedWhileTheLevelChanged()
    {
        Script script;
        script.mixer.set(id(kLevel1), 0.3);
        script.mixer.set(id(kLevel2), 0.5);
        MixerClient client(script.path);
        CONNECT(client);
        client.set(kLink1, 1);
        QCOMPARE(level(client, 1), 0.3);
        script.change(client, { { kLevel1, 0.5 } }, 0);
        script.change(client, { { "/input/2/link", 1 } }, 1);
        QCOMPARE(level(client, 0), 0.5);
        QCOMPARE(level(client, 1), 0.5);
    }

    // Somebody else linked them first. Then our linking copies nothing in the
    // service, which says nothing about it.
    void linkedOnBothSides()
    {
        Script script;
        script.mixer.set(id(kLevel1), 1);
        script.mixer.set(id(kLevel2), 0.5);
        MixerClient client(script.path);
        CONNECT(client);
        client.set(kLevel2, 0); // 1
        QTRY_COMPARE(script.received.size(), 1);
        client.set(kLink1, 1); // 2
        QCOMPARE(level(client, 1), 1.0);
        script.change(client, { { kLink1, 1 }, { "/input/2/link", 1 }, { kLevel2, 1 } }, 0);
        script.change(client, { { kLevel1, 0 } }, 1);
        QCOMPARE(level(client, 0), 0.0);
        QCOMPARE(level(client, 1), 0.0);
    }

    void linkedWhileTheLinkIsHeld()
    {
        Script script;
        script.mixer.set(id(kLevel1), 0.4);
        script.mixer.set(id(kLevel2), 0.4);
        MixerClient client(script.path);
        CONNECT(client);
        client.beginEdit(kLink1);
        script.change(client, { { kLink1, 1 }, { "/input/2/link", 1 } }, 0);
        client.beginEdit(kLevel1);
        script.change(client, { { kLevel1, 0.6 }, { kLevel2, 0.6 } }, 0);
        client.set(kLink1, 1); // shows the held 0.4, but copies nothing there
        QCOMPARE(level(client, 1), 0.6);
        client.endEdit(kLevel1);
        QCOMPARE(level(client, 0), 0.6);
        QCOMPARE(level(client, 1), 0.6);
    }

    void remoteLinkDoesNotMoveOurEdit()
    {
        Script script;
        script.mixer.set(id(kLevel1), 0.4);
        MixerClient client(script.path);
        CONNECT(client);
        client.set(kLevel2, 0.7);
        script.change(client, { { kLink1, 1 }, { "/input/2/link", 1 }, { kLevel2, 0.4 } }, 0);
        QCOMPARE(level(client, 0), 0.4);
        QCOMPARE(level(client, 1), 0.7);
        script.change(client, { { kLevel1, 0.7 } }, 1);
        QCOMPARE(level(client, 0), 0.7);
        QCOMPARE(level(client, 1), 0.7);
    }

    void heldControl()
    {
        Script script;
        MixerClient client(script.path);
        CONNECT(client);
        client.beginEdit(kLevel1);
        client.set(kLevel1, 0.5); // 1
        script.change(client, { { kLevel1, 0.6 }, { kLevel5, 0.6 } }, 1);
        script.change(client, { { kLevel1, 0.7 } }, 1);
        QCOMPARE(level(client, 0), 0.5);
        QCOMPARE(level(client, 4), 0.6);
        QSignalSpy changed(client.inputs(), &StripModel::dataChanged);
        client.endEdit(kLevel1); // they came after our edit
        QCOMPARE(level(client, 0), 0.7);
        QCOMPARE(changed.count(), 1);

        client.beginEdit(kLevel1);
        script.change(client, { { kLevel1, 0.9 } }, 1);
        client.set(kLevel1, 0.2); // 2, after it
        client.endEdit(kLevel1);
        QCOMPARE(level(client, 0), 0.2);
        QTRY_COMPARE(script.received.size(), 2);

        // It arrived later, but the service had not seen our edit yet.
        client.beginEdit(kLevel1);
        client.set(kLevel1, 0.3); // 3
        script.change(client, { { kLevel1, 0.9 } }, 2);
        client.endEdit(kLevel1);
        QCOMPARE(level(client, 0), 0.3);

        // A whole state is held back too.
        client.beginEdit(kLevel1);
        script.mixer.set(id(kLevel1), 1.5);
        script.deliver(client, script.state(), 3);
        QCOMPARE(level(client, 0), 0.3);
        client.endEdit(kLevel1);
        QCOMPARE(level(client, 0), 1.5);
        client.endEdit(kLevel1); // once too often
        client.endEdit("nonsense");
        QCOMPARE(level(client, 0), 1.5);
    }

    // --- Taking an edit back

    void restoresBothStrips_data()
    {
        QTest::addColumn<bool>("link");
        QTest::addColumn<double>("level");
        QTest::addColumn<bool>("processed"); // the edit, before it is taken back
        QTest::newRow("linked") << true << 1.0 << true;
        QTest::newRow("linked, at once") << true << 1.0 << false;
        QTest::newRow("off") << false << 0.0 << true;
        QTest::newRow("off, at once") << false << 0.0 << false;
    }
    void restoresBothStrips()
    {
        QFETCH(bool, link);
        QFETCH(double, level);
        QFETCH(bool, processed);
        Rig rig;
        for (const char *strip : { "1", "2" }) {
            rig.engine->set(id(QString("/input/%1/send/1/level").arg(strip)), level, 0);
            rig.engine->set(id(QString("/input/%1/send/1/pan").arg(strip)), 0.2, 0);
        }
        rig.engine->set(id(kLink1), link, 0);
        MixerClient client(rig.path), other(rig.path);
        CONNECT(client);
        CONNECT(other);
        const Mixer before = rig.engine->mixer();
        client.beginEdit(kLevel1);
        client.beginEdit(kPan1);
        const QVariant saved = client.savedSend(kInput, 0, 0);
        client.setCell(kInput, 0, 0, 0.3);
        if (processed) {
            QTest::qWait(30);
            QVERIFY(!sameValues(rig.engine->mixer(), before, true));
        }
        client.setCell(kInput, 0, 0, 0.4);
        client.restoreSend(saved);
        client.endEdit(kLevel1);
        client.endEdit(kPan1);
        for (int i = 0; i < 5; ++i) { // never anything else on the way
            QVERIFY(sameValues(client.mixer(), before));
            QTest::qWait(10);
        }
        QVERIFY(sameValues(rig.engine->mixer(), before));
        QVERIFY(sameValues(other.mixer(), before));
    }

    void restoreRacesAnothersChange()
    {
        Rig rig;
        rig.engine->set(id(kLevel1), 1.0, 0);
        rig.engine->set(id(kLink1), 1, 0);
        MixerClient client(rig.path), other(rig.path);
        CONNECT(client);
        CONNECT(other);
        const Mixer before = rig.engine->mixer();
        const QVariant saved = client.savedSend(kInput, 1, 0);
        client.setCell(kInput, 1, 0, 0.3);
        // The service gets these before the restoring, and we hear of them after it.
        rig.engine->set(id(kLevel1), 0.6, 0);
        rig.engine->set(id("/input/2/send/1/pan"), 0.9, 0);
        client.restoreSend(saved);
        QTest::qWait(50);
        QVERIFY(sameValues(rig.engine->mixer(), before));
        QVERIFY(sameValues(client.mixer(), before));
        QVERIFY(sameValues(other.mixer(), before));
        // And these after it.
        rig.engine->set(id(kPan1), 0.7, 0);
        client.restoreSend(saved);
        QTRY_COMPARE(rig.value(kPan1), *before.get(id(kPan1)));
        rig.engine->set(id(kLevel1), 0.6, 0);
        QTest::qWait(50);
        QCOMPARE(rig.value(kLevel2), 0.6);
        QVERIFY(sameValues(client.mixer(), rig.engine->mixer()));
        QVERIFY(sameValues(other.mixer(), rig.engine->mixer()));
    }

    void restoreRacesALink_data()
    {
        QTest::addColumn<bool>("linkedBefore");
        QTest::newRow("unlinked") << true;
        QTest::newRow("linked") << false;
    }
    void restoreRacesALink()
    {
        QFETCH(bool, linkedBefore);
        Rig rig;
        rig.engine->set(id(kLevel1), 1.0, 0);
        rig.engine->set(id(kLink1), linkedBefore, 0);
        MixerClient client(rig.path);
        CONNECT(client);
        const QVariant saved = client.savedSend(kInput, 0, 0);
        client.setCell(kInput, 0, 0, 0.3);
        QTest::qWait(30);
        rig.engine->set(id(kLink1), !linkedBefore, 0); // we have not heard of it
        client.restoreSend(saved);
        QCOMPARE(level(client, 0), 1.0);
        QTest::qWait(50);
        // Refused, and shown as it is
        QCOMPARE(rig.value(kLevel1), 0.3);
        QCOMPARE(rig.value(kLevel2), 0.3);
        QVERIFY(sameValues(client.mixer(), rig.engine->mixer()));
        // Now we know, and need not ask.
        client.set(kLevel1, 0.4);
        const Mixer now = client.mixer();
        client.restoreSend(saved);
        QVERIFY(sameValues(client.mixer(), now));
        QTest::qWait(50);
        QVERIFY(sameValues(rig.engine->mixer(), now));
    }

    void restoreIsSentInOrder()
    {
        Script script;
        MixerClient client(script.path);
        CONNECT(client);
        const QVariant saved = client.savedSend(kInput, 0, 0);
        QVERIFY(saved.isValid());
        client.setCell(kInput, 0, 0, 0.3);
        client.restoreSend(saved);
        client.restoreSend(saved); // counts for both
        client.setCell(kInput, 0, 0, 0.4); // must not take the first one's place
        client.set(kLevel5, 0.5);
        QTRY_COMPARE(script.received.size(), 4);
        const size_t kinds[] = { Request(SetCell{}).index(), Request(RestoreSend{}).index(),
                                 Request(SetCell{}).index(), Request(SetParam{}).index() };
        for (int i = 0; i < 4; ++i) {
            QCOMPARE(script.received[i].request.index(), kinds[i]);
            QCOMPARE(script.received[i].numbers.n, i + 1);
        }
        QCOMPARE(std::get<SetCell>(script.received[0].request).gain, 0.3);
    }

    // An answer to an older step of the drag comes after the restoring.
    void restoredStripsIgnoreOlderAnswers()
    {
        Script script;
        script.mixer.set(id(kLevel1), 1.0);
        script.mixer.set(id(kLink1), 1.0);
        MixerClient client(script.path);
        CONNECT(client);
        const Mixer before = client.mixer();
        const QVariant saved = client.savedSend(kInput, 0, 0);
        client.setCell(kInput, 0, 0, 0.3); // 1
        QTRY_COMPARE(script.received.size(), 1);
        client.restoreSend(saved); // 2
        const QString pan2 = "/input/2/send/1/pan";
        script.change(client, { { kLevel1, 0.3 }, { kPan1, 0 }, { kLevel2, 0.3 }, { pan2, 1 } }, 1);
        QVERIFY(sameValues(client.mixer(), before));
        script.change(client, { { kLevel1, 0.5 }, { kPan1, 0 }, { kLevel2, 0.6 }, { pan2, 0 } }, 2);
        QCOMPARE(level(client, 0), 0.5);
        QCOMPARE(level(client, 1), 0.6);
        QCOMPARE(client.mixer().get(id(pan2)), std::optional(0.0));
    }

    void restoringNonsense()
    {
        Rig rig;
        MixerClient client(rig.path);
        QVERIFY(!client.savedSend(kInput, 0, 0).isValid());
        CONNECT(client);
        QVERIFY(!client.savedSend(kOutput, 0, 0).isValid());
        QVERIFY(!client.savedSend(7, 0, 0).isValid());
        QVERIFY(!client.savedSend(kInput, 26, 0).isValid());
        QVERIFY(!client.savedSend(kInput, 0, -1).isValid());
        QVERIFY(client.savedSend(kPlayback, 0, 25).isValid());
        const Mixer before = client.mixer();
        client.restoreSend({});
        client.restoreSend(3);
        QVERIFY(sameValues(client.mixer(), before));
        // Saved before the connection was lost
        client.set(kLevel1, 0.5);
        const QVariant saved = client.savedSend(kInput, 0, 0);
        client.set(kLevel1, 0.25);
        QTRY_COMPARE(rig.value(kLevel1), 0.25);
        rig.stop();
        QTRY_VERIFY(!client.connected());
        client.restoreSend(saved);
        QCOMPARE(level(client, 0), 0.25);
    }

    // Two clients and the card's speed change at random, with messages under way.
    // In the end all must agree.
    void allAgreeInTheEnd_data()
    {
        QTest::addColumn<uint>("seed");
        for (uint seed = 1; seed <= 20; ++seed)
            QTest::addRow("%u", seed) << seed;
    }
    void allAgreeInTheEnd()
    {
        QFETCH(uint, seed);
        QRandomGenerator random(seed);
        Rig rig;
        MixerClient a(rig.path), b(rig.path);
        CONNECT(a);
        CONNECT(b);
        const char *controls[] = { "/input/%1/send/1/level", "/input/%1/send/1/pan",
                                   "/input/%1/mute",         "/input/%1/solo",
                                   "/input/%1/link",         "/output/%1/level",
                                   "/output/%1/link",        "/input/%1/link" };
        const QString names[] = { "", "A", "B", " c " };
        QVariant saved[2]; // by each client
        // The two rates' output levels differ, so one can tell whether an edit has
        // landed at the other rate. Nothing else than an edit sets them to these.
        int strays = 0;
        connect(rig.engine.get(), &Engine::changed, this, [&](const std::vector<Change> &changes) {
            const bool twice = rig.engine->speed() == Speed::Double;
            for (const Change &change : changes)
                if (change.id.kind == Kind::OutputLevel && change.value != 1.0)
                    strays += (change.value == 0.1) != twice;
        });
        int speedChanges = 0;
        connect(&rig.card, &CardBackend::speedChanged, this, [&] { ++speedChanges; });
        for (int i = 0; i < 1500; ++i) {
            MixerClient &client = random.bounded(2) ? a : b;
            const int ch = random.bounded(2); // one pair, to have many conflicts
            const double value = random.bounded(5) / 4.0;
            const int control = random.bounded(8);
            const QString path = QString(controls[control]).arg(ch + 1);
            const int action = random.bounded(46);
            if (action < 26 && control == 5)
                client.set(path, client.inputs()->rowCount() == 14 ? 0.1 : 0.2);
            else if (action < 26)
                client.set(path, value);
            else if (action < 32)
                client.setCell(kInput, ch, random.bounded(2), value * 2);
            else if (action < 34)
                client.beginEdit(path);
            else if (action < 37)
                client.endEdit(path);
            else if (action == 37)
                client.rename(kInput, ch, names[random.bounded(4)]);
            else if (action == 38 && random.bounded(5) == 0)
                client.readFromCard();
            else if (action == 39) // with edits of both under way, or not sent yet
                rig.card.setSpeed(random.bounded(2) ? Speed::Single : Speed::Double);
            else if (action >= 40 && action < 42)
                saved[&client == &b] = client.savedSend(kInput, ch, 0);
            else if (action >= 42)
                client.restoreSend(saved[&client == &b]);
            if (random.bounded(3) == 0)
                QCoreApplication::processEvents(QEventLoop::AllEvents, 0);
        }
        for (MixerClient *client : { &a, &b })
            for (const char *control : controls)
                for (int ch : { 1, 2 })
                    client->endEdit(QString(control).arg(ch));
        QTRY_VERIFY(sameValues(a.mixer(), rig.engine->mixer(), true)
                    && sameValues(b.mixer(), rig.engine->mixer(), true));
        QTest::qWait(50); // they still have to when everything has arrived
        QVERIFY(sameValues(a.mixer(), rig.engine->mixer()));
        QVERIFY(sameValues(b.mixer(), rig.engine->mixer()));
        QCOMPARE(strays, 0);
        QVERIFY(speedChanges > 5);
        for (int ch : { 0, 1 }) {
            const QString name = rig.engine->name(Row::Input, ch);
            QCOMPARE(role(a.inputs(), ch, StripModel::NameRole).toString(), name);
            QCOMPARE(role(b.inputs(), ch, StripModel::NameRole).toString(), name);
        }
        for (int ch = 0; ch < a.inputs()->rowCount(); ++ch) {
            const Mixer &mixer = rig.engine->mixer();
            QCOMPARE(level(a, ch), mixer.get({ Kind::SendLevel, Row::Input, ch, 0 }).value());
            QCOMPARE(role(a.inputs(), ch, StripModel::AudibleRole).toBool(),
                     mixer.audible(Row::Input, ch));
        }
    }

    void readFromCard()
    {
        Rig rig;
        MixerClient client(rig.path);
        CONNECT(client);
        client.set(kLevel1, 0.5);
        QTRY_COMPARE(rig.card.readGain(0, 0), std::optional(16384));
        QVERIFY(rig.card.writeGain(0, 0, 32768));
        client.set(kLevel5, 0.5);
        client.readFromCard();
        client.set(kLevel5, 0.25); // must stay after it
        QTRY_COMPARE(level(client, 0), 1.0);
        QTest::qWait(20);
        QCOMPARE(level(client, 4), 0.25);
        QVERIFY(sameValues(client.mixer(), rig.engine->mixer()));
    }

    // --- Submix

    void selectedPair()
    {
        Rig rig;
        for (int ch = 0; ch < 26; ++ch) {
            rig.engine->set({ Kind::SendLevel, Row::Input, ch, 2 }, 0.5, 0);
            rig.engine->set({ Kind::SendPan, Row::Input, ch, 2 }, 0.25, 0);
            rig.engine->set({ Kind::SendLevel, Row::Playback, ch, 2 }, 0.5, 0);
        }
        MixerClient client(rig.path);
        CONNECT(client);
        QSignalSpy inputs(client.inputs(), &StripModel::dataChanged);
        QSignalSpy playbacks(client.playbacks(), &StripModel::dataChanged);
        QSignalSpy outputs(client.outputs(), &StripModel::dataChanged);
        QSignalSpy selected(&client, &MixerClient::selectedPairChanged);
        client.setSelectedPair(2);
        QCOMPARE(selected.count(), 1);
        QCOMPARE(inputs.count(), 1);
        QCOMPARE(inputs[0][0].toModelIndex().row(), 0);
        QCOMPARE(inputs[0][1].toModelIndex().row(), 25);
        QCOMPARE(inputs[0][2].value<QList<int>>(),
                 QList<int>({ StripModel::LevelRole, StripModel::PosRole, StripModel::DbRole,
                              StripModel::PanRole }));
        QCOMPARE(playbacks.count(), 1);
        QCOMPARE(outputs.count(), 0); // they do not depend on it
        QCOMPARE(level(client, 25), 0.5);
        QCOMPARE(role(client.inputs(), 25, StripModel::PanRole).toDouble(), 0.25);
        client.setSelectedPair(2);
        QCOMPARE(selected.count(), 1);
        client.setSelectedPair(99);
        QCOMPARE(client.selectedPair(), 12);
        client.setSelectedPair(-1);
        QCOMPARE(client.selectedPair(), 0);
    }

    void smallerLayout()
    {
        Rig rig;
        MixerClient client(rig.path);
        CONNECT(client);
        client.setSelectedPair(12);
        client.beginEdit(kLevel1);
        QSignalSpy reset(client.inputs(), &StripModel::modelReset);
        QSignalSpy selected(&client, &MixerClient::selectedPairChanged);
        QSignalSpy pairNames(&client, &MixerClient::pairNamesChanged);
        QSignalSpy cells(&client, &MixerClient::cellsChanged);
        rig.card.setSpeed(Speed::Double);
        QTRY_COMPARE(client.inputs()->rowCount(), 14);
        QCOMPARE(client.sampleSpeed(), QString("double"));
        QCOMPARE(client.selectedPair(), 6);
        QCOMPARE(selected.count(), 1);
        QCOMPARE(reset.count(), 1);
        QCOMPARE(pairNames.count(), 1);
        QCOMPARE(cells.count(), 1);
        QCOMPARE(client.pairNames().size(), 7);
        QCOMPARE(role(client.playbacks(), 0, StripModel::MeterIndexRole).toInt(), 14);
        QVERIFY(sameValues(client.mixer(), rig.engine->mixer()));
        rig.engine->set(id(kLevel1), 0.5, 0); // no longer held
        QTRY_COMPARE(client.cell(0, 0, 0), 0.5);
    }

    // The mix that the user chose, even if it does not exist all the time.
    void chosenPairComesBack()
    {
        Rig rig;
        MixerClient client(rig.path);
        CONNECT(client);
        QSignalSpy chosen(&client, &MixerClient::chosenPairChanged);
        client.setSelectedPair(12);
        QCOMPARE(chosen.count(), 1);
        rig.card.setSpeed(Speed::Double);
        QTRY_COMPARE(client.selectedPair(), 6);
        QCOMPARE(client.chosenPair(), 12);
        rig.card.setSpeed(Speed::Single);
        QTRY_COMPARE(client.selectedPair(), 12);
        QCOMPARE(chosen.count(), 1);

        // Another choice counts, also if that mix is shown already.
        rig.card.setSpeed(Speed::Double);
        QTRY_COMPARE(client.selectedPair(), 6);
        client.setSelectedPair(6);
        QCOMPARE(client.chosenPair(), 6);
        QCOMPARE(chosen.count(), 2);
        rig.card.setSpeed(Speed::Single);
        QTRY_COMPARE(client.inputs()->rowCount(), 26);
        QCOMPARE(client.selectedPair(), 6);

        // One from last time, before there are that many
        rig.card.setSpeed(Speed::Double);
        QTRY_COMPARE(client.inputs()->rowCount(), 14);
        client.setSelectedPair(12);
        QCOMPARE(client.selectedPair(), 6);
        rig.card.setSpeed(Speed::Single);
        QTRY_COMPARE(client.selectedPair(), 12);
        QVERIFY(sameValues(client.mixer(), rig.engine->mixer()));
    }

    // What was not sent yet was meant for other channels.
    void unsentEditsAreDroppedWithTheLayout()
    {
        Script script;
        MixerClient client(script.path);
        CONNECT(client);
        // Edits in the same pass in which the new layout is read.
        connect(&client, &MixerClient::warningsChanged, &client, [&] {
            if (client.warnings() == QStringList("edit now")) {
                client.set(kLevel1, 0.5);
                client.rename(0, 0, "Vox");
            }
        });
        script.changeSpeed(Speed::Double);
        script.send(Status{ true, Speed::Double, { "edit now" } });
        script.send(script.state());
        QTRY_COMPARE(client.inputs()->rowCount(), 14);
        QTest::qWait(20);
        QVERIFY(script.received.isEmpty());
        QCOMPARE(level(client, 0), 0.0);
        QCOMPARE(role(client.inputs(), 0, StripModel::NameRole).toString(), QString("ADAT1 1"));
        client.set(kLevel1, 0.5);
        QTRY_COMPARE(script.received.size(), 1);
    }

    // The service ignores what was meant for the layout before, so the client
    // forgets all of that and shows the new state as it is. What the service says
    // from then on counts, although it has not answered the old edits yet.
    void nothingIsLeftOfTheLayoutBefore()
    {
        Script script;
        script.mixer.set(id(kLink1), 1);
        MixerClient client(script.path);
        CONNECT(client);
        client.beginEdit(kLevel1);
        client.set(kLevel1, 0.5); // 1; moves the partner as well
        client.rename(0, 0, "Vox"); // 2
        QTRY_COMPARE(script.received.size(), 2);
        connect(&client, &MixerClient::warningsChanged, &client, [&] {
            if (client.warnings() == QStringList("edit now")) {
                client.set(kLevel1, 0.7); // 3
                client.rename(0, 1, "Lost"); // 4
            }
        });
        script.changeSpeed(Speed::Double);
        script.mixer.set(id(kLink1), 1);
        script.send(Status{ true, Speed::Double, { "edit now" } });
        script.send(script.state(), 0);
        QTRY_COMPARE(client.inputs()->rowCount(), 14);
        const auto name = [&](int ch) {
            return role(client.inputs(), ch, StripModel::NameRole).toString();
        };
        QVERIFY(sameValues(client.mixer(), script.mixer));
        QCOMPARE(name(0), QString("ADAT1 1"));
        QCOMPARE(name(1), QString("ADAT1 2"));

        script.change(client, { { kLevel1, 0.2 }, { kLevel2, 0.3 } }, 0);
        script.deliver(client, ChannelName{ Row::Input, 0, "Theirs" }, 0);
        QCOMPARE(level(client, 0), 0.2);
        QCOMPARE(level(client, 1), 0.3);
        QCOMPARE(name(0), QString("Theirs"));
        QCOMPARE(script.received.size(), 2);
        QCOMPARE(script.hellos, 1);

        // Numbers go on, or the service's answers to the old edits would count.
        client.set(kLevel1, 0.4);
        QTRY_COMPARE(script.received.size(), 3);
        QCOMPARE(script.received.last().numbers.n, 5);
        QCOMPARE(script.received.last().numbers.g, script.g);
        script.change(client, { { kLevel1, 0.9 } }, 4);
        QCOMPARE(level(client, 0), 0.4);
    }

    void changesCarryTheLayoutsNumber()
    {
        Script script;
        script.g = 7;
        MixerClient client(script.path);
        CONNECT(client);
        client.set(kLevel1, 0.5);
        client.setCell(kInput, 3, 0, 0.5);
        client.restoreSend(client.savedSend(kInput, 5, 0));
        client.rename(kInput, 0, "Vox");
        client.readFromCard();
        QTRY_COMPARE(script.received.size(), 5);
        for (const Script::Received &r : script.received)
            QCOMPARE(r.numbers.g, 7);
    }

    // Edits that are under way when the rate changes must not land on the channels
    // that have those paths then.
    void editsStayWithTheirLayout()
    {
        Rig rig;
        MixerClient client(rig.path);
        CONNECT(client);
        rig.card.setSpeed(Speed::Double);
        QTRY_COMPARE(client.inputs()->rowCount(), 14);
        rig.card.setSpeed(Speed::Single);
        QTRY_COMPARE(client.inputs()->rowCount(), 26);
        const double before = rig.value(kLevel1);
        client.set(kLevel1, 1.5);
        client.rename(0, 4, "Fifth"); // at double speed, that is another port's first
        QTimer::singleShot(0, &rig.card, [&] { rig.card.setSpeed(Speed::Double); });
        QTRY_COMPARE(client.inputs()->rowCount(), 14);
        QTest::qWait(50);
        QCOMPARE(rig.value(kLevel1), before);
        QCOMPARE(rig.engine->name(Row::Input, 4), QString("ADAT2 1"));
        QVERIFY(sameValues(client.mixer(), rig.engine->mixer()));
    }

    // --- Names

    void rename()
    {
        Rig rig;
        MixerClient client(rig.path);
        CONNECT(client);
        const auto shown = [&] { return role(client.inputs(), 0, StripModel::NameRole).toString(); };
        QSignalSpy changed(client.inputs(), &StripModel::dataChanged);
        client.rename(0, 0, "  Vox\n ");
        QCOMPARE(shown(), QString("Vox"));
        QCOMPARE(changed.count(), 1);
        QCOMPARE(changed[0][2].value<QList<int>>(), QList<int>{ StripModel::NameRole });
        QTRY_COMPARE(rig.engine->name(Row::Input, 0), QString("Vox"));
        client.rename(0, 0, QString(100, 'x'));
        QCOMPARE(shown(), QString(64, 'x'));
        QTRY_COMPARE(rig.engine->name(Row::Input, 0), QString(64, 'x'));
        client.rename(0, 0, " ");
        QCOMPARE(shown(), QString("ADAT1 1"));
        QTRY_COMPARE(rig.engine->name(Row::Input, 0), QString("ADAT1 1"));
        rig.engine->setName(Row::Input, 0, "Remote", 0);
        QTRY_COMPARE(shown(), QString("Remote"));
        client.rename(3, 0, "x");
        client.rename(0, 26, "x");
        client.rename(0, -1, "x");
    }

    void pairName_data()
    {
        QTest::addColumn<QString>("left");
        QTest::addColumn<QString>("right");
        QTest::addColumn<QString>("expected");
        const auto row = [](const char *left, const char *right, const char *expected) {
            QTest::addRow("%s, %s", left, right) << left << right << expected;
        };
        row("Main L", "Main R", "Main");
        row("Main left", "Main Right", "Main");
        row("main l", "main r", "main");
        row("Main-L", "Main-R", "Main");
        row("MainL", "MainR", "Main");
        row("ADAT1 1", "ADAT1 2", "ADAT1 1+2");
        row("ADAT1 9", "ADAT1 10", "ADAT1 9+10");
        row("Vox1", "Vox2", "Vox1+2");
        row("1", "2", "1+2");
        row("L", "R", "L / R");
        row("Left", "Right", "Left / Right");
        row("Vox", "Guitar", "Vox / Guitar");
        row("Hall", "Halr", "Hall / Halr");
        row("Main L", "Mon R", "Main L / Mon R");
        row("Main L", "Main 2", "Main L / Main 2");
        row("ADAT1 1", "ADAT2 1", "ADAT1 1 / ADAT2 1");
        row("Vox", "Vox", "Vox");
        row("Take 1", "Take", "Take 1 / Take");
    }
    void pairName()
    {
        QFETCH(QString, left);
        QFETCH(QString, right);
        QFETCH(QString, expected);
        Rig rig;
        MixerClient client(rig.path);
        CONNECT(client);
        QSignalSpy pairNames(&client, &MixerClient::pairNamesChanged);
        client.rename(kOutput, 4, left);
        client.rename(kOutput, 5, right);
        QCOMPARE(client.pairName(kOutput, 4), expected);
        QCOMPARE(client.pairName(kOutput, 5), expected);
        QCOMPARE(client.pairNames()[2], expected);
        QVERIFY(pairNames.count() >= 1);
        QCOMPARE(client.pairName(kOutput, 26), QString());
        QCOMPARE(client.pairName(7, 0), QString());
    }

    void renamePair()
    {
        Rig rig;
        MixerClient client(rig.path);
        CONNECT(client);
        const auto names = [&] {
            return QStringList{ role(client.playbacks(), 2, StripModel::NameRole).toString(),
                                role(client.playbacks(), 3, StripModel::NameRole).toString() };
        };
        client.renamePair(kPlayback, 3, " Click ");
        QCOMPARE(names(), QStringList({ "Click L", "Click R" }));
        QCOMPARE(client.pairName(kPlayback, 2), QString("Click"));
        client.renamePair(kPlayback, 2, QString(70, 'x'));
        QCOMPARE(names(), QStringList({ QString(62, 'x') + " L", QString(62, 'x') + " R" }));
        client.renamePair(kPlayback, 2, "");
        QCOMPARE(names(), QStringList({ "ADAT1 3", "ADAT1 4" }));
        // What an unchanged text field gives.
        client.renamePair(kPlayback, 2, client.pairName(kPlayback, 2));
        QCOMPARE(names(), QStringList({ "ADAT1 3", "ADAT1 4" }));
        // Also if it is longer than one name can be.
        const QString left(35, 'a'), right(35, 'b');
        client.rename(kPlayback, 2, left);
        client.rename(kPlayback, 3, right);
        client.renamePair(kPlayback, 2, client.pairName(kPlayback, 2));
        QCOMPARE(names(), QStringList({ left, right }));
        client.renamePair(kPlayback, 2, "Synth");
        QTRY_COMPARE(rig.engine->name(Row::Playback, 3), QString("Synth R"));
        QCOMPARE(rig.engine->name(Row::Playback, 2), QString("Synth L"));
        client.renamePair(kPlayback, 99, "x");
    }

    // --- Meters

    void masters()
    {
        Rig rig;
        MixerClient client(rig.path), other(rig.path);
        CONNECT(client);
        CONNECT(other);
        QSignalSpy mute(&client, &MixerClient::muteMasterChanged);
        QSignalSpy solo(&client, &MixerClient::soloMasterChanged);
        QVERIFY(client.muteMaster() && client.soloMaster());
        client.set(QStringLiteral("/master/mute"), 0);
        QVERIFY(!client.muteMaster() && client.soloMaster()); // at once
        QCOMPARE(mute.count(), 1);
        QCOMPARE(solo.count(), 0);
        QTRY_VERIFY(!other.muteMaster());
        other.set(QStringLiteral("/master/solo"), 0);
        QTRY_VERIFY(!client.soloMaster());
        QCOMPARE(mute.count(), 1);
        QCOMPARE(solo.count(), 1);
        MixerClient late(rig.path);
        CONNECT(late);
        QVERIFY(!late.muteMaster() && !late.soloMaster());
    }

    void soloCount()
    {
        Rig rig;
        MixerClient client(rig.path), other(rig.path);
        CONNECT(client);
        CONNECT(other);
        QSignalSpy changed(&client, &MixerClient::soloCountChanged);
        QCOMPARE(client.soloCount(), 0);
        client.clearSolos();
        QCOMPARE(changed.count(), 0);
        client.set(QStringLiteral("/input/3/solo"), 1);
        QCOMPARE(client.soloCount(), 1);
        QCOMPARE(client.muteCount(), 0);
        QSignalSpy muted(&client, &MixerClient::muteCountChanged);
        client.set(QStringLiteral("/input/3/mute"), 1);
        QCOMPARE(client.muteCount(), 1);
        QCOMPARE(muted.count(), 1);
        QTRY_COMPARE(other.muteCount(), 1);
        QCOMPARE(changed.count(), 1);
        client.set(QStringLiteral("/playback/5/link"), 1);
        client.set(QStringLiteral("/playback/5/solo"), 1); // and its partner
        QCOMPARE(client.soloCount(), 3);
        QTRY_COMPARE(other.soloCount(), 3);
        other.clearSolos();
        QCOMPARE(other.soloCount(), 0);
        QTRY_COMPARE(client.soloCount(), 0);
        QVERIFY(role(client.inputs(), 2, StripModel::MutedRole).toBool());
        QCOMPARE(rig.value(QStringLiteral("/input/3/solo")), 0.0);
        QCOMPARE(rig.value(QStringLiteral("/playback/6/solo")), 0.0);
    }

    void metersOnlyWhileWanted()
    {
        Rig rig;
        double time = 0;
        rig.card.setClock([&] { return time += 0.01; });
        MixerClient client(rig.path);
        CONNECT(client);
        QSignalSpy updated(client.meters(), &MeterStore::updated);
        QTest::qWait(60);
        QCOMPARE(updated.count(), 0);
        QVERIFY(!client.metersWanted());
        client.setMetersWanted(true);
        QTRY_VERIFY(updated.count() > 3);
        bool some = false;
        for (int i = 0; i < 78; ++i)
            some |= client.meters()->peak(i) > 0 && client.meters()->rms(i) > 0;
        QVERIFY(some);
        // Lost meters do not freeze on the screen.
        rig.card.setPresent(false);
        QTRY_VERIFY(!client.cardPresent());
        QCOMPARE(client.meters()->peak(26), 0.0f);
        rig.card.setPresent(true);

        rig.stop();
        QTRY_VERIFY(!client.connected());
        for (int i = 0; i < 78; ++i)
            QVERIFY(client.meters()->peak(i) == 0 && !client.meters()->over(i));
        rig.start();
        CONNECT(client);
        updated.clear();
        QTRY_VERIFY(updated.count() > 3);
        client.setMetersWanted(false);
        QTest::qWait(60);
        updated.clear();
        QTest::qWait(60);
        QCOMPARE(updated.count(), 0);
    }

    void overStaysUntilCleared()
    {
        Script script;
        MixerClient client(script.path);
        CONNECT(client);
        const MeterStore &meters = *client.meters();
        QSignalSpy updated(&meters, &MeterStore::updated);
        QSignalSpy anyOver(&meters, &MeterStore::anyOverChanged);
        std::vector<float> peak(78), rms(78);
        std::vector<uint8_t> over(78);
        const auto send = [&] {
            script.socket->write(encodeFrame(FrameType::Meters, encodeMeters(peak, rms, over)));
        };
        peak[2] = 1.0f;
        rms[2] = 0.5f;
        over[2] = 1;
        send();
        QTRY_COMPARE(updated.count(), 1);
        QCOMPARE(meters.peak(2), 1.0f);
        QCOMPARE(meters.rms(2), 0.5f);
        QVERIFY(meters.over(2) && !meters.over(1));
        over[2] = 0;
        peak[2] = 0.25f;
        send();
        QTRY_COMPARE(updated.count(), 2);
        QCOMPARE(meters.peak(2), 0.25f);
        QVERIFY(meters.over(2) && meters.anyOver());
        QCOMPARE(anyOver.count(), 1);
        client.meters()->clearOvers();
        QVERIFY(!meters.over(2) && !meters.anyOver());
        QCOMPARE(anyOver.count(), 2);
        for (int i : { -1, 78, 1000 })
            QVERIFY(meters.peak(i) == 0 && meters.rms(i) == 0 && !meters.over(i));
        // Of another layout.
        peak.resize(10);
        rms.resize(10);
        over.resize(10);
        updated.clear();
        send();
        script.change(client, {}, 0);
        QCOMPARE(updated.count(), 0);
        QCOMPARE(meters.peak(2), 0.25f);
    }
};

QTEST_GUILESS_MAIN(TestClient)
#include "tst_client.moc"
