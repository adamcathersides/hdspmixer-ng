// SPDX-License-Identifier: GPL-2.0-or-later
#include "card/sim_card.h"
#include "client/mixer_client.h"
#include "client/snapshot_model.h"
#include "core/gain.h"
#include "fake_mappings.h"
#include "ipc/frame.h"
#include "service/engine.h"
#include "service/server.h"
#include "service/store.h"

#include <QElapsedTimer>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QRandomGenerator>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include <algorithm>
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
const QString kLevel3 = QStringLiteral("/input/3/send/1/level");
const QString kTalkback = QStringLiteral("/talkback/on");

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

QVariant snapshot(MixerClient &client, int slot, SnapshotModel::Role role)
{
    return client.snapshots()->data(client.snapshots()->index(slot), role);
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
                 mixer.layout(), {}, mixer.all(), {}, g, mixer.roles() };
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
        QCOMPARE(in->roleNames().size(), 19);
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
        client.undo();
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
        client.undo();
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
        client.endEdit(kLevel1);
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
        QTest::newRow("from before MIDI") << 3 << "The running mixer service is older";
        QTest::newRow("newer") << kProtocolVersion + 1 << "The running mixer service is newer";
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

    // --- MIDI

    void learnsAndTellsWhat()
    {
        Rig rig;
        FakeMappings midi(*rig.engine);
        midi.connected = { { 1, "Box", true, true } };
        rig.server->setMidi(midi);
        rig.engine->set(id(kLevel1), 0.5, 0);
        QTRY_VERIFY(rig.card.writeCount() > 0);
        const int writes = rig.card.writeCount();
        MixerClient client(rig.path);
        CONNECT(client);
        const MidiModel &model = *client.midi();
        client.renamePair(kOutput, 0, "Main");
        client.rename(kInput, 0, "Vox");
        client.learn("/input/99/mute");
        client.learn("nonsense");
        client.learn(kLevel1);
        QTRY_COMPARE(model.learnState(), QString("learning"));
        QVERIFY(!model.learnOneWay());
        emit midi.turnedOneWay(midi.learning->second, midi.learning->first);
        QTRY_VERIFY(model.learnOneWay());
        QCOMPARE(model.learnPath(), kLevel1);
        QCOMPARE(model.learnTarget(), QString("Vox, mix to Main"));
        QVERIFY(!model.learnOneWay());
        QCOMPARE(model.learnShape(), QString("level"));
        midi.move({ "Box", SourceType::Cc, 0, 7 });
        QTRY_COMPARE(model.learnState(), QString("learned"));
        QCOMPARE(model.learnedSource(), QString("CC 7"));
        QCOMPARE(model.learnedDevice(), QString("Box"));
        QCOMPARE(model.learnedAlso(), QStringList());
        QCOMPARE(model.learnPosition(), levelToPos(0.5));
        QVERIFY(model.learnedWaits());
        QCOMPARE(rig.card.writeCount(), writes);
        // It is there.
        rig.engine->set(id(kLevel1), 0.6, kMidiOrigin);
        QTRY_VERIFY(!model.learnedWaits());

        // The same knob for something else, and then for nothing but that
        client.learn("/snapshot/2/recall");
        client.learn("/undo"); // instead
        QTRY_COMPARE(model.learnPath(), QString("/undo"));
        midi.move({ "Box", SourceType::Cc, 0, 7 });
        QTRY_COMPARE(model.learnState(), QString("learned"));
        QCOMPARE(model.learnedAlso(), QStringList{ "Vox, mix to Main" });
        QVERIFY(!model.learnedWaits());
        client.keepOnlyMapping(model.learnedId());
        QTRY_COMPARE(model.count(), 1);
        QCOMPARE(model.learnedAlso(), QStringList());
        QCOMPARE(model.data(model.index(0), MidiModel::TargetRole).toString(), QString("Undo"));
        client.removeMapping(model.learnedId());
        QTRY_COMPARE(model.learnedSource(), QString());
    }

    void learningEndsWithTheConnectionAndTheLayout()
    {
        Rig rig;
        auto midi = std::make_unique<FakeMappings>(*rig.engine);
        rig.server->setMidi(*midi);
        MixerClient client(rig.path), other(rig.path);
        CONNECT(client);
        CONNECT(other);
        const auto state = [&] { return client.midi()->learnState(); };
        client.learn(kMute1);
        QTRY_COMPARE(state(), QString("learning"));
        other.learn(kMute1);
        QTRY_COMPARE(other.midi()->learnState(), QString("busy"));
        rig.card.setSpeed(Speed::Double);
        QTRY_COMPARE(state(), QString());
        QVERIFY(!midi->learning);
        QTRY_COMPARE(client.sampleSpeed(), QString("double"));
        client.learn(kMute1);
        QTRY_COMPARE(state(), QString("learning"));
        client.cancelLearn();
        QTRY_COMPARE(state(), QString());
        QVERIFY(!midi->learning);
        client.learn(kMute1);
        QTRY_COMPARE(state(), QString("learning"));
        rig.server.reset();
        QTRY_COMPARE(state(), QString());
        client.learn(kMute1);
        client.cancelLearn();
        midi.reset();
        rig.stop();
    }

    void showsMappings()
    {
        Rig rig;
        FakeMappings midi(*rig.engine);
        midi.now.mappings = {
            { 1, { "Keys", SourceType::Note, 9, 60 }, "/talkback/on" },
            { 2, { "Box", SourceType::Cc14, 0, 7 }, "/playback/adat2.8/send/adat2.7/pan" },
            { 5, { "Box", SourceType::PitchBend, 0, 0 }, "/input/other.9/mute" },
        };
        midi.connected = { { 1, "Box", true, true } };
        rig.server->setMidi(midi);
        MixerClient client(rig.path);
        CONNECT(client);
        const MidiModel &model = *client.midi();
        const auto column = [&](MidiModel::Role role) {
            QStringList all;
            for (int row = 0; row < model.count(); ++row)
                all += model.data(model.index(row), role).toString();
            return all;
        };
        using List = QStringList;
        QCOMPARE(column(MidiModel::MappingIdRole), (List{ "2", "5", "1" }));
        QCOMPARE(column(MidiModel::FirstRole), (List{ "true", "false", "true" }));
        QCOMPARE(column(MidiModel::PresentRole), (List{ "true", "true", "false" }));
        QCOMPARE(column(MidiModel::SourceRole),
                 (List{ "CC 7 and 39, channel 1", "Pitch bend, channel 1", "Note 60, channel 10" }));
        QCOMPARE(column(MidiModel::ShapeRole), (List{ "pan", "switch", "hold" }));
        const List targets{ "Pan of Playback ADAT2 8, mix to ADAT2 7+8", "/input/other.9/mute", "Talk" };
        QCOMPARE(column(MidiModel::TargetRole), targets);
        rig.card.setSpeed(Speed::Double); // where a port has four channels
        QTRY_COMPARE(client.sampleSpeed(), QString("double"));
        QCOMPARE(column(MidiModel::PathRole), (List{ "", "", "/talkback/on" }));
        QCOMPARE(column(MidiModel::TargetRole), targets);

        // An edit shows at once, and two in a row are both kept. Rows stay.
        QSignalSpy removed(&model, &QAbstractItemModel::rowsRemoved);
        QSignalSpy reset(&model, &QAbstractItemModel::modelReset);
        client.editMapping(2, "pickup", "jump");
        client.editMapping(2, "button", "follow");
        client.editMapping(2, "pickup", "nonsense");
        client.editMapping(2, "device", "Other");
        QCOMPARE(column(MidiModel::PickupRole).first(), QString("jump"));
        QTRY_VERIFY(midi.now.mappings[1].options.button == ButtonMode::Follow);
        QVERIFY(midi.now.mappings[1].options.pickup == Pickup::Jump);
        QCOMPARE(midi.now.mappings[1].source.device, QString("Box"));
        client.setMidiFeedback("Box", false);
        QTRY_VERIFY(!client.midi()->devices().first().toMap()["feedback"].toBool());
        QCOMPARE(removed.count(), 0);
        client.removeMapping(5);
        QTRY_COMPARE(column(MidiModel::MappingIdRole), (List{ "2", "1" }));
        QCOMPARE(removed.count(), 1);
        QCOMPARE(reset.count(), 0);
        QCOMPARE(client.midi()->mappingsOf(kTalkback).size(), 1);
    }

    void aKnobThatWaits()
    {
        Rig rig;
        FakeMappings midi(*rig.engine);
        rig.server->setMidi(midi);
        MixerClient client(rig.path);
        CONNECT(client);
        client.set(kLevel1, 0.5);
        QTRY_COMPARE(rig.value(kLevel1), 0.5);
        const MidiModel &model = *client.midi();
        emit midi.waiting(id(kLevel1), 0.25);
        QTRY_COMPARE(model.waitingPath(), kLevel1);
        QCOMPARE(model.waitingPosition(), 0.25);
        QCOMPARE(model.waitingFor(), levelToPos(0.5));
        client.set(kLevel1, 0.6); // no longer true
        QCOMPARE(model.waitingPath(), QString());
        emit midi.waiting(id(kLevel1), 0.3);
        QTRY_COMPARE(model.waitingPath(), kLevel1);
        QTRY_COMPARE_WITH_TIMEOUT(model.waitingPath(), QString(), 3000);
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
        client.beginEdit(kLevel1); // 1
        client.set(kLevel1, 0.5);  // 2
        script.change(client, { { kLevel1, 0.6 }, { kLevel5, 0.6 } }, 2);
        script.change(client, { { kLevel1, 0.7 } }, 2);
        QCOMPARE(level(client, 0), 0.5);
        QCOMPARE(level(client, 4), 0.6);
        QSignalSpy changed(client.inputs(), &StripModel::dataChanged);
        client.endEdit(kLevel1); // they came after our edit
        QCOMPARE(level(client, 0), 0.7);
        QCOMPARE(changed.count(), 1);

        client.beginEdit(kLevel1); // 3
        script.change(client, { { kLevel1, 0.9 } }, 2);
        client.set(kLevel1, 0.2); // 4, after it
        client.endEdit(kLevel1);
        QCOMPARE(level(client, 0), 0.2);
        QTRY_COMPARE(script.received.size(), 4);

        // Pressing is no edit: what others did before it counts.
        client.beginEdit(kLevel1); // 5
        script.change(client, { { kLevel1, 0.25 } }, 4);
        QCOMPARE(level(client, 0), 0.2);
        client.endEdit(kLevel1);
        QCOMPARE(level(client, 0), 0.25);

        // It arrived later, but the service had not seen our edit yet.
        client.beginEdit(kLevel1); // 6
        client.set(kLevel1, 0.3);  // 7
        script.change(client, { { kLevel1, 0.9 } }, 6);
        client.endEdit(kLevel1);
        QCOMPARE(level(client, 0), 0.3);

        // A whole state is held back too.
        client.beginEdit(kLevel1); // 8
        script.mixer.set(id(kLevel1), 1.5);
        script.deliver(client, script.state(), 7);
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
        const QString kinds[] = { "fader", "mute", "solo" };
        const QString roles[] = { "none", "main", "speakerB", "phones2" };
        const QString switches[] = { "/master/dim", "/master/mono", "/master/speakerB" };
        QVariant saved[2]; // by each client
        // The two rates' output levels differ, so one can tell whether an edit has
        // landed at the other rate. Only an edit sets them to these, except that they can
        // come along on a first visit, and that a dimmed output which loses its role gets
        // a lower one, of origin 0. From there on nobody can tell.
        int strays = 0;
        bool cameAlong = false;
        const auto isStray = [&](const Change &change) {
            return change.id.kind == Kind::OutputLevel && change.value != 1.0
                && (change.value == 0.1) != (rig.engine->speed() == Speed::Double);
        };
        connect(rig.engine.get(), &Engine::reset, this, [&] {
            const std::vector<Change> all = rig.engine->mixer().all();
            cameAlong |= std::any_of(all.begin(), all.end(), isStray);
        });
        connect(rig.engine.get(), &Engine::changed, this, [&](const std::vector<Change> &changes, int origin) {
            cameAlong |= origin == 0 && std::any_of(changes.begin(), changes.end(), isStray);
            if (!cameAlong)
                strays += int(std::count_if(changes.begin(), changes.end(), isStray));
        });
        int speedChanges = 0;
        connect(&rig.card, &CardBackend::speedChanged, this, [&] { ++speedChanges; });
        for (int i = 0; i < 1500; ++i) {
            MixerClient &client = random.bounded(2) ? a : b;
            const int ch = random.bounded(2); // one pair, to have many conflicts
            const double value = random.bounded(5) / 4.0;
            const int control = random.bounded(8);
            const QString path = QString(controls[control]).arg(ch + 1);
            const int action = random.bounded(58);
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
                emit rig.engine->reset(); // the state once more, as after gains that were read late
            else if (action == 39) // with edits of both under way, or not sent yet
                rig.card.setSpeed(random.bounded(2) ? Speed::Single : Speed::Double);
            else if (action >= 40 && action < 42)
                saved[&client == &b] = client.savedSend(kInput, ch, 0);
            else if (action >= 42 && action < 46)
                client.restoreSend(saved[&client == &b]);
            else if (action == 46)
                client.undo();
            else if (action == 47)
                client.redo();
            else if (action == 48)
                client.setGroupMember(kinds[random.bounded(3)], random.bounded(2), kInput,
                                      random.bounded(4), random.bounded(2));
            else if (action == 49)
                client.set(QString("/group/%1/1").arg(kinds[random.bounded(3)]),
                           random.bounded(2));
            else if (action == 50)
                client.storeSnapshot(random.bounded(2));
            else if (action == 51)
                client.recallSnapshot(random.bounded(2));
            else if (action == 52)
                client.setRole(random.bounded(3), roles[random.bounded(4)]);
            else if (action == 53)
                client.setTalkInput(random.bounded(3) - 1);
            else if (action == 54)
                client.set(kTalkback, random.bounded(2));
            else if (action == 55)
                client.set(switches[random.bounded(3)], random.bounded(2));
            else if (action >= 56) // others of the groups
                client.set(QString(controls[random.bounded(4)]).arg(3 + random.bounded(2)), value);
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
        for (MixerClient *client : { &a, &b }) {
            QCOMPARE(client->canUndo(), rig.engine->canUndo());
            QCOMPARE(client->canRedo(), rig.engine->canRedo());
            QVERIFY(client->mixer().roles() == rig.engine->mixer().roles());
            QCOMPARE(client->mainPair(), rig.engine->mixer().roles().main);
            for (int slot = 0; slot < 2; ++slot)
                QCOMPARE(snapshot(*client, slot, SnapshotModel::FilledRole).toBool(),
                         rig.engine->snapshots()[size_t(slot)].filled);
            for (int ch = 0; ch < 4; ++ch) {
                int mask = 0;
                for (int group = 0; group < kGroups; ++group)
                    if (rig.engine->groups().members[0][size_t(group)].contains({ Row::Input, ch }))
                        mask |= 1 << group;
                QCOMPARE(role(client->inputs(), ch, StripModel::FaderGroupsRole).toInt(), mask);
            }
        }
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

    // --- Control room

    void monitorSwitches()
    {
        Rig rig;
        MixerClient client(rig.path), other(rig.path);
        CONNECT(client);
        CONNECT(other);
        QVERIFY(!client.dim() && !client.mono() && !client.speakerB() && !client.talkback());
        QCOMPARE(client.dimLevel(), 0.1);
        QCOMPARE(client.talkbackLevel(), 1.0);
        QSignalSpy dim(&client, &MixerClient::dimChanged);
        QSignalSpy mono(&client, &MixerClient::monoChanged);
        QSignalSpy speakerB(&client, &MixerClient::speakerBChanged);
        QSignalSpy talkback(&client, &MixerClient::talkbackChanged);
        QSignalSpy dimLevel(&client, &MixerClient::dimLevelChanged);
        QSignalSpy talkbackLevel(&client, &MixerClient::talkbackLevelChanged);
        QSignalSpy groupSwitches(&client, &MixerClient::groupSwitchesChanged);
        client.set("/master/dim", 1);
        QVERIFY(client.dim()); // at once
        QCOMPARE(dim.count(), 1);
        client.set("/master/dim", 1);
        client.set("/master/mono", 1);
        client.set("/master/speakerB", 1);
        client.set("/master/dimLevel", 0.25);
        client.set(kTalkback, 1);
        client.set("/talkback/level", 0.5);
        QVERIFY(client.mono() && client.speakerB() && client.talkback());
        QCOMPARE(client.dimLevel(), 0.25);
        QCOMPARE(client.talkbackLevel(), 0.5);
        QList<bool> switches{ true, true, true, true, false, false, false, false, true, true, true, true };
        QCOMPARE(client.groupSwitches(), switches);
        client.set("/group/mute/2", 1);
        switches[5] = true;
        QCOMPARE(client.groupSwitches(), switches);
        QTRY_COMPARE(other.groupSwitches(), switches);
        QVERIFY(other.dim() && other.mono() && other.speakerB() && other.talkback());
        QCOMPARE(other.dimLevel(), 0.25);
        QCOMPARE(other.talkbackLevel(), 0.5);
        client.set(kLevel1, 0.5); // about something else
        QTRY_COMPARE(level(other, 0), 0.5);
        for (const QSignalSpy *spy : { &dim, &mono, &speakerB, &talkback, &dimLevel, &talkbackLevel,
                                       &groupSwitches })
            QCOMPARE(spy->count(), 1);
        MixerClient late(rig.path);
        CONNECT(late);
        QVERIFY(late.dim() && late.talkback());
        QCOMPARE(late.groupSwitches(), switches);
    }

    void roles()
    {
        Rig rig;
        MixerClient client(rig.path), other(rig.path);
        QCOMPARE(client.phonesPairs(), QList<int>({ -1, -1, -1, -1 }));
        client.setRole(0, "main"); // not connected
        CONNECT(client);
        CONNECT(other);
        QCOMPARE(client.mainPair(), -1);
        QCOMPARE(client.speakerBPair(), -1);
        QCOMPARE(client.talkInput(), -1);
        QSignalSpy changed(&client, &MixerClient::rolesChanged);
        QSignalSpy strips(client.outputs(), &StripModel::dataChanged);
        client.setRole(1, "main");
        QCOMPARE(client.mainPair(), -1); // the service decides
        QTRY_COMPARE(client.mainPair(), 1);
        QCOMPARE(changed.count(), 1);
        QCOMPARE(strips.count(), 1); // both strips at once
        QCOMPARE(strips[0][2].value<QList<int>>(), QList<int>{ StripModel::UsedAsRole });
        client.setRole(2, "speakerB");
        client.setRole(12, "phones3");
        client.setTalkInput(25);
        QTRY_COMPARE(other.talkInput(), 25);
        QCOMPARE(other.mainPair(), 1);
        QCOMPARE(other.speakerBPair(), 2);
        QCOMPARE(other.phonesPairs(), QList<int>({ -1, -1, 12, -1 }));
        const auto usedAs = [&](StripModel *model, int ch) {
            return role(model, ch, StripModel::UsedAsRole).toString();
        };
        QCOMPARE(other.outputs()->roleNames().value(StripModel::UsedAsRole), QByteArray("role"));
        QCOMPARE(usedAs(other.outputs(), 0), QString());
        QCOMPARE(usedAs(other.outputs(), 2), QString("main"));
        QCOMPARE(usedAs(other.outputs(), 3), QString("main"));
        QCOMPARE(usedAs(other.outputs(), 4), QString("speakerB"));
        QCOMPARE(usedAs(other.outputs(), 25), QString("phones3"));
        QCOMPARE(usedAs(other.inputs(), 25), QString("talk"));
        QCOMPARE(usedAs(other.inputs(), 24), QString());
        QCOMPARE(usedAs(other.playbacks(), 25), QString());

        MixerClient late(rig.path); // from the state
        CONNECT(late);
        QCOMPARE(late.mainPair(), 1);
        QCOMPARE(usedAs(late.outputs(), 2), QString("main"));

        client.setRole(1, "none");
        client.setTalkInput(-1);
        QTRY_COMPARE(other.talkInput(), -1);
        QCOMPARE(other.mainPair(), -1);
        QCOMPARE(usedAs(other.outputs(), 2), QString());
        // Nonsense is not even sent.
        client.setRole(13, "main");
        client.setRole(-1, "main");
        client.setRole(0, "talk");
        client.setTalkInput(26);
        client.setTalkInput(-2);
        QTest::qWait(30);
        QCOMPARE(client.lastError(), QString());
        QCOMPARE(client.mainPair(), -1);

        // They go to where the channels are at another rate.
        client.setRole(12, "main");
        QTRY_COMPARE(client.mainPair(), 12);
        rig.card.setSpeed(Speed::Double);
        QTRY_COMPARE(client.outputs()->rowCount(), 14);
        QCOMPARE(client.mainPair(), rig.engine->mixer().roles().main);
        QCOMPARE(usedAs(client.outputs(), 13), QString("main"));
    }

    // Changed by a state, without any event of its own
    void stateChangesTheControlRoom()
    {
        Script script;
        script.mixer.setRoles({ .main = 0, .speakerB = 1 });
        script.mixer.set({ Kind::Dim }, 1);
        MixerClient client(script.path);
        CONNECT(client);
        QVERIFY(client.dim());
        QCOMPARE(client.speakerBPair(), 1);
        script.mixer.setRoles({ .main = 0 });
        script.mixer.set({ Kind::Dim }, 0);
        State state = script.state();
        state.groups.members[0][3] = { { Row::Input, 1 } };
        state.history = { true, true };
        state.snapshots.entries[2] = { "Mix", true };
        state.snapshots.active = 2;
        script.deliver(client, state, 0);
        QVERIFY(!client.dim());
        QCOMPARE(client.speakerBPair(), -1);
        QCOMPARE(role(client.outputs(), 2, StripModel::UsedAsRole).toString(), QString());
        QCOMPARE(role(client.inputs(), 1, StripModel::FaderGroupsRole).toInt(), 8);
        QVERIFY(client.canUndo() && client.canRedo());
        QCOMPARE(snapshot(client, 2, SnapshotModel::NameRole).toString(), QString("Mix"));
        QVERIFY(snapshot(client, 2, SnapshotModel::ActiveRole).toBool());
    }

    // --- Talkback

    void lostConnectionEndsTalkback()
    {
        Rig rig;
        MixerClient client(rig.path);
        CONNECT(client);
        client.set(kTalkback, 1);
        QTRY_COMPARE(rig.value(kTalkback), 1.0);
        QSignalSpy talkback(&client, &MixerClient::talkbackChanged);
        rig.stop();
        QTRY_VERIFY(!client.connected());
        QVERIFY(!client.talkback());
        QCOMPARE(talkback.count(), 1);
        client.set(kTalkback, 1); // nobody hears that
        QVERIFY(!client.talkback());
        rig.start();
        QSignalSpy changed(rig.engine.get(), &Engine::changed);
        QTRY_VERIFY_WITH_TIMEOUT(client.connected(), 3000);
        QTest::qWait(50);
        QVERIFY(!client.talkback());
        QCOMPARE(rig.value(kTalkback), 0.0);
        QCOMPARE(changed.count(), 0);
        client.set(kTalkback, 1); // pressed again
        QTRY_COMPARE(rig.value(kTalkback), 1.0);
    }

    void serviceEndsTalkback()
    {
        Script script;
        MixerClient client(script.path);
        CONNECT(client);
        client.beginEdit(kTalkback); // holding the button does not hold the value
        client.set(kTalkback, 1);    // 1
        QTRY_COMPARE(script.received.size(), 1);
        script.change(client, { { kTalkback, 0 } }, 0); // from before
        QVERIFY(client.talkback());
        script.change(client, { { kTalkback, 0 } }, 1);
        QVERIFY(!client.talkback());
        script.deliver(client, script.state(), 1);
        QTest::qWait(20);
        QCOMPARE(script.received.size(), 1); // not sent again
        client.endEdit(kTalkback);
        client.set(kTalkback, 0);
        client.set(kTalkback, 1); // a new press
        QVERIFY(client.talkback());
        QTRY_COMPARE(script.sets(), QStringList({ kTalkback + "=1", kTalkback + "=1" }));
    }

    // Letting go must reach the service whatever happens to the layout.
    void talkbackEndsAcrossLayouts()
    {
        Script script;
        MixerClient client(script.path);
        CONNECT(client);
        client.set(kTalkback, 1); // 1
        QTRY_COMPARE(script.received.size(), 1);
        script.changeSpeed(Speed::Double);
        script.mixer.set({ Kind::Talkback }, 1);
        script.send(script.state(), 1);
        QVERIFY(script.socket->waitForBytesWritten());
        // Not sent yet when the state arrives, which happens in the same pass or before
        client.set(kTalkback, 0); // 2
        QTRY_COMPARE(client.inputs()->rowCount(), 14);
        QVERIFY(!client.talkback());
        QTRY_COMPARE(script.sets(), QStringList({ kTalkback + "=1", kTalkback + "=0" }));

        client.set(kTalkback, 1);
        QTRY_COMPARE(script.received.size(), 3);
        // A rate without any strips
        State none = script.state();
        none.card.speed = Speed::Quad;
        none.layout = {};
        none.values = Mixer(Layout{}).all();
        for (Change &value : none.values)
            if (value.id.kind == Kind::Talkback)
                value.value = 1;
        none.g = ++script.g;
        script.deliver(client, none, 3);
        QCOMPARE(client.inputs()->rowCount(), 0);
        QVERIFY(client.talkback());
        client.set(kTalkback, 0);
        QVERIFY(!client.talkback());
        QTRY_COMPARE(script.sets().last(), kTalkback + "=0");
        QCOMPARE(script.received.size(), 4);
    }

    // --- Gestures, groups and undo

    void editNumbers()
    {
        Script script;
        MixerClient client(script.path);
        CONNECT(client);
        const auto edits = [&] {
            QList<qint64> out;
            for (const Script::Received &r : script.received)
                out += r.numbers.e;
            script.received.clear();
            return out;
        };
        client.beginEdit(kLevel1);
        QTRY_COMPARE(script.received.size(), 1); // without a move
        const auto *hold = std::get_if<Hold>(&script.received[0].request);
        QVERIFY(hold && hold->id == id(kLevel1));
        QCOMPARE(hold->value, 0.0);
        const qint64 first = edits()[0];
        QVERIFY(first > 0);
        client.beginEdit(kLevel5); // a second finger
        client.set(kLevel1, 0.5);
        client.set(kLevel5, 0.5);
        client.set(kMute1, 1); // by a click
        client.setCell(kInput, 0, 0, 0.25);
        QTRY_COMPARE(script.received.size(), 5);
        const qint64 second = script.received[0].numbers.e;
        QVERIFY(second != 0 && second != first);
        QCOMPARE(edits(), QList<qint64>({ second, first, second, 0, first }));
        client.endEdit(kLevel5);
        client.endEdit(kLevel1);
        client.set(kLevel1, 0.75);
        QTRY_COMPARE(script.received.size(), 1);
        QCOMPARE(edits(), QList<qint64>{ 0 });

        // Pressed twice before anything is sent: two gestures, two requests
        client.beginEdit(kLevel1);
        client.set(kLevel1, 0.1);
        client.endEdit(kLevel1);
        client.beginEdit(kLevel1);
        client.set(kLevel1, 0.2);
        client.endEdit(kLevel1);
        QTRY_COMPARE(script.received.size(), 4);
        QCOMPARE(script.sets(), QStringList({ kLevel1 + "=0.1", kLevel1 + "=0.2" }));
        const QList<qint64> two = edits();
        QVERIFY(two[0] > second && two[2] > two[0]);
        QCOMPARE(two, QList<qint64>({ two[0], two[0], two[2], two[2] }));

        // Several at once are one edit.
        client.set("/input/1/solo", 1);
        client.set("/playback/4/solo", 1);
        QTRY_COMPARE(script.received.size(), 2);
        edits();
        client.clearSolos();
        QTRY_COMPARE(script.received.size(), 2);
        const QList<qint64> solos = edits();
        QVERIFY(solos[0] > two[2]);
        QCOMPARE(solos[1], solos[0]);

        // A pan has a gesture, too, but no group: nothing to tell before it moves.
        client.beginEdit(kPan1);
        QTest::qWait(20);
        QCOMPARE(script.received.size(), 0);
        client.set(kPan1, 0.5);
        QTRY_COMPARE(script.received.size(), 1);
        const qint64 pan = edits()[0];
        QVERIFY(pan > solos[0]);

        // Not used again after a lost connection
        script.socket->abort();
        QTRY_VERIFY(!client.connected());
        CONNECT(client);
        client.beginEdit(kLevel1);
        QTRY_COMPARE(script.received.size(), 1);
        QCOMPARE(script.received[0].numbers.n, 1);
        QVERIFY(edits()[0] > pan);
    }

    void routedElsewhere()
    {
        Rig rig;
        MixerClient client(rig.path);
        CONNECT(client);
        const auto routed = [&](StripModel *model, int ch) {
            return role(model, ch, StripModel::RoutedToRole).value<QList<int>>();
        };
        client.setSelectedPair(5);
        for (int pair = 1; pair <= 13; ++pair)
            client.set(QStringLiteral("/playback/3/send/%1/level").arg(pair), 0);
        QCOMPARE(routed(client.playbacks(), 2), QList<int>());
        QSignalSpy changed(client.playbacks(), &StripModel::dataChanged);
        client.set("/playback/3/send/1/level", 1);
        QCOMPARE(routed(client.playbacks(), 2), QList<int>{ 0 });
        QCOMPARE(changed.count(), 1);
        QCOMPARE(changed[0][0].toModelIndex().row(), 2);
        QCOMPARE(changed[0][2].value<QList<int>>(), QList<int>{ StripModel::RoutedToRole });
        client.set("/playback/3/send/1/level", 0.5); // still the same outputs
        QCOMPARE(changed.count(), 1);
        client.set("/playback/3/send/3/level", 0.5);
        QCOMPARE(routed(client.playbacks(), 2), QList<int>({ 0, 2 }));

        // Not while this mix has it too, however low
        client.set("/playback/3/send/6/level", 0.01);
        QCOMPARE(routed(client.playbacks(), 2), QList<int>());
        client.set("/playback/3/send/6/level", 0);
        QCOMPARE(routed(client.playbacks(), 2), QList<int>({ 0, 2 }));
        client.setSelectedPair(0);
        QCOMPARE(routed(client.playbacks(), 2), QList<int>());
        client.setSelectedPair(5);

        // Speaker B plays Main's sends, not its own.
        client.setRole(2, "speakerB");
        client.setRole(4, "main");
        QTRY_COMPARE(routed(client.playbacks(), 2), QList<int>{ 0 });
        client.setRole(4, "none");
        QTRY_COMPARE(routed(client.playbacks(), 2), QList<int>({ 0, 2 }));

        for (int ch = 0; ch < client.outputs()->rowCount(); ++ch)
            QCOMPARE(routed(client.outputs(), ch), QList<int>());
        QCOMPARE(client.inputs()->roleNames().value(StripModel::RoutedToRole), QByteArray("routedTo"));
    }

    void perStrip()
    {
        Rig rig;
        for (int pair = 0; pair < 13; ++pair)
            for (int ch : { 2, 3, 6 })
                rig.engine->set({ Kind::SendLevel, Row::Playback, ch, pair }, 0.0, 0);
        rig.engine->set({ Kind::SendLevel, Row::Playback, 2, 0 }, 0.5, 0);
        rig.engine->set({ Kind::SendLevel, Row::Playback, 6, 4 }, 0.5, 0);
        rig.engine->set({ Kind::SendLevel, Row::Playback, 6, 9 }, 0.5, 0);
        MixerClient client(rig.path);
        CONNECT(client);
        StripModel *const strips = client.playbacks();
        const auto pair = [&](int ch) { return role(strips, ch, StripModel::PairRole).toInt(); };
        const auto shown = [&](int ch) { return role(strips, ch, StripModel::LevelRole).toDouble(); };
        client.setSelectedPair(7);
        QCOMPARE(pair(2), 7);
        const std::vector<Change> before = rig.engine->mixer().all();
        QSignalSpy switched(&client, &MixerClient::perStripChanged);
        client.setPerStrip(true);
        client.setPerStrip(true);
        QCOMPARE(switched.count(), 1);
        QCOMPARE(pair(2), 0); // where it plays
        QCOMPARE(shown(2), 0.5);
        QCOMPARE(pair(3), 1); // nowhere: its own
        QCOMPARE(pair(6), 4); // the first of two
        QCOMPARE(client.stripOutputs(), QStringList()); // nobody chose them
        client.setSelectedPair(8); // is of no concern to them
        QCOMPARE(pair(2), 0);

        // It stays when it is pulled down.
        client.set("/playback/3/send/1/level", 0);
        QCOMPARE(pair(2), 0);

        QSignalSpy chosen(&client, &MixerClient::stripOutputsChanged);
        client.showPair(kPlayback, 2, 5);
        QCOMPARE(pair(2), 5);
        QCOMPARE(pair(3), 1);
        QCOMPARE(client.selectedPair(), 8);
        QCOMPARE(chosen.count(), 1);
        QCOMPARE(client.stripOutputs().size(), 1);
        client.showPair(kPlayback, 2, 13);
        client.showPair(kPlayback, 2, -1);
        client.showPair(kPlayback, 26, 0);
        client.showPair(kPlayback, -1, 0);
        client.showPair(kOutput, 0, 3);
        QCOMPARE(chosen.count(), 1);
        client.set("/playback/3/send/1/level", 0.5);
        QTest::qWait(30);
        for (const Change &was : before) // no sound is another one
            QCOMPARE(rig.engine->mixer().get(was.id), std::optional(was.value));

        // Linked strips show the same, and get back what they had.
        client.set("/playback/3/link", 1);
        QCOMPARE(pair(3), 5);
        client.set("/playback/3/link", 0);
        QCOMPARE(pair(3), 1);
        client.set("/playback/3/link", 1);
        client.showPair(kPlayback, 3, 6);
        QCOMPARE(pair(2), 6);
        client.set("/playback/3/link", 0);
        QCOMPARE(pair(3), 6);

        client.setPerStrip(false);
        QCOMPARE(pair(2), 8);
        client.showPair(kPlayback, 2, 3);
        QCOMPARE(client.selectedPair(), 3);
        client.setPerStrip(true);
        QCOMPARE(pair(2), 6);

        // Another window that is told the same, before it knows the card
        MixerClient next(rig.path);
        next.setPerStrip(true);
        next.setStripOutputs(client.stripOutputs() + QStringList{ "", "=", "playback/adat1.1=nothing", "x=y=z" });
        CONNECT(next);
        QCOMPARE(role(next.playbacks(), 2, StripModel::PairRole).toInt(), 6);
        QCOMPARE(role(next.playbacks(), 3, StripModel::PairRole).toInt(), 6);
        QCOMPARE(role(next.playbacks(), 0, StripModel::PairRole).toInt(), 0);
    }

    // Speaker B plays Main's mix, so its own sends are silent.
    void perStripAvoidsSpeakerB()
    {
        Rig rig;
        for (int pair = 0; pair < 13; ++pair)
            for (int ch : { 2, 3, 4, 5, 8 })
                rig.engine->set({ Kind::SendLevel, Row::Playback, ch, pair }, 0.0, 0);
        rig.engine->set({ Kind::SendLevel, Row::Playback, 2, 1 }, 0.5, 0);
        rig.engine->set({ Kind::SendLevel, Row::Playback, 4, 1 }, 0.5, 0);
        rig.engine->set({ Kind::SendLevel, Row::Playback, 5, 1 }, 0.5, 0);
        rig.engine->set({ Kind::SendLevel, Row::Playback, 5, 6 }, 0.5, 0);
        MixerClient client(rig.path);
        CONNECT(client);
        const auto pair = [&](int ch) { return role(client.playbacks(), ch, StripModel::PairRole).toInt(); };
        client.setRole(1, "speakerB");
        QTRY_COMPARE(client.speakerBPair(), 1);
        client.setPerStrip(true);
        QCOMPARE(pair(2), 1); // without a Main it is an output like any other
        client.setPerStrip(false);
        client.setRole(3, "main");
        QTRY_COMPARE(client.mainPair(), 3);
        client.setPerStrip(true);
        QCOMPARE(pair(2), 3); // plays to Speaker B, which is its own
        QCOMPARE(pair(3), 3); // nowhere, and that is its own
        QCOMPARE(pair(4), 3); // plays to Speaker B only
        QCOMPARE(pair(5), 6); // to another as well
        QCOMPARE(pair(8), 4); // nowhere: its own
        client.showPair(kPlayback, 2, 1);
        QCOMPARE(pair(2), 1); // chosen is chosen
    }

    // An output that this speed lacks is chosen again when it is back.
    void hiddenPairs()
    {
        Rig rig;
        MixerClient client(rig.path);
        CONNECT(client);
        const std::vector<Change> before = rig.engine->mixer().all();
        QSignalSpy kept(&client, &MixerClient::hiddenStripsChanged);
        QSignalSpy told(client.inputs(), &StripModel::hiddenPairsChanged);
        client.setPairHidden(kInput, 4, true);
        client.setPairHidden(kInput, 4, true);
        client.setPairHidden(kInput, 1, true);
        QCOMPARE(client.inputs()->hiddenPairs(), QList<int>({ 1, 4 }));
        QCOMPARE(client.playbacks()->hiddenPairs(), QList<int>());
        QCOMPARE(kept.count(), 2);
        QCOMPARE(told.count(), 2);
        QCOMPARE(client.inputs()->count(), 26); // the numbers of the channels stay

        // What does not exist
        for (int pair : { -1, 13 })
            client.setPairHidden(kInput, pair, true);
        client.setPairHidden(3, 0, true);
        client.setPairHidden(-1, 0, true);
        QVERIFY(!client.canHide(3, 0) && !client.canHide(kInput, 13) && !client.canHide(kInput, -1));
        QCOMPARE(kept.count(), 2);

        client.setPairHidden(kInput, 1, false);
        client.setPairHidden(kInput, 1, false);
        QCOMPARE(client.inputs()->hiddenPairs(), QList<int>{ 4 });
        QCOMPARE(kept.count(), 3);

        // One is always left.
        for (int pair = 0; pair < 13; ++pair)
            client.setPairHidden(kPlayback, pair, true);
        QCOMPARE(client.playbacks()->hiddenPairs().size(), 12);
        QVERIFY(!client.canHide(kPlayback, 12));

        // The service knows nothing of it.
        QTest::qWait(30);
        for (const Change &was : before)
            QCOMPARE(rig.engine->mixer().get(was.id), std::optional(was.value));

        // Another window, later
        MixerClient next(rig.path);
        next.setHiddenStrips(client.hiddenStrips() + QStringList{ "", "input/none.1", "x" });
        CONNECT(next);
        QCOMPARE(next.inputs()->hiddenPairs(), QList<int>{ 4 });
        QCOMPARE(next.playbacks()->hiddenPairs().size(), 12);
    }

    void hidingTheSelectedOutput()
    {
        Rig rig;
        MixerClient client(rig.path);
        CONNECT(client);
        // Back to the one before
        client.setSelectedPair(7);
        client.setSelectedPair(4);
        client.setPairHidden(kOutput, 4, true);
        QCOMPARE(client.selectedPair(), 7);
        QCOMPARE(client.outputs()->hiddenPairs(), QList<int>{ 4 });
        // Or if that is hidden, to the nearest
        client.setPairHidden(kOutput, 7, true);
        QCOMPARE(client.selectedPair(), 8);
        client.setPairHidden(kOutput, 8, true);
        QCOMPARE(client.selectedPair(), 9);
        client.setPairHidden(kOutput, 12, true);
        client.setSelectedPair(11);
        client.setPairHidden(kOutput, 9, true);
        client.setPairHidden(kOutput, 11, true);
        QCOMPARE(client.selectedPair(), 10);
        for (int pair : { 4, 7, 8, 9, 11, 12 })
            client.setPairHidden(kOutput, pair, false);

        client.setSelectedPair(2);
        client.setPairHidden(kOutput, 3, true);
        QCOMPARE(client.outputs()->hiddenPairs(), QList<int>{ 3 });
        // Shown for as long as it is selected
        client.setSelectedPair(3);
        QCOMPARE(client.outputs()->hiddenPairs(), QList<int>());
        client.setSelectedPair(2);
        QCOMPARE(client.outputs()->hiddenPairs(), QList<int>{ 3 });
    }

    void hiddenPairsAtAnotherSpeed()
    {
        Rig rig;
        MixerClient client(rig.path);
        CONNECT(client);
        client.setPairHidden(kInput, 4, true); // ADAT2 1 and 2
        client.setPairHidden(kInput, 3, true); // ADAT1 7 and 8, which are gone at 96 kHz
        rig.card.setSpeed(Speed::Double);
        QTRY_COMPARE(client.sampleSpeed(), "double");
        QCOMPARE(client.inputs()->hiddenPairs(), QList<int>{ 2 });
        QCOMPARE(client.inputs()->originalName(4), "ADAT2 1");
        rig.card.setSpeed(Speed::Single);
        QTRY_COMPARE(client.sampleSpeed(), "single");
        QCOMPARE(client.inputs()->hiddenPairs(), QList<int>({ 3, 4 }));

        // All that there are at the other speed: one is shown all the same.
        for (int pair : { 0, 1, 4, 5, 8, 9, 12 })
            client.setPairHidden(kInput, pair, true);
        rig.card.setSpeed(Speed::Double);
        QTRY_COMPARE(client.sampleSpeed(), "double");
        QCOMPARE(client.inputs()->hiddenPairs().size(), 6);
        QVERIFY(!client.inputs()->hiddenPairs().contains(0));
    }

    void perStripAtAnotherSpeed()
    {
        Rig rig;
        MixerClient client(rig.path);
        CONNECT(client);
        client.setPerStrip(true);
        const auto pair = [&] { return role(client.inputs(), 0, StripModel::PairRole).toInt(); };
        client.showPair(kInput, 0, 3); // ADAT1 7+8
        rig.card.setSpeed(Speed::Double);
        QTRY_COMPARE(client.outputs()->rowCount(), 14);
        QVERIFY(pair() < 7);
        rig.card.setSpeed(Speed::Single);
        QTRY_COMPARE(client.outputs()->rowCount(), 26);
        QCOMPARE(pair(), 3);
    }

    void groupMembers()
    {
        Rig rig;
        MixerClient client(rig.path), other(rig.path);
        CONNECT(client);
        CONNECT(other);
        const auto masks = [&](StripModel *model, int ch) {
            return QList<int>{ role(model, ch, StripModel::FaderGroupsRole).toInt(),
                               role(model, ch, StripModel::MuteGroupsRole).toInt(),
                               role(model, ch, StripModel::SoloGroupsRole).toInt() };
        };
        const auto filled = [](std::initializer_list<int> which) {
            QList<bool> all(12, false);
            for (int i : which)
                all[i] = true;
            return all;
        };
        QCOMPARE(other.groupsFilled(), filled({}));
        QSignalSpy newlyFilled(&other, &MixerClient::groupsFilledChanged);
        QSignalSpy changed(other.inputs(), &StripModel::dataChanged);
        client.setGroupMember("fader", 0, kInput, 3, true);
        QTRY_COMPARE(masks(other.inputs(), 3), QList<int>({ 1, 0, 0 }));
        QCOMPARE(other.groupsFilled(), filled({ 0 }));
        QCOMPARE(newlyFilled.count(), 1);
        QCOMPARE(changed.count(), 1);
        QCOMPARE(changed[0][0].toModelIndex().row(), 3);
        QCOMPARE(changed[0][2].value<QList<int>>(), QList<int>{ StripModel::FaderGroupsRole });
        client.setGroupMember("fader", 3, kInput, 3, true);
        client.setGroupMember("mute", 1, kInput, 3, true);
        client.setGroupMember("solo", 2, kPlayback, 0, true);
        client.setGroupMember("fader", 0, kOutput, 4, true);
        QTRY_COMPARE(masks(other.outputs(), 4), QList<int>({ 1, 0, 0 }));
        QCOMPARE(other.groupsFilled(), filled({ 0, 3, 5, 10 }));
        QCOMPARE(newlyFilled.count(), 4); // the output joined one that had a member
        QCOMPARE(masks(other.inputs(), 3), QList<int>({ 9, 2, 0 }));
        QCOMPARE(masks(other.playbacks(), 0), QList<int>({ 0, 0, 4 }));
        QCOMPARE(masks(client.inputs(), 3), QList<int>({ 9, 2, 0 }));
        const QHash<int, QByteArray> names = client.inputs()->roleNames();
        QCOMPARE(names.value(StripModel::FaderGroupsRole), QByteArray("faderGroups"));
        QCOMPARE(names.value(StripModel::MuteGroupsRole), QByteArray("muteGroups"));
        QCOMPARE(names.value(StripModel::SoloGroupsRole), QByteArray("soloGroups"));
        client.setGroupMember("fader", 0, kInput, 3, false);
        QTRY_COMPARE(masks(other.inputs(), 3), QList<int>({ 8, 2, 0 }));
        MixerClient late(rig.path);
        CONNECT(late);
        QCOMPARE(masks(late.inputs(), 3), QList<int>({ 8, 2, 0 }));
        QCOMPARE(late.groupsFilled(), filled({ 0, 3, 5, 10 }));
        // Nonsense is not even sent.
        client.setGroupMember("pan", 0, kInput, 0, true);
        client.setGroupMember("fader", 4, kInput, 0, true);
        client.setGroupMember("fader", -1, kInput, 0, true);
        client.setGroupMember("fader", 0, 3, 0, true);
        client.setGroupMember("fader", 0, kInput, 26, true);
        client.setGroupMember("fader", 0, kInput, -1, true);
        client.setGroupMember("mute", 0, kOutput, 0, true);
        QTest::qWait(30);
        QCOMPARE(client.lastError(), QString());
        QCOMPARE(masks(client.inputs(), 0), QList<int>({ 0, 0, 0 }));
    }

    void groupedDrag()
    {
        Rig rig;
        rig.engine->set(id(kLevel1), 0.5, 0);
        rig.engine->set(id(kLevel3), 0.25, 0);
        rig.engine->setGroupMember(GroupKind::Fader, 0, Row::Input, 0, true);
        rig.engine->setGroupMember(GroupKind::Fader, 0, Row::Input, 2, true);
        rig.stop(); // forgets the history
        rig.start();
        MixerClient client(rig.path);
        CONNECT(client);
        double shown = level(client, 0);
        int jumps = 0;
        connect(client.inputs(), &StripModel::dataChanged, this,
                [&] { jumps += level(client, 0) != shown; });
        client.beginEdit(kLevel1);
        const double start = levelToPos(0.5);
        for (int i = 1; i <= 200; ++i) {
            shown = posToLevel(start + 0.1 * i / 200);
            client.set(kLevel1, shown);
            QCOMPARE(level(client, 0), shown);
            QCoreApplication::processEvents();
        }
        client.endEdit(kLevel1);
        QTRY_VERIFY(std::abs(levelToPos(level(client, 2)) - levelToPos(0.25) - 0.1) < 1e-9);
        QCOMPARE(jumps, 0);
        QVERIFY(sameValues(client.mixer(), rig.engine->mixer()));
        // The whole drag is one step.
        client.undo();
        QTRY_COMPARE(level(client, 0), 0.5);
        QCOMPARE(level(client, 2), 0.25);
        QVERIFY(!client.canUndo());
    }

    // The mix changes between the press and the first move. The hand is where the
    // fader was then, so that fader jumps back to it, but not the group.
    void recallUnderAHand()
    {
        Rig rig;
        rig.engine->set(id(kLevel1), 0.2, 0);
        rig.engine->set(id(kLevel3), 0.3, 0);
        rig.engine->storeSnapshot(0);
        rig.engine->set(id(kLevel1), 0.9, 0);
        rig.engine->set(id(kLevel3), 1.0, 0);
        rig.stop(); // forgets the history
        rig.start();
        rig.engine->setGroupMember(GroupKind::Fader, 0, Row::Input, 0, true);
        rig.engine->setGroupMember(GroupKind::Fader, 0, Row::Input, 2, true);
        MixerClient client(rig.path), other(rig.path);
        CONNECT(client);
        CONNECT(other);
        QSignalSpy changed(rig.engine.get(), &Engine::changed);
        client.beginEdit(kLevel1);
        QTest::qWait(30);
        QCOMPARE(changed.count(), 0);
        QVERIFY(!rig.engine->canUndo()); // pressing is no edit
        other.recallSnapshot(0);
        QTRY_COMPARE(level(client, 2), 0.3);
        QCOMPARE(rig.value(kLevel1), 0.2);
        QCOMPARE(level(client, 0), 0.9); // held
        double hand = levelToPos(0.9);
        const double member = levelToPos(0.3);
        for (int i = 1; i <= 5; ++i) {
            client.set(kLevel1, posToLevel(hand + 0.01 * i));
            QTRY_COMPARE(rig.value(kLevel1), posToLevel(hand + 0.01 * i));
            QTest::qWait(10);
            const double travel = levelToPos(rig.value(kLevel3)) - member;
            QVERIFY2(travel >= -1e-9 && travel <= 0.01 * i + 1e-9, qPrintable(QString::number(travel)));
        }
        QVERIFY(levelToPos(rig.value(kLevel3)) - member > 0.03); // it does go along
        client.endEdit(kLevel1);
        QVERIFY(sameValues(client.mixer(), rig.engine->mixer()));
    }

    // The same, but the user presses before the client hears of it.
    void recallUnderWayToAPress_data()
    {
        QTest::addColumn<bool>("moves");
        QTest::newRow("press only") << false;
        QTest::newRow("drag") << true;
    }
    void recallUnderWayToAPress()
    {
        QFETCH(bool, moves);
        Rig rig;
        rig.engine->set(id(kLevel1), 0.2, 0);
        rig.engine->set(id(kLevel3), 0.3, 0);
        rig.engine->storeSnapshot(0);
        rig.engine->set(id(kLevel1), 0.9, 0);
        rig.engine->set(id(kLevel3), 1.0, 0);
        rig.stop(); // forgets the history
        rig.start();
        rig.engine->setGroupMember(GroupKind::Fader, 0, Row::Input, 0, true);
        rig.engine->setGroupMember(GroupKind::Fader, 0, Row::Input, 2, true);
        MixerClient client(rig.path);
        CONNECT(client);
        rig.engine->recallSnapshot(0);
        const Mixer recalled = rig.engine->mixer();
        QSignalSpy changed(rig.engine.get(), &Engine::changed);
        client.beginEdit(kLevel1);
        QCOMPARE(level(client, 0), 0.9);
        QTest::qWait(50);
        QVERIFY(sameValues(rig.engine->mixer(), recalled));
        QCOMPARE(changed.count(), 0);
        QCOMPARE(level(client, 0), 0.9); // under the hand
        const double hand = levelToPos(0.9), member = levelToPos(0.3);
        if (moves) {
            client.set(kLevel1, posToLevel(hand + 0.01));
            QTRY_COMPARE(rig.value(kLevel1), posToLevel(hand + 0.01));
            QCOMPARE(rig.value(kLevel3), 0.3);
            client.set(kLevel1, posToLevel(hand + 0.03));
            QTRY_COMPARE(rig.value(kLevel1), posToLevel(hand + 0.03));
            QVERIFY(std::abs(levelToPos(rig.value(kLevel3)) - member - 0.02) < 1e-9);
        }
        client.endEdit(kLevel1);
        QTest::qWait(20);
        QVERIFY(sameValues(client.mixer(), rig.engine->mixer()));
        // Only what was done is a step.
        if (moves) {
            client.undo();
            QTRY_VERIFY(sameValues(rig.engine->mixer(), recalled, true));
        }
        client.undo();
        QTRY_COMPARE(rig.value(kLevel3), 1.0);
        QTRY_VERIFY(!client.canUndo());
    }

    // Somebody drags one of a group. We press another while its last step is still
    // on its way to us.
    void pressBesideAnothersDrag()
    {
        Rig rig;
        rig.engine->set(id(kLevel1), 0.5, 0);
        rig.engine->set(id(kLevel3), 0.25, 0);
        rig.engine->setGroupMember(GroupKind::Fader, 0, Row::Input, 0, true);
        rig.engine->setGroupMember(GroupKind::Fader, 0, Row::Input, 2, true);
        MixerClient client(rig.path);
        CONNECT(client);
        const double first = levelToPos(0.5), second = levelToPos(0.25);
        rig.engine->set(id(kLevel1), posToLevel(first + 0.1), 99, 1);
        const double level1 = rig.value(kLevel1), level3 = rig.value(kLevel3);
        client.beginEdit(kLevel3); // still shows 0.25
        QTest::qWait(50);
        QCOMPARE(rig.value(kLevel1), level1);
        QCOMPARE(rig.value(kLevel3), level3);
        client.set(kLevel3, posToLevel(second + 0.01));
        QTRY_COMPARE(rig.value(kLevel3), posToLevel(second + 0.01));
        QCOMPARE(rig.value(kLevel1), level1); // not back with it
        client.set(kLevel3, posToLevel(second + 0.02));
        QTRY_COMPARE(rig.value(kLevel3), posToLevel(second + 0.02));
        QVERIFY(std::abs(levelToPos(rig.value(kLevel1)) - first - 0.11) < 1e-9);
        client.endEdit(kLevel3);
        QTest::qWait(20);
        QVERIFY(sameValues(client.mixer(), rig.engine->mixer()));
    }

    // Where the hand was says nothing about the mix that is there afterwards.
    void interruptedDragEnds_data()
    {
        QTest::addColumn<bool>("speed");
        QTest::newRow("connection lost") << false;
        QTest::newRow("another layout") << true;
    }
    void interruptedDragEnds()
    {
        QFETCH(bool, speed);
        Rig rig;
        MixerClient client(rig.path);
        CONNECT(client);
        client.beginEdit(kLevel1);
        client.beginEdit(kPan1);
        client.set(kLevel1, 0.5);
        const QVariant saved = client.savedSend(kInput, 0, 0);
        QTRY_COMPARE(rig.value(kLevel1), 0.5);
        if (speed) {
            rig.card.setSpeed(Speed::Double);
            QTRY_COMPARE(client.inputs()->rowCount(), 14);
        } else {
            rig.stop();
            QTRY_VERIFY(!client.connected());
            rig.start();
            CONNECT(client);
        }
        const Mixer before = rig.engine->mixer();
        QSignalSpy changed(rig.engine.get(), &Engine::changed);
        client.set(kLevel1, 0.8);
        QTest::qWait(20);
        client.set(kPan1, 0.8);
        client.setCell(kInput, 0, 0, 0.8);
        QTest::qWait(20);
        client.restoreSend(saved);
        QTest::qWait(50);
        QCOMPARE(changed.count(), 0);
        QVERIFY(sameValues(rig.engine->mixer(), before));
        QVERIFY(sameValues(client.mixer(), before));
        client.set(kLevel5, 0.4); // was not held
        QTRY_COMPARE(rig.value(kLevel5), 0.4);
        client.beginEdit(kLevel1); // the next press
        client.set(kLevel1, 0.7);
        QTRY_COMPARE(rig.value(kLevel1), 0.7);
        client.endEdit(kLevel1);
        client.endEdit(kPan1); // or letting go, and then a wheel
        client.set(kPan1, 0.6);
        QTRY_COMPARE(rig.value(kPan1), 0.6);
    }

    // Nor does a drag count that began while nothing could be edited.
    void pressWithoutConnection()
    {
        Rig rig;
        MixerClient client(rig.path);
        CONNECT(client);
        rig.stop();
        QTRY_VERIFY(!client.connected());
        client.beginEdit(kLevel1);
        client.beginEdit(kPan1);
        client.set(kLevel1, 0.5);
        rig.start();
        CONNECT(client);
        QSignalSpy changed(rig.engine.get(), &Engine::changed);
        client.set(kLevel1, 0.8);
        client.set(kPan1, 0.8);
        client.setCell(kInput, 0, 0, 0.8);
        QTest::qWait(50);
        QCOMPARE(changed.count(), 0);
        QVERIFY(sameValues(client.mixer(), rig.engine->mixer()));
        client.beginEdit(kLevel1); // the next press
        client.set(kLevel1, 0.7);
        QTRY_COMPARE(rig.value(kLevel1), 0.7);
        client.endEdit(kLevel1);
        client.endEdit(kPan1); // or letting go, and then a wheel
        client.set(kPan1, 0.6);
        QTRY_COMPARE(rig.value(kPan1), 0.6);

        // Talkback is not held back.
        rig.stop();
        QTRY_VERIFY(!client.connected());
        client.beginEdit(kTalkback);
        rig.start();
        CONNECT(client);
        client.set(kTalkback, 1);
        QTRY_COMPARE(rig.value(kTalkback), 1.0);
    }

    void undoRightAfterAnEdit()
    {
        Rig rig;
        rig.engine->set(id(kLevel1), 0.4, 0);
        rig.stop();
        rig.start();
        MixerClient client(rig.path), other(rig.path);
        CONNECT(client);
        CONNECT(other);
        QVERIFY(!client.canUndo() && !client.canRedo());
        QSignalSpy undoable(&client, &MixerClient::canUndoChanged);
        client.set(kLevel1, 0.9);
        client.undo(); // neither of them sent yet
        QTRY_COMPARE(level(client, 0), 0.4);
        QCOMPARE(rig.value(kLevel1), 0.4);
        QTRY_VERIFY(!client.canUndo() && client.canRedo());
        QCOMPARE(undoable.count(), 2);
        client.redo();
        QTRY_COMPARE(level(client, 0), 0.9);
        QTRY_COMPARE(level(other, 0), 0.9);
        QTRY_VERIFY(other.canUndo() && !other.canRedo());
        // And an edit after an undo is newer than that.
        client.undo();
        client.set(kLevel1, 0.7);
        QCOMPARE(level(client, 0), 0.7);
        QTest::qWait(50);
        QCOMPARE(level(client, 0), 0.7);
        QCOMPARE(rig.value(kLevel1), 0.7);
        other.undo();
        QTRY_COMPARE(level(client, 0), 0.4);
    }

    void undoDuringAnothersDrag()
    {
        Rig rig;
        MixerClient client(rig.path), other(rig.path);
        CONNECT(client);
        CONNECT(other);
        client.beginEdit(kLevel1);
        client.set(kLevel1, 0.5);
        QTRY_COMPARE(level(other, 0), 0.5);
        other.undo();
        QTRY_COMPARE(rig.value(kLevel1), 0.0);
        QTRY_COMPARE(level(other, 0), 0.0);
        QTest::qWait(20);
        QCOMPARE(level(client, 0), 0.5); // under the hand
        client.set(kLevel1, 0.6);
        QTRY_COMPARE(level(other, 0), 0.6);
        other.undo();
        QTRY_COMPARE(level(other, 0), 0.0);
        QTest::qWait(20);
        client.endEdit(kLevel1); // where the undo has put it
        QCOMPARE(level(client, 0), 0.0);
        QVERIFY(sameValues(client.mixer(), rig.engine->mixer()));
    }

    // --- Snapshots

    void snapshots()
    {
        Rig rig;
        MixerClient client(rig.path), other(rig.path);
        SnapshotModel *const model = client.snapshots();
        QCOMPARE(model->rowCount(), 8); // even now
        CONNECT(client);
        CONNECT(other);
        QCOMPARE(model->rowCount(), 8);
        QCOMPARE(model->roleNames().values().size(), 4);
        for (const char *name : { "name", "filled", "active", "modified" })
            QVERIFY(model->roleNames().values().contains(name));
        QCOMPARE(snapshot(client, 0, SnapshotModel::NameRole).toString(), QString("Snapshot 1"));
        QVERIFY(!snapshot(client, 0, SnapshotModel::FilledRole).toBool());
        QVERIFY(!model->data(model->index(8), SnapshotModel::NameRole).isValid());

        client.set(kLevel1, 0.5);
        QSignalSpy changed(model, &SnapshotModel::dataChanged);
        client.storeSnapshot(1); // with the edit, which is not sent yet
        QTRY_VERIFY(snapshot(client, 1, SnapshotModel::FilledRole).toBool());
        QVERIFY(snapshot(client, 1, SnapshotModel::ActiveRole).toBool());
        QVERIFY(!snapshot(client, 1, SnapshotModel::ModifiedRole).toBool());
        QCOMPARE(changed.count(), 1);
        QCOMPARE(changed[0][0].toModelIndex().row(), 1);
        QCOMPARE(changed[0][2].value<QList<int>>(),
                 QList<int>({ SnapshotModel::FilledRole, SnapshotModel::ActiveRole }));
        client.set(kLevel1, 0.8);
        QTRY_VERIFY(snapshot(client, 1, SnapshotModel::ModifiedRole).toBool());
        QVERIFY(!snapshot(client, 0, SnapshotModel::ModifiedRole).toBool());
        client.recallSnapshot(1);
        QTRY_COMPARE(level(client, 0), 0.5);
        QTRY_VERIFY(!snapshot(client, 1, SnapshotModel::ModifiedRole).toBool());

        client.renameSnapshot(1, "  Two\nlines ");
        QTRY_COMPARE(snapshot(other, 1, SnapshotModel::NameRole).toString(), QString("Twolines"));
        client.renameSnapshot(1, "");
        QTRY_COMPARE(snapshot(other, 1, SnapshotModel::NameRole).toString(), QString("Snapshot 2"));
        client.clearSnapshot(1);
        QTRY_VERIFY(!snapshot(other, 1, SnapshotModel::FilledRole).toBool());
        // Nonsense is not even sent.
        for (int slot : { -1, 8 }) {
            client.storeSnapshot(slot);
            client.recallSnapshot(slot);
            client.renameSnapshot(slot, "x");
            client.clearSnapshot(slot);
        }
        QTest::qWait(30);
        QCOMPARE(client.lastError(), QString());
    }

    // An edit that the service has seen before the recall does not stay.
    void recallWinsOverEarlierEdits()
    {
        Rig rig;
        rig.engine->set(id(kLevel1), 0.3, 0);
        rig.engine->storeSnapshot(0);
        MixerClient client(rig.path);
        CONNECT(client);
        client.set(kLevel1, 0.9);
        client.recallSnapshot(0);
        QTRY_COMPARE(level(client, 0), 0.3);
        client.recallSnapshot(0);
        client.set(kLevel1, 0.6);
        QTest::qWait(50);
        QCOMPARE(level(client, 0), 0.6);
        QCOMPARE(rig.value(kLevel1), 0.6);
    }

    void allRequestsAreSentInOrder()
    {
        Script script;
        MixerClient client(script.path);
        CONNECT(client);
        const auto order = [&] {
            QStringList out;
            for (const Script::Received &r : script.received) {
                const QJsonObject json = QJsonDocument::fromJson(buildRequest(r.request)).object();
                QStringList parts;
                for (const char *key : { "t", "p", "v", "do", "slot", "pair", "role", "kind",
                                         "group", "ch", "name" })
                    if (json.contains(QLatin1String(key)))
                        parts += json[QLatin1String(key)].toVariant().toString();
                out += parts.join(' ');
            }
            script.received.clear();
            return out;
        };
        client.set(kLevel1, 0.5);
        client.undo();
        client.undo();
        client.set(kLevel1, 0.25);
        client.redo();
        client.storeSnapshot(0);
        client.storeSnapshot(1);
        client.recallSnapshot(0);
        client.recallSnapshot(1);
        client.renameSnapshot(1, "a");
        client.renameSnapshot(1, "b");
        client.clearSnapshot(1);
        client.set(kLevel1, 0.75);
        client.setRole(0, "main");
        client.setRole(1, "main");
        client.setTalkInput(1);
        client.setTalkInput(2);
        client.setGroupMember("fader", 0, kInput, 0, true);
        client.setGroupMember("fader", 0, kInput, 0, false);
        client.set("/master/dim", 1);
        client.set("/master/dim", 0);
        client.set("/master/dim", 1);
        client.set(kLevel1, 1);
        QTRY_COMPARE(script.received.size(), 21);
        for (int i = 0; i < 21; ++i)
            QCOMPARE(script.received[i].numbers.n, i + 1);
        QCOMPARE(order(),
                 QStringList({ "set " + kLevel1 + " 0.5", "undo", "undo", "set " + kLevel1 + " 0.25",
                               "redo", "snapshot store 1", "snapshot store 2", "snapshot recall 1",
                               "snapshot recall 2", "snapshot rename 2 a", "snapshot rename 2 b",
                               "snapshot clear 2", "set " + kLevel1 + " 0.75", "role 1 main",
                               "role 2 main", "talkInput 2", "talkInput 3", "group fader 1 1",
                               "group fader 1 1", "set /master/dim 1", "set " + kLevel1 + " 1" }));
    }

    // One of a group moves the others, so two of them must not change places. Nor
    // must a level and its group's switch.
    void groupsKeepTheirOrder()
    {
        Script script;
        MixerClient client(script.path);
        CONNECT(client);
        GroupsEvent event;
        event.groups.members[size_t(GroupKind::Fader)][1] = { { Row::Input, 0 }, { Row::Input, 2 } };
        script.deliver(client, event, 0);
        const auto expect = [&](const QStringList &sets) {
            for (const QString &set : sets)
                client.set(set.section('=', 0, 0), set.section('=', 1).toDouble());
            QTRY_COMPARE(script.sets(), sets);
            script.received.clear();
        };
        expect({ kLevel1 + "=0.5", kLevel3 + "=0.25", kLevel1 + "=0.75" });
        expect({ kLevel1 + "=0.5", "/group/fader/2=0", kLevel1 + "=0.75" });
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
                              StripModel::PanRole, StripModel::RoutedToRole,
                              StripModel::PairRole }));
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
        client.beginEdit(kLevel1); // 1
        client.set(kLevel1, 0.5); // 2; moves the partner as well
        client.rename(0, 0, "Vox"); // 3
        QTRY_COMPARE(script.received.size(), 3);
        connect(&client, &MixerClient::warningsChanged, &client, [&] {
            if (client.warnings() == QStringList("edit now")) {
                client.set(kLevel1, 0.7); // 4
                client.rename(0, 1, "Lost"); // 5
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
        QCOMPARE(script.received.size(), 3);
        QCOMPARE(script.hellos, 1);

        // Numbers go on, or the service's answers to the old edits would count.
        client.endEdit(kLevel1);
        client.set(kLevel1, 0.4);
        QTRY_COMPARE(script.received.size(), 4);
        QCOMPARE(script.received.last().numbers.n, 6);
        QCOMPARE(script.received.last().numbers.g, script.g);
        script.change(client, { { kLevel1, 0.9 } }, 5);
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
        client.undo();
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

    void muteGroup()
    {
        Rig rig;
        MixerClient client(rig.path), other(rig.path);
        CONNECT(client);
        CONNECT(other);
        const auto state = [](MixerClient &c, int ch) {
            return QString::number(role(c.inputs(), ch, StripModel::MutedRole).toBool())
                + QString::number(role(c.inputs(), ch, StripModel::AudibleRole).toBool());
        };
        client.setGroupMember("mute", 0, kInput, 3, true);
        QTRY_COMPARE(role(client.inputs(), 3, StripModel::MuteGroupsRole).toInt(), 1);
        QSignalSpy cells(&client, &MixerClient::cellsChanged);
        client.set("/group/mute/1", 1);
        QCOMPARE(state(client, 3), "00"); // at once
        QCOMPARE(client.muteCount(), 1);
        QTRY_COMPARE(state(other, 3), "00");
        QCOMPARE(other.muteCount(), 1);
        // A channel put in while it is on
        const int before = int(cells.count());
        client.setGroupMember("mute", 0, kInput, 4, true);
        QTRY_COMPARE(state(client, 4), "00");
        QVERIFY(cells.count() > before); // for the matrix
        QTRY_COMPARE(other.muteCount(), 2);
        client.set("/input/4/mute", 1);
        QCOMPARE(client.muteCount(), 2);
        QCOMPARE(state(client, 4), "00"); // that is its own
        client.set("/group/mute/1", 0);
        QCOMPARE(state(client, 3), "10");
        QCOMPARE(state(client, 4), "01");
        QTRY_COMPARE(state(other, 4), "01");
        MixerClient late(rig.path);
        client.set("/group/mute/1", 1);
        CONNECT(late);
        QTRY_COMPARE(state(late, 4), "00");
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

    // The outputs of some cards have no RMS of their own.
    void knowsWhichMetersHaveRms()
    {
        Rig rig;
        rig.card.setOutputRms(false);
        MixerClient client(rig.path);
        CONNECT(client);
        const MeterStore &meters = *client.meters();
        QVERIFY(meters.hasRms(0) && meters.hasRms(51)); // inputs and playbacks
        QVERIFY(!meters.hasRms(52) && !meters.hasRms(77));
        rig.stop();
        QTRY_VERIFY(!client.connected());
        rig.card.setOutputRms(true);
        rig.start();
        CONNECT(client);
        QVERIFY(meters.hasRms(52) && meters.hasRms(77));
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

    // As the original levels, or with the fader that is shown, and silent if nothing plays.
    void metersPostFader()
    {
        Script script;
        MixerClient client(script.path);
        CONNECT(client);
        MeterStore &meters = *client.meters();
        QSignalSpy updated(&meters, &MeterStore::updated);
        const int playback = client.inputs()->rowCount(), output = playback + client.playbacks()->rowCount();
        const auto send = [&](float level, uint8_t over = 0) {
            updated.clear();
            const std::vector<float> peak(78, level), rms(78, level / 2);
            script.socket->write(encodeFrame(FrameType::Meters, encodeMeters(peak, rms, std::vector<uint8_t>(78, over))));
            QTRY_VERIFY(!updated.isEmpty());
        };
        const auto peaks = [&] { return QList<float>{ meters.peak(0), meters.peak(playback), meters.peak(output) }; };
        client.set("/input/1/send/1/level", 0.5);
        client.set("/input/1/send/2/level", 0.25);
        client.set("/playback/1/send/1/level", 0.125);
        client.set("/output/1/level", 0.5);
        send(0.8f);
        QCOMPARE(peaks(), (QList<float>{ 0.8f, 0.8f, 0.8f }));

        client.setInputsPostFader(true);
        send(0.8f, 1);
        QCOMPARE(peaks(), (QList<float>{ 0.4f, 0.8f, 0.8f }));
        QCOMPARE(meters.rms(0), 0.2f);
        QCOMPARE(meters.loudest(0), 0.4f); // and not what it was before the fader
        QCOMPARE(meters.loudest(playback), 0.8f);
        client.setPlaybacksPostFader(true);
        send(0.8f);
        QCOMPARE(peaks(), (QList<float>{ 0.4f, 0.1f, 0.8f }));

        // A held peak is what there was, wherever the fader goes.
        client.set("/input/1/send/1/level", 0.0);
        send(0.8f);
        QCOMPARE(meters.peak(0), 0.0f);
        QCOMPARE(meters.loudest(0), 0.4f);
        QVERIFY(meters.over(0)); // is one of the channel itself
        client.setSelectedPair(1); // another fader
        send(0.8f);
        QCOMPARE(meters.peak(0), 0.2f);
        QCOMPARE(meters.loudest(0), 0.2f);

        client.set("/input/1/mute", 1);
        send(0.8f);
        QCOMPARE(meters.peak(0), 0.0f);
        client.set("/input/1/mute", 0);
        client.set("/input/2/solo", 1);
        send(0.8f);
        QCOMPARE(meters.peak(0), 0.0f);

        client.setInputsPostFader(false);
        client.setPlaybacksPostFader(false);
        send(0.8f);
        QCOMPARE(peaks(), (QList<float>{ 0.8f, 0.8f, 0.8f }));
    }

    void overCountsSamples()
    {
        MeterStore meters;
        meters.setCount(2);
        QCOMPARE(meters.overSamples(), 1);
        const auto send = [&](int count) {
            meters.acceptFrame(encodeMeters(std::vector<float>(2), std::vector<float>(2),
                                            std::vector<uint8_t>{ uint8_t(count), 0 }));
        };
        meters.setOverSamples(3);
        send(2);
        QVERIFY(!meters.over(0) && !meters.anyOver());
        send(3);
        QVERIFY(meters.over(0) && !meters.over(1) && meters.anyOver());
        send(0);
        QVERIFY(meters.over(0));
        // A light stays only if it would have come on.
        meters.setOverSamples(4);
        QVERIFY(!meters.over(0) && !meters.anyOver());
        send(15);
        meters.setOverSamples(15);
        QVERIFY(meters.over(0));
        meters.clearOvers();
        send(14);
        QVERIFY(!meters.over(0));
    }

    void overGoesOutByItself()
    {
        MeterStore meters;
        meters.setCount(2);
        const auto send = [&](int first, int second) {
            meters.acceptFrame(encodeMeters(std::vector<float>(2), std::vector<float>(2),
                                            std::vector<uint8_t>{ uint8_t(first), uint8_t(second) }));
        };
        meters.setOverHoldMs(300);
        send(1, 1);
        QTest::qWait(200);
        send(1, 0); // the first again
        QVERIFY(meters.over(0) && meters.over(1));
        QSignalSpy updated(&meters, &MeterStore::updated);
        QTRY_VERIFY(!meters.over(1)); // no more frames are needed for that
        QVERIFY(meters.over(0) && meters.anyOver());
        QTRY_VERIFY(!meters.over(0));
        QVERIFY(!meters.anyOver());
        QCOMPARE(updated.count(), 2);
        // Until clicked, and a change of mind.
        meters.setOverHoldMs(0);
        send(1, 0);
        QTest::qWait(400);
        QVERIFY(meters.over(0));
        meters.setOverHoldMs(300);
        QTRY_VERIFY(!meters.over(0));
    }

    void highestPeaks()
    {
        MeterStore meters;
        meters.setCount(2);
        const auto send = [&](float peak) {
            meters.acceptFrame(encodeMeters(std::vector<float>{ peak, 0 }, std::vector<float>(2),
                                            std::vector<uint8_t>{ 1, 0 }));
        };
        send(0.8f);
        send(0.5f);
        QCOMPARE(meters.heldPeak(0), 0.5f); // not asked to
        meters.setHoldPeaks(true);
        QCOMPARE(meters.heldPeak(0), 0.5f); // not what was before
        send(0.7f);
        send(0.1f);
        QCOMPARE(meters.heldPeak(0), 0.7f);
        QCOMPARE(meters.peak(0), 0.1f);
        QSignalSpy cleared(&meters, &MeterStore::heldCleared);
        meters.clearHeld();
        QCOMPARE(cleared.count(), 1);
        QCOMPARE(meters.heldPeak(0), 0.1f);
        QVERIFY(!meters.over(0) && !meters.anyOver());
        send(0.7f);
        meters.clear(); // no card any more
        QCOMPARE(meters.heldPeak(0), 0.0f);
        for (int i : { -1, 2 })
            QCOMPARE(meters.heldPeak(i), 0.0f);
        send(0.7f);
        meters.setHoldPeaks(false);
        send(0.2f);
        QCOMPARE(meters.heldPeak(0), 0.2f);
    }

    // The same whether peaks are held or not, and whatever becomes of that setting.
    void loudest()
    {
        MeterStore meters;
        meters.setCount(2);
        const auto send = [&](float peak) {
            meters.acceptFrame(encodeMeters(std::vector<float>{ peak, 0 }, std::vector<float>(2),
                                            std::vector<uint8_t>{ 1, 0 }));
        };
        send(0.8f);
        send(0.5f);
        QCOMPARE(meters.loudest(0), 0.8f);
        QCOMPARE(meters.loudest(1), 0.0f);
        meters.setHoldPeaks(true);
        send(0.1f);
        QCOMPARE(meters.loudest(0), 0.8f);
        meters.clearOvers();
        QCOMPARE(meters.loudest(0), 0.8f);
        meters.clearHeld();
        QCOMPARE(meters.loudest(0), 0.1f);
        meters.clear();
        for (int i : { -1, 0, 2 })
            QCOMPARE(meters.loudest(i), 0.0f);
    }
};

QTEST_GUILESS_MAIN(TestClient)
#include "tst_client.moc"
