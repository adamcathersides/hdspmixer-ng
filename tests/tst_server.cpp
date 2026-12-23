// SPDX-License-Identifier: GPL-2.0-or-later
#include "card/sim_card.h"
#include "ipc/frame.h"
#include "ipc/messages.h"
#include "service/engine.h"
#include "service/log_file.h"
#include "service/server.h"
#include "service/service.h"
#include "service/store.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QProcess>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QtTest>

#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include <cerrno>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <limits>

using namespace hdsp;

namespace {

constexpr int kStrips = 26 * 3;

struct TestCard : SimCard {
    int meterReads = 0;
    bool readMeters(const Layout &layout, Meters &meters) override
    {
        ++meterReads;
        return SimCard::readMeters(layout, meters);
    }
};

// JSON with ' for ". (moc cannot parse this file if it has raw strings.)
QByteArray quoted(QByteArray json)
{
    return json.replace('\'', '"');
}

// A request that changes something gets the first layout's number, if it has none.
QByteArray jsonFrame(QByteArray json)
{
    static const QByteArray changing[] = { "'set'", "'cell'", "'restore'", "'name'", "'readCard'" };
    for (const QByteArray &type : changing)
        if (json.startsWith("{'t':" + type) && !json.contains("'g':"))
            json.insert(json.lastIndexOf('}'), ",'g':1");
    return encodeFrame(FrameType::Json, quoted(json));
}

struct TestClient {
    QLocalSocket socket;
    FrameReader reader;
    QList<QJsonObject> inbox;
    int meterFrames = 0;
    QByteArray lastMeters;

    explicit TestClient(const QString &path)
    {
        QObject::connect(&socket, &QLocalSocket::readyRead, &socket, [this] { read(); });
        socket.connectToServer(path);
    }
    void read()
    {
        reader.append(socket.readAll());
        while (const auto frame = reader.next()) {
            if (frame->type == quint8(FrameType::Json)) {
                inbox.append(QJsonDocument::fromJson(frame->payload).object());
            } else {
                ++meterFrames;
                lastMeters = frame->payload;
            }
        }
    }
    void send(const QByteArray &json) { socket.write(jsonFrame(json)); }

    // Waits for the next message; an empty object if there is none.
    QJsonObject next()
    {
        if (!QTest::qWaitFor([this] { return !inbox.isEmpty(); }, 2000))
            return {};
        return inbox.takeFirst();
    }
    QJsonObject hello()
    {
        send("{'t':'hello','v':2}");
        return next();
    }
    // Everything the service sent before it answered a message sent now.
    QList<QJsonObject> pending()
    {
        send("{'t':'barrier'}");
        QList<QJsonObject> before;
        for (;;) {
            const QJsonObject message = next();
            if (message.isEmpty() || message["m"].toString().contains("barrier"))
                return before;
            before.append(message);
        }
    }
    bool connected() const { return socket.state() == QLocalSocket::ConnectedState; }
};

// A client that never reads.
struct DeafClient {
    int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);

    explicit DeafClient(const QString &path)
    {
        sockaddr_un address{};
        address.sun_family = AF_UNIX;
        qstrncpy(address.sun_path, QFile::encodeName(path).constData(), sizeof address.sun_path);
        QCOMPARE(::connect(fd, reinterpret_cast<sockaddr *>(&address), sizeof address), 0);
    }
    ~DeafClient() { ::close(fd); }
    qint64 write(const QByteArray &data) { return ::write(fd, data.constData(), size_t(data.size())); }
};

struct Rig {
    QTemporaryDir dir;
    TestCard card;
    Store store{ dir.path() };
    Engine engine{ card, store, [] { return false; } };
    Server server;
    QString path = dir.filePath("test.sock");

    Rig()
    {
        QString error;
        QVERIFY2(server.listen(path, &error), qPrintable(error));
        engine.start();
        server.setEngine(engine, card);
    }
    std::optional<double> value(const char *path) const
    {
        return engine.mixer().get(fromPath(path).value());
    }
    // The service's end of the newest connection.
    QLocalSocket *newestSocket() const { return server.findChildren<QLocalSocket *>().last(); }
};

QJsonObject changed(const QByteArray &changes, int ack = 0)
{
    return QJsonDocument::fromJson(quoted("{'t':'changed','ack':" + QByteArray::number(ack)
                                          + ",'c':" + changes + "}"))
        .object();
}

// Leaves a socket file that nobody listens on.
void makeDeadSocket(const QString &path)
{
    const int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    qstrncpy(address.sun_path, QFile::encodeName(path).constData(), sizeof address.sun_path);
    QCOMPARE(::bind(fd, reinterpret_cast<sockaddr *>(&address), sizeof address), 0);
    ::close(fd);
    QVERIFY(QFile::exists(path));
}

// Runs the real program, on the simulated card only.
struct Daemon {
    QProcess process;
    QString socketPath, configDir;
    QStringList extra;

    explicit Daemon(const QTemporaryDir &dir)
        : socketPath(dir.filePath("s.sock")), configDir(dir.filePath("config"))
    {
    }
    ~Daemon()
    {
        if (process.state() != QProcess::NotRunning) {
            process.kill();
            process.waitForFinished();
        }
    }
    void start()
    {
        process.start(HDSPMIXERD_PATH, QStringList{ "--card", "sim", "--socket", socketPath,
                                                    "--config", configDir } + extra);
        QVERIFY(process.waitForStarted());
    }
    bool finished() { return process.waitForFinished(5000); }
};

} // namespace

class TestServer : public QObject {
    Q_OBJECT
private slots:
    // --- Frames

    void framesRoundTrip()
    {
        const QByteArray big(kMaxPayload, 'x');
        FrameReader reader;
        reader.append(encodeFrame(FrameType::Json, "{}") + encodeFrame(FrameType::Meters, big)
                      + encodeFrame(FrameType::Json, ""));
        auto frame = reader.next();
        QVERIFY(frame);
        QCOMPARE(frame->type, quint8(1));
        QCOMPARE(frame->payload, QByteArray("{}"));
        frame = reader.next();
        QVERIFY(frame);
        QCOMPARE(frame->type, quint8(2));
        QCOMPARE(frame->payload, big);
        frame = reader.next();
        QVERIFY(frame);
        QVERIFY(frame->payload.isEmpty());
        QVERIFY(!reader.next());
        QVERIFY(!reader.failed());
    }

    void frameHeaderIsLittleEndian()
    {
        QCOMPARE(encodeFrame(FrameType::Json, QByteArray(0x0102, 'a')).left(5),
                 QByteArray("\x01\x02\x01\x00\x00", 5));
    }

    void frameTooLongFailsAtItsHeader()
    {
        FrameReader reader;
        reader.append(QByteArray("\x01\x01\x00\x10\x00", 5)); // 1 MiB + 1
        QVERIFY(!reader.next());
        QVERIFY(reader.failed());
        reader.append(encodeFrame(FrameType::Json, "{}"));
        QVERIFY(!reader.next());
    }

    // --- Messages

    void namesOfCardsAndSpeeds()
    {
        for (CardType type : { CardType::Multiface, CardType::Digiface, CardType::Rpm,
                               CardType::H9652, CardType::H9632, CardType::Madi, CardType::Aes,
                               CardType::RayDat, CardType::Aio })
            QCOMPARE(cardTypeFromName(cardTypeName(type)), std::optional(type));
        for (Speed speed : { Speed::Single, Speed::Double, Speed::Quad })
            QCOMPARE(speedFromName(speedName(speed)), std::optional(speed));
        QCOMPARE(cardTypeName(CardType::H9652), QString("H9652"));
        QCOMPARE(speedName(Speed::Single), QString("single"));
        QVERIFY(!cardTypeFromName(u"h9652"));
        QVERIFY(!speedFromName(u""));
    }

    void requestsRoundTrip()
    {
        const QList<QByteArray> requests = {
            "{'t':'hello','v':2}",
            "{'g':3,'p':'/input/1/send/2/level','t':'set','v':0.1}",
            "{'ch':1,'g':3,'out':26,'row':'input','t':'cell','v':2}",
            "{'ch':3,'g':3,'row':'output','t':'name','v':'Vox'}",
            "{'on':true,'t':'meters'}",
            "{'ch':5,'g':3,'level':0.7,'pair':13,'pan':0.2,'row':'playback','t':'restore'}",
            "{'ch':5,'g':3,'level':0,'n':8,'pair':1,'pan':0.2,'partnerPan':0,'row':'input','t':'restore'}",
            "{'g':3,'t':'readCard'}",
            "{'g':3,'n':7,'p':'/input/1/mute','t':'set','v':1}",
            "{'ch':1,'g':3,'n':9007199254740991,'out':26,'row':'input','t':'cell','v':2}",
            "{'ch':3,'g':3,'n':1,'row':'output','t':'name','v':'Vox'}",
            "{'g':3,'n':2,'t':'readCard'}",
        };
        for (const QByteArray &json : requests) {
            QString error;
            Numbers numbers;
            const auto request = parseRequest(quoted(json), &numbers, &error);
            QVERIFY2(request, qPrintable(error));
            QCOMPARE(buildRequest(*request, numbers), quoted(json));
        }
    }

    void badRequests_data()
    {
        QTest::addColumn<QByteArray>("json");
        QTest::newRow("empty") << QByteArray();
        QTest::newRow("cut") << QByteArray("{'t':'set'");
        QTest::newRow("array") << QByteArray("[1]");
        QTest::newRow("no type") << QByteArray("{'v':1}");
        QTest::newRow("type is a number") << QByteArray("{'t':1}");
        QTest::newRow("unknown type") << QByteArray("{'t':'explode'}");
        QTest::newRow("version is text") << QByteArray("{'t':'hello','v':'1'}");
        QTest::newRow("no value") << QByteArray("{'t':'set','p':'/input/1/mute','g':1}");
        QTest::newRow("null") << QByteArray("{'t':'set','p':'/input/1/mute','v':null,'g':1}");
        QTest::newRow("bool") << QByteArray("{'t':'set','p':'/input/1/mute','v':true,'g':1}");
        QTest::newRow("nan") << QByteArray("{'t':'set','p':'/input/1/mute','v':nan,'g':1}");
        QTest::newRow("infinite") << QByteArray("{'t':'set','p':'/input/1/mute','v':1e999,'g':1}");
        QTest::newRow("bad path") << QByteArray("{'t':'set','p':'/input/0/mute','v':1,'g':1}");
        QTest::newRow("channel 0") << QByteArray("{'t':'cell','row':'input','ch':0,'out':1,'v':1,'g':1}");
        QTest::newRow("half channel") << QByteArray("{'t':'cell','row':'input','ch':1.5,'out':1,'v':1,'g':1}");
        QTest::newRow("huge channel") << QByteArray("{'t':'cell','row':'input','ch':1e30,'out':1,'v':1,'g':1}");
        for (const char *bad : { "'level':1", "'pan':1", "'pair':0,'level':1,'pan':1",
                                 "'level':1e999,'pan':1", "'level':1,'pan':'1'",
                                 "'level':1,'pan':1,'partnerPan':null", "'level':1,'pan':1,'ch':0" })
            QTest::addRow("restore %s", bad)
                << QByteArray("{'t':'restore','row':'input','ch':1,'pair':1,'g':1," + QByteArray(bad) + "}");
        QTest::newRow("bad row") << QByteArray("{'t':'name','row':'bus','ch':1,'v':'x','g':1}");
        QTest::newRow("name is a number") << QByteArray("{'t':'name','row':'input','ch':1,'v':1,'g':1}");
        QTest::newRow("n is text") << QByteArray("{'t':'readCard','n':'1','g':1}");
        QTest::newRow("n is null") << QByteArray("{'t':'readCard','n':null,'g':1}");
        QTest::newRow("n is negative") << QByteArray("{'t':'readCard','n':-1,'g':1}");
        QTest::newRow("n is a fraction") << QByteArray("{'t':'readCard','n':1.5,'g':1}");
        QTest::newRow("n is huge") << QByteArray("{'t':'readCard','n':1e300,'g':1}");
        QTest::newRow("no g") << QByteArray("{'t':'readCard','n':1}");
        QTest::newRow("g is text") << QByteArray("{'t':'readCard','g':'1'}");
        QTest::newRow("g is negative") << QByteArray("{'t':'readCard','g':-1}");
        QTest::newRow("g is a fraction") << QByteArray("{'t':'readCard','g':1.5}");
        QTest::newRow("on is a number") << QByteArray("{'t':'meters','on':1}");
    }
    void badRequests()
    {
        QFETCH(QByteArray, json);
        QString error;
        Numbers numbers;
        QVERIFY(!parseRequest(quoted(json), &numbers, &error));
        QVERIFY(!error.isEmpty());
    }

    void oldValuesAreNotSent()
    {
        QCOMPARE(buildEvent(Changed{ { { { Kind::Dim }, 1.0, 0.25 } } }, 0),
                 quoted("{'ack':0,'c':[['/master/dim',1]],'t':'changed'}"));
    }

    void eventsRoundTrip()
    {
        const QList<QByteArray> events = {
            "{'ack':3,'c':[['/input/1/send/1/level',0.30000000000000004],['/master/mute',0]],'t':'changed'}",
            "{'ack':0,'ch':1,'row':'playback','t':'name','v':'Click'}",
            "{'present':false,'speed':'double','t':'status','warnings':['a','b']}",
            "{'present':false,'t':'status','warnings':['No card']}",
            "{'m':'No','t':'error'}",
        };
        for (const QByteArray &json : events) {
            qint64 ack = -1;
            const auto event = parseEvent(quoted(json), &ack);
            QVERIFY2(event, json.constData());
            QCOMPARE(buildEvent(*event, ack), quoted(json));
        }
        for (const char *bad : { "", "{'t':'changed','c':[['/input/1/mute']]}",
                                 "{'t':'changed','c':[['/nowhere',1]]}", "{'t':'state','v':2}" })
            QVERIFY(!parseEvent(quoted(bad)));
    }

    void stateRebuildsLayoutAndValues()
    {
        for (const auto &[type, speed, expansion] :
             { std::tuple(CardType::H9652, Speed::Double, Expansion{}),
               std::tuple(CardType::H9632, Speed::Single, Expansion{ true, false }),
               std::tuple(CardType::H9652, Speed::Quad, Expansion{}) }) { // has no layout
            State state;
            state.card = { type, speed, expansion, "Card", true };
            state.layout = layoutFor(type, speed, expansion).value_or(Layout{});
            Mixer mixer(state.layout);
            mixer.set({ Kind::SendLevel, Row::Input, 2, 1 }, 1.0 / 3.0);
            mixer.set({ Kind::SendPan, Row::Input, 2, 1 }, 0.1 + 0.2);
            state.values = mixer.all();
            state.names = { { Row::Output, 1, "Main" } };
            state.warnings = { "w" };

            const auto event = parseEvent(buildEvent(state));
            QVERIFY(event);
            const State &parsed = std::get<State>(*event);
            QCOMPARE(parsed.card.type, type);
            QCOMPARE(parsed.card.speed, speed);
            QCOMPARE(parsed.card.expansion.in, expansion.in);
            QCOMPARE(parsed.card.name, QString("Card"));
            QCOMPARE(parsed.layout.inputs.size(), state.layout.inputs.size());
            QCOMPARE(parsed.layout.pairs.size(), state.layout.pairs.size());
            QCOMPARE(parsed.layout.playbackOffset, state.layout.playbackOffset);
            QCOMPARE(parsed.names.size(), size_t(1));
            QCOMPARE(parsed.names[0].ch, 1);
            QCOMPARE(parsed.warnings, state.warnings);
            QCOMPARE(parsed.values.size(), state.values.size());
            Mixer copy(parsed.layout);
            for (const Change &value : parsed.values)
                copy.set(value.id, value.value);
            for (const Change &value : state.values)
                QCOMPARE(copy.get(value.id).value(), value.value); // to the last bit
        }
    }

    void stateWithoutCard()
    {
        State state;
        state.card = { std::nullopt, {}, {}, "", false };
        state.warnings = { "No card" };
        const QByteArray json = buildEvent(state);
        QCOMPARE(json, quoted("{'ack':0,'card':{'name':'','present':false},'g':0,'layout':{'inputs':[],"
                              "'outputs':[],'playbacks':[]},'names':{},'t':'state','v':2,"
                              "'values':{},'warnings':['No card']}"));
        const auto event = parseEvent(json);
        QVERIFY(event);
        QVERIFY(!std::get<State>(*event).card.type);
        QVERIFY(std::get<State>(*event).layout.inputs.empty());
        // Only an absent card may be unknown.
        QVERIFY(!parseEvent(QByteArray(json).replace("false", "true")));
    }

    void metersRoundTrip()
    {
        const std::vector<float> peak{ 0.5f, 1.0f }, rms{ 0.25f, 0.0f };
        const std::vector<uint8_t> over{ 0, 1 };
        const QByteArray payload = encodeMeters(peak, rms, over);
        QCOMPARE(payload.size(), 18);
        QCOMPARE(payload.left(4), QByteArray("\x00\x00\x00\x3f", 4));
        std::vector<float> peak2, rms2;
        std::vector<uint8_t> over2;
        QVERIFY(decodeMeters(payload, peak2, rms2, over2));
        QCOMPARE(peak2, peak);
        QCOMPARE(rms2, rms);
        QCOMPARE(over2, over);
        QVERIFY(!decodeMeters(payload.chopped(1), peak2, rms2, over2));
    }

    // --- Server

    void helloReturnsState()
    {
        Rig rig;
        rig.engine.setName(Row::Input, 2, "Vox", 0);
        TestClient a(rig.path);
        const QJsonObject state = a.hello();
        QCOMPARE(state["t"].toString(), QString("state"));
        QCOMPARE(state["v"].toInt(), 2);
        QCOMPARE(state["g"].toInt(), 1);
        QCOMPARE(QJsonDocument(state["card"].toObject()).toJson(QJsonDocument::Compact),
                 quoted("{'expansion':{'in':false,'out':false},'name':'Simulated HDSP 9652',"
                        "'present':true,'speed':'single','type':'H9652'}"));
        const QJsonArray inputs = state["layout"]["inputs"].toArray();
        QCOMPARE(inputs.size(), 26);
        QCOMPARE(state["layout"]["playbacks"].toArray().size(), 26);
        QCOMPARE(state["layout"]["outputs"].toArray().size(), 26);
        const Channel &third = rig.engine.mixer().layout().inputs[2];
        QCOMPARE(inputs[2]["id"].toString().toStdString(), third.id);
        QCOMPARE(inputs[2]["name"].toString().toStdString(), third.name); // the original
        QCOMPARE(state["names"].toObject(), QJsonObject({ { "input/3", "Vox" } }));
        QCOMPARE(state["values"].toObject().size(), int(rig.engine.mixer().all().size()));
        QCOMPARE(state["values"]["/playback/1/send/1/level"].toDouble(), 1.0);
        QVERIFY(state["warnings"].isArray());
    }

    void setReachesOthersOnly()
    {
        Rig rig;
        TestClient a(rig.path), b(rig.path);
        a.hello();
        b.hello();
        a.send("{'t':'set','p':'/input/1/send/1/level','v':0.1}");
        QCOMPARE(a.pending(), {});
        QCOMPARE(b.pending(), { changed("[['/input/1/send/1/level',0.1]]") });
        QCOMPARE(rig.value("/input/1/send/1/level"), 0.1);
        // The engine's own changes go to everyone.
        rig.engine.set({ Kind::Mute, Row::Input, 0 }, 1.0, 0);
        QCOMPARE(a.pending(), { changed("[['/input/1/mute',1]]") });
        QCOMPARE(b.pending(), { changed("[['/input/1/mute',1]]") });
    }

    void clampedSetReachesSender()
    {
        Rig rig;
        TestClient a(rig.path);
        a.hello();
        const QList<QJsonObject> correction{ changed("[['/input/1/send/1/level',2]]") };
        a.send("{'t':'set','p':'/input/1/send/1/level','v':5}");
        QCOMPARE(a.pending(), correction);
        // Now nothing changes, but the client's value is still wrong.
        a.send("{'t':'set','p':'/input/1/send/1/level','v':5}");
        QCOMPARE(a.pending(), correction);
        a.send("{'t':'set','p':'/input/1/mute','v':0.7}");
        QCOMPARE(a.pending(), { changed("[['/input/1/mute',1]]") });
    }

    void linkedChangeReachesSenderForPartnerOnly()
    {
        Rig rig;
        TestClient a(rig.path), b(rig.path);
        a.hello();
        b.hello();
        a.send("{'t':'set','p':'/input/1/link','v':1}");
        QCOMPARE(a.pending(), { changed("[['/input/2/link',1]]") });
        a.send("{'t':'set','p':'/input/1/send/1/level','v':0.5}");
        QCOMPARE(a.pending(), { changed("[['/input/2/send/1/level',0.5]]") });
        QCOMPARE(b.pending().last(),
                 changed("[['/input/1/send/1/level',0.5],['/input/2/send/1/level',0.5]]"));
    }

    void groupedChangeReachesSenderForTheOthers()
    {
        Rig rig;
        TestClient a(rig.path), b(rig.path);
        a.hello();
        b.hello();
        for (int ch : { 0, 2 })
            rig.engine.setGroupMember(GroupKind::Mute, 0, Row::Input, ch, true);
        a.send("{'t':'set','p':'/input/1/mute','v':1}");
        QCOMPARE(a.pending(), { changed("[['/input/3/mute',1]]") });
        QCOMPARE(b.pending(), { changed("[['/input/1/mute',1],['/input/3/mute',1]]") });
    }

    void cell()
    {
        Rig rig;
        TestClient a(rig.path), b(rig.path);
        a.hello();
        b.hello();
        a.send("{'t':'cell','row':'input','ch':1,'out':2,'v':0.5}");
        QCOMPARE(a.pending(), {});
        QCOMPARE(b.pending(),
                 { changed("[['/input/1/send/1/level',0.5],['/input/1/send/1/pan',1]]") });
        // Clamped: both of the send's values go back.
        const QList<QJsonObject> correction{ changed(
            "[['/input/1/send/1/level',2],['/input/1/send/1/pan',1]]") };
        a.send("{'t':'cell','row':'input','ch':1,'out':2,'v':3}");
        QCOMPARE(a.pending(), correction);
        a.send("{'t':'cell','row':'input','ch':1,'out':2,'v':3}");
        QCOMPARE(a.pending(), correction);
        // Linked: the partner's values go back.
        a.send("{'t':'set','p':'/input/1/link','v':1}");
        a.pending();
        a.send("{'t':'cell','row':'input','ch':1,'out':2,'v':1}");
        const QList<QJsonObject> partner = a.pending();
        QCOMPARE(partner.size(), 1);
        for (const QJsonValue &change : partner[0]["c"].toArray())
            QVERIFY(change[0].toString().startsWith("/input/2/"));
        // No such cell.
        a.send("{'t':'cell','row':'input','ch':1,'out':27,'v':1}");
        QCOMPARE(a.pending().value(0)["t"].toString(), QString("error"));
        a.send("{'t':'cell','row':'output','ch':1,'out':1,'v':1}");
        QCOMPARE(a.pending().value(0)["t"].toString(), QString("error"));
    }

    void ackIsTheLastNumberProcessed()
    {
        Rig rig;
        TestClient a(rig.path), b(rig.path);
        QCOMPARE(a.hello()["ack"], QJsonValue(0));
        b.hello();
        const QByteArray level = "/input/1/send/1/level";
        a.send("{'t':'set','p':'/input/1/send/1/level','v':0.5,'n':5}");
        QCOMPARE(a.pending(), {});
        QCOMPARE(b.pending(), { changed("[['" + level + "',0.5]]", 0) }); // B sent no number
        b.send("{'t':'set','p':'/input/1/send/1/level','v':0.6}");
        b.pending();
        // This is processed after B's change, so A gets that with an older ack.
        a.send("{'t':'set','p':'/input/1/send/1/level','v':0.7,'n':6}");
        QCOMPARE(a.pending(), { changed("[['" + level + "',0.6]]", 5) });
        QCOMPARE(b.pending(), { changed("[['" + level + "',0.7]]", 0) });
        // A correction counts as an answer to its message.
        a.send("{'t':'set','p':'/input/1/send/1/level','v':5,'n':7}");
        QCOMPARE(a.pending(), { changed("[['" + level + "',2]]", 7) });
        // Backwards, or none: the highest stays.
        a.send("{'t':'set','p':'/input/1/send/1/level','v':5,'n':3}");
        a.send("{'t':'set','p':'/input/1/send/1/level','v':5}");
        const QJsonObject again = changed("[['" + level + "',2]]", 7);
        QCOMPARE(a.pending(), QList<QJsonObject>({ again, again }));

        a.send("{'t':'name','row':'input','ch':1,'v':' x ','n':8}");
        QCOMPARE(a.pending().value(0)["ack"].toInt(), 8);
        a.send("{'t':'readCard','n':9}");
        QCOMPARE(a.pending().value(0)["ack"].toInt(), 9);
        QCOMPARE(b.pending().last()["ack"], QJsonValue(0));
        // Refused, but answered.
        a.send("{'t':'set','p':'/input/99/mute','v':1,'n':10}");
        a.send("{'t':'set','p':'/nonsense','v':1,'n':11}");
        QCOMPARE(a.pending().size(), 2);
        rig.engine.set({ Kind::Mute, Row::Input, 0 }, 1.0, 0);
        QCOMPARE(a.pending(), { changed("[['/input/1/mute',1]]", 11) });
        a.send("{'t':'set','p':'/input/1/mute','v':0,'n':-1}");
        QCOMPARE(a.pending().value(0)["t"].toString(), QString("error"));
        QCOMPARE(rig.value("/input/1/mute"), 1.0);
    }

    // Reading the card's gains replaces values, but no channels.
    void layoutsAreNumbered()
    {
        Rig rig;
        TestClient a(rig.path);
        QCOMPARE(a.hello()["g"].toInt(), 1);
        const auto next = [&] {
            const QList<QJsonObject> messages = a.pending();
            return messages.isEmpty() ? -1 : messages.last()["g"].toInt(-1);
        };
        a.send("{'t':'readCard'}");
        QCOMPARE(next(), 1);
        rig.card.setSpeed(Speed::Double);
        QCOMPARE(next(), 2);
        rig.engine.readFromCard();
        QCOMPARE(next(), 2);
        rig.card.setSpeed(Speed::Single);
        QCOMPARE(next(), 3); // not 1 again
        rig.card.setPresent(false);
        a.pending();
        {
            const QSignalBlocker quiet(rig.card); // as AlsaCard does it
            rig.card.setSpeed(Speed::Double);
        }
        rig.card.setPresent(true);
        a.pending();
        QCOMPARE(a.hello()["g"].toInt(), 4);
        QCOMPARE(TestClient(rig.path).hello()["g"].toInt(), 4);
    }

    // The same path is another channel at another rate.
    void requestsForAnEarlierLayoutChangeNothing()
    {
        Rig rig;
        rig.engine.set({ Kind::SendLevel, Row::Input, 3, 0 }, 0.5, 0);
        TestClient a(rig.path), b(rig.path);
        a.hello();
        b.hello();
        rig.card.setSpeed(Speed::Double);
        a.pending();
        b.pending();
        rig.card.resetWriteCount();
        const std::vector<Change> before = rig.engine.mixer().all();
        const char *requests[] = {
            "{'t':'set','p':'/input/1/send/1/level','v':1,'n':1,'g':1}",
            "{'t':'cell','row':'input','ch':1,'out':1,'v':1,'n':2,'g':1}",
            "{'t':'restore','row':'input','ch':1,'pair':1,'level':1,'pan':1,'n':3,'g':1}",
            "{'t':'name','row':'input','ch':1,'v':'Vox','n':4,'g':1}",
            "{'t':'readCard','n':5,'g':1}",
            "{'t':'set','p':'/input/20/mute','v':1,'n':6,'g':1}", // not even an error
        };
        for (const char *request : requests)
            a.send(request);
        QCOMPARE(a.pending(), {});
        QCOMPARE(b.pending(), {});
        QTest::qWait(20);
        QCOMPARE(rig.card.writeCount(), 0);
        QCOMPARE(rig.engine.name(Row::Input, 0), QString("ADAT1 1"));
        const std::vector<Change> after = rig.engine.mixer().all();
        QVERIFY(std::equal(before.begin(), before.end(), after.begin(), after.end(),
                           [](const Change &x, const Change &y) {
                               return x.id == y.id && x.value == y.value;
                           }));
        // They are answered all the same.
        rig.engine.set({ Kind::Mute, Row::Input, 0 }, 1.0, 0);
        QCOMPARE(a.pending(), { changed("[['/input/1/mute',1]]", 6) });

        a.send("{'t':'set','p':'/input/1/send/1/level','v':1,'n':7,'g':2}");
        QCOMPARE(a.pending(), {});
        QCOMPARE(rig.value("/input/1/send/1/level"), 1.0);
    }

    // Without the layout's number nobody knows what a request is about.
    void changesNeedTheLayoutsNumber()
    {
        Rig rig;
        TestClient a(rig.path);
        a.hello();
        for (const char *request : { "{'t':'set','p':'/input/1/mute','v':1,'n':1}",
                                     "{'t':'cell','row':'input','ch':1,'out':1,'v':1,'n':2}",
                                     "{'t':'restore','row':'input','ch':1,'pair':1,'level':1,'pan':1,'n':3}",
                                     "{'t':'name','row':'input','ch':1,'v':'Vox','n':4}",
                                     "{'t':'readCard','n':5}" }) {
            a.socket.write(encodeFrame(FrameType::Json, quoted(request)));
            const QJsonObject answer = a.next();
            QCOMPARE(answer["t"].toString(), QString("error"));
            QVERIFY(answer["m"].toString().contains("\"g\""));
        }
        QCOMPARE(rig.value("/input/1/mute"), 0.0);
        QCOMPARE(rig.engine.name(Row::Input, 0), QString("ADAT1 1"));
        QCOMPARE(a.hello()["ack"].toInt(), 5);
    }

    void requestBeforeHelloIsAcknowledged()
    {
        Rig rig;
        TestClient a(rig.path);
        a.send("{'t':'set','p':'/input/1/mute','v':1,'n':4}");
        QCOMPARE(a.next()["t"].toString(), QString("error"));
        QCOMPARE(a.hello()["ack"], QJsonValue(4));
        QCOMPARE(rig.value("/input/1/mute"), 0.0);
    }

    // The sender may have worked out its level and pan from values that another
    // client has changed meanwhile. With a number, telling it is always safe.
    void numberedCellIsAlwaysAnswered()
    {
        Rig rig;
        TestClient a(rig.path);
        a.hello();
        a.send("{'t':'cell','row':'input','ch':1,'out':2,'v':0.5,'n':1}");
        const QList<QJsonObject> answer{ changed(
            "[['/input/1/send/1/level',0.5],['/input/1/send/1/pan',1]]", 1) };
        QCOMPARE(a.pending(), answer);
    }

    void restore()
    {
        Rig rig;
        for (const char *path : { "/input/1/send/1/level", "/input/2/send/1/level" })
            rig.engine.set(*fromPath(path), 1.0, 0);
        for (const char *path : { "/input/1/send/1/pan", "/input/2/send/1/pan" })
            rig.engine.set(*fromPath(path), 0.25, 0);
        rig.engine.set({ Kind::Link, Row::Input, 0 }, 1.0, 0);
        TestClient a(rig.path), b(rig.path);
        a.hello();
        b.hello();
        a.send("{'t':'cell','row':'input','ch':1,'out':1,'v':0,'n':1}");
        a.pending();
        b.pending();
        const QByteArray values = "['/input/1/send/1/level',1],['/input/1/send/1/pan',0.25],"
                                  "['/input/2/send/1/level',1],['/input/2/send/1/pan',0.25]";
        const QByteArray json = "{'t':'restore','row':'input','ch':1,'pair':1,'level':1,"
                                "'pan':0.25,'partnerPan':0.25,'n':2}";
        a.send(json);
        // The sender is always told, the others all at once.
        QCOMPARE(a.pending(), { changed("[" + values + "]", 2) });
        const QList<QJsonObject> others = b.pending();
        QCOMPARE(others.size(), 1);
        for (const QJsonValue &change : others[0]["c"].toArray())
            QVERIFY(changed("[" + values + "]")["c"].toArray().contains(change));
        a.send(json);
        QCOMPARE(a.pending(), { changed("[" + values + "]", 2) });
        QCOMPARE(b.pending(), {});

        // Unlinked meanwhile: nothing happens, and the sender hears how things are.
        rig.engine.set({ Kind::Link, Row::Input, 0 }, 0.0, 0);
        rig.engine.set({ Kind::SendLevel, Row::Input, 0, 0 }, 0.5, 0);
        a.pending();
        b.pending();
        a.send(json);
        QCOMPARE(a.pending(),
                 { changed("[['/input/1/send/1/level',0.5],['/input/1/send/1/pan',0.25],"
                           "['/input/2/send/1/level',1],['/input/2/send/1/pan',0.25]]", 2) });
        QCOMPARE(b.pending(), {});
        a.send("{'t':'restore','row':'input','ch':1,'pair':14,'level':1,'pan':1}");
        QCOMPARE(a.pending().value(0)["t"].toString(), QString("error"));
        a.send("{'t':'restore','row':'output','ch':1,'pair':1,'level':1,'pan':1}");
        QCOMPARE(a.pending().value(0)["t"].toString(), QString("error"));
    }

    void names()
    {
        Rig rig;
        TestClient a(rig.path), b(rig.path);
        a.hello();
        b.hello();
        const auto named = [](const QString &name) {
            return QJsonObject{ { "t", "name" }, { "row", "input" }, { "ch", 1 }, { "v", name },
                                { "ack", 0 } };
        };
        const QString original =
            QString::fromStdString(rig.engine.mixer().layout().inputs[0].name);
        a.send("{'t':'name','row':'input','ch':1,'v':'Vox'}");
        QCOMPARE(a.pending(), {});
        QCOMPARE(b.pending(), { named("Vox") });
        a.send("{'t':'name','row':'input','ch':1,'v':'  Vox '}"); // changes nothing
        QCOMPARE(a.pending(), { named("Vox") });
        QCOMPARE(b.pending(), {});
        a.send("{'t':'name','row':'input','ch':1,'v':''}");
        QCOMPARE(a.pending(), { named(original) });
        QCOMPARE(b.pending(), { named(original) });
        a.send("{'t':'name','row':'input','ch':99,'v':'x'}");
        QCOMPARE(a.pending().value(0)["t"].toString(), QString("error"));
    }

    void oneByteAtATime()
    {
        Rig rig;
        TestClient a(rig.path);
        for (const char byte : jsonFrame("{'t':'hello','v':2}")
                 + jsonFrame("{'t':'set','p':'/input/1/mute','v':1}")) {
            a.socket.write(&byte, 1);
            a.socket.flush();
            QCoreApplication::processEvents();
        }
        QCOMPARE(a.next()["t"].toString(), QString("state"));
        QTRY_COMPARE(rig.value("/input/1/mute"), 1.0);
    }

    void badMessagesKeepConnection()
    {
        Rig rig;
        TestClient a(rig.path);
        // Before hello everything else is refused.
        a.send("{'t':'set','p':'/input/1/mute','v':1}");
        QCOMPARE(a.next()["t"].toString(), QString("error"));
        QCOMPARE(rig.value("/input/1/mute"), 0.0);
        a.send("{nonsense");
        QCOMPARE(a.next()["t"].toString(), QString("error"));
        QCOMPARE(a.hello()["t"].toString(), QString("state"));

        a.send("{nonsense");
        QCOMPARE(a.next()["t"].toString(), QString("error"));
        a.send("{'t':'explode'}");
        QCOMPARE(a.next()["t"].toString(), QString("error"));
        a.send("{'t':'set','p':'/input/27/mute','v':1}");
        QCOMPARE(a.next()["t"].toString(), QString("error"));
        a.socket.write(encodeFrame(FrameType(9), "{}"));
        QCOMPARE(a.next()["t"].toString(), QString("error"));
        QVERIFY(a.connected());
        a.send("{'t':'set','p':'/input/1/mute','v':1}");
        QCOMPARE(a.pending(), {});
        QCOMPARE(rig.value("/input/1/mute"), 1.0);
    }

    void unsupportedVersionCloses()
    {
        Rig rig;
        TestClient a(rig.path);
        a.send("{'t':'hello','v':3}");
        a.send("{'t':'hello','v':2}"); // too late
        const QJsonObject answer = a.next();
        QCOMPARE(answer["t"].toString(), QString("error"));
        QCOMPARE(answer["version"].toInt(), kProtocolVersion);
        QTRY_VERIFY(!a.connected());
        QVERIFY(a.inbox.isEmpty());
    }

    void oversizedFrameClosesOnlyThatClient()
    {
        Rig rig;
        TestClient a(rig.path), b(rig.path);
        a.hello();
        b.hello();
        a.socket.write(QByteArray("\x01\xff\xff\xff\xff", 5));
        QTRY_VERIFY(!a.connected());
        QCOMPARE(b.pending(), {});
        QVERIFY(b.connected());
        QTRY_COMPARE(rig.server.findChildren<QLocalSocket *>().size(), 1);
    }

    void lastWordsCount() // of a client that closes at once
    {
        Rig rig;
        {
            DeafClient a(rig.path);
            a.write(jsonFrame("{'t':'hello','v':2}")
                    + jsonFrame("{'t':'set','p':'/input/1/mute','v':1}"));
        }
        QTRY_COMPARE(rig.value("/input/1/mute"), 1.0);
        QTRY_COMPARE(rig.server.findChildren<QLocalSocket *>().size(), 0);
    }

    void metersOnlyWhileWanted()
    {
        Rig rig;
        TestClient a(rig.path);
        a.hello();
        QTest::qWait(60);
        QCOMPARE(rig.card.meterReads, 0);

        a.send("{'t':'meters','on':true}");
        QTRY_VERIFY(a.meterFrames >= 3);
        QCOMPARE(a.lastMeters.size(), kStrips * 9);
        a.send("{'t':'meters','on':false}");
        a.pending();
        int reads = rig.card.meterReads;
        QTest::qWait(60);
        QCOMPARE(rig.card.meterReads, reads);

        a.send("{'t':'meters','on':true}");
        QTRY_VERIFY(rig.card.meterReads > reads);
        rig.card.setPresent(false);
        reads = rig.card.meterReads;
        QTest::qWait(60);
        QCOMPARE(rig.card.meterReads, reads);
        rig.card.setPresent(true);
        QTRY_VERIFY(rig.card.meterReads > reads);

        a.socket.disconnectFromServer();
        QTRY_COMPARE(rig.server.findChildren<QLocalSocket *>().size(), 0);
        reads = rig.card.meterReads;
        QTest::qWait(60);
        QCOMPARE(rig.card.meterReads, reads);
    }

    void metersOfDeafClientAreDropped()
    {
        Rig rig;
        TestClient a(rig.path);
        a.hello();
        DeafClient deaf(rig.path);
        deaf.write(jsonFrame("{'t':'hello','v':2}") + jsonFrame("{'t':'meters','on':true}"));
        QTRY_COMPARE(rig.server.findChildren<QLocalSocket *>().size(), 2);
        QLocalSocket *socket = rig.newestSocket();
        for (int i = 0; i < 100 && socket->bytesToWrite() <= 256 * 1024; ++i) {
            a.send("{'t':'readCard'}"); // sends a whole state to everyone
            a.pending();
        }
        const qint64 queued = socket->bytesToWrite();
        QVERIFY(queued > 256 * 1024);

        a.send("{'t':'meters','on':true}");
        QTRY_VERIFY(a.meterFrames >= 5);
        QCOMPARE(socket->bytesToWrite(), queued);

        // Once it reads again, it gets meters again.
        FrameReader reader;
        int meters = 0;
        QTRY_VERIFY([&] {
            char data[65536];
            for (ssize_t n; (n = ::read(deaf.fd, data, sizeof data)) > 0;)
                reader.append(QByteArrayView(data, n));
            while (const auto frame = reader.next())
                meters += frame->type == quint8(FrameType::Meters);
            return meters >= 3 && socket->bytesToWrite() == 0;
        }());
    }

    void deafClientIsDisconnectedInTheEnd()
    {
        Rig rig;
        TestClient a(rig.path);
        a.hello();
        DeafClient deaf(rig.path);
        deaf.write(jsonFrame("{'t':'hello','v':2}"));
        QTRY_COMPARE(rig.server.findChildren<QLocalSocket *>().size(), 2);
        qint64 most = 0;
        for (int i = 0; i < 2000 && rig.server.findChildren<QLocalSocket *>().size() == 2; ++i) {
            most = std::max(most, rig.newestSocket()->bytesToWrite());
            for (int n = 0; n < 5; ++n)
                a.send("{'t':'readCard'}");
            a.pending();
        }
        QCOMPARE(rig.server.findChildren<QLocalSocket *>().size(), 1);
        QVERIFY(most > 7 * 1024 * 1024);
        QVERIFY(most <= 8 * 1024 * 1024);
        QVERIFY(a.connected());
    }

    void floodDoesNotStarveOthers()
    {
        Rig rig;
        DeafClient flood(rig.path); // the first to connect is served first
        flood.write(jsonFrame("{'t':'hello','v':2}"));
        QTRY_COMPARE(rig.server.findChildren<QLocalSocket *>().size(), 1);
        TestClient b(rig.path);
        b.hello();

        // As much as the kernel takes at once.
        const auto value = [](int n) { return QByteArray::number(n / 100000.0, 'f', 5); };
        QByteArray sets;
        for (int n = 1; n <= 20000; ++n)
            sets += jsonFrame("{'t':'set','p':'/input/1/send/1/level','v':" + value(n) + "}");
        const int sent = int(flood.write(sets) / (sets.size() / 20000));
        QVERIFY(sent > 1000);

        b.send("{'t':'set','p':'/input/3/send/1/level','v':1}");
        b.socket.flush();
        while (rig.card.readGain(2, 0) != 32768)
            QCoreApplication::processEvents();
        QVERIFY(rig.value("/input/1/send/1/level") < value(sent).toDouble()); // still busy
        QTRY_COMPARE(rig.value("/input/1/send/1/level"), value(sent).toDouble());
    }

    void slowRequestsDoNotStarveOthers()
    {
        Rig rig;
        DeafClient flood(rig.path);
        flood.write(jsonFrame("{'t':'hello','v':2}"));
        QTRY_COMPARE(rig.server.findChildren<QLocalSocket *>().size(), 1);
        TestClient b(rig.path);
        b.hello();

        int resets = 0;
        connect(&rig.engine, &Engine::reset, this, [&] { ++resets; });
        flood.write(jsonFrame("{'t':'readCard'}").repeated(100));
        b.send("{'t':'set','p':'/input/3/mute','v':1}");
        b.socket.flush();
        int before = -1;
        connect(&rig.engine, &Engine::changed, this, [&] { before = resets; });
        QTRY_COMPARE(resets, 100);
        QVERIFY(before >= 0);
        QVERIFY2(before < 10, qPrintable(QString::number(before)));
    }

    void clientsThatLeaveInTheMiddle()
    {
        Rig rig;
        for (int i = 0; i < 20; ++i) {
            DeafClient flood(rig.path);
            QByteArray data = jsonFrame("{'t':'hello','v':2}");
            for (int n = 0; n < 2000; ++n)
                data += jsonFrame("{'t':'set','p':'/input/1/mute','v':1.5}"); // each is corrected
            flood.write(data);
            QTest::qWait(i % 4);
        }
        QTRY_COMPARE(rig.server.findChildren<QLocalSocket *>().size(), 0);
    }

    void resetSendsState()
    {
        Rig rig;
        TestClient a(rig.path);
        a.hello();
        rig.card.setSpeed(Speed::Double);
        QList<QJsonObject> messages = a.pending();
        QVERIFY(!messages.isEmpty());
        const QJsonObject state = messages.last();
        QCOMPARE(state["t"].toString(), QString("state"));
        QCOMPARE(state["card"]["speed"].toString(), QString("double"));
        QCOMPARE(state["layout"]["inputs"].toArray().size(), 14);

        a.send("{'t':'readCard','g':2}");
        messages = a.pending();
        QCOMPARE(messages.size(), 1);
        QCOMPARE(messages[0]["t"].toString(), QString("state"));
    }

    void statusFollowsCard()
    {
        Rig rig;
        TestClient a(rig.path);
        a.hello();
        rig.card.setPresent(false);
        const QJsonObject gone = a.pending().value(0);
        QCOMPARE(gone["t"].toString(), QString("status"));
        QCOMPARE(gone["present"].toBool(true), false);
        QCOMPARE(gone["speed"].toString(), QString("single"));
        QVERIFY(gone["warnings"].isArray());
        a.send("{'t':'readCard'}");
        QCOMPARE(a.pending().value(0)["t"].toString(), QString("error"));
        rig.card.setPresent(true);
        QCOMPARE(a.pending().last()["present"].toBool(), true);
    }

    // --- No card

    void cardAppearsLater()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("test.sock");
        int attempts = 0;
        bool available = false;
        QString reason = "No card";
        SimCard *card = nullptr;
        Service service(
            [&](QString *error) -> std::unique_ptr<CardBackend> {
                ++attempts;
                if (!available) {
                    *error = reason;
                    return nullptr;
                }
                auto sim = std::make_unique<SimCard>();
                card = sim.get();
                return sim;
            },
            dir.path(), [] { return false; }, 50);
        QString error;
        QVERIFY(service.listen(path, &error));
        service.start();
        QCOMPARE(attempts, 1);

        TestClient a(path);
        QCOMPARE(a.hello(),
                 QJsonDocument::fromJson(
                     quoted("{'t':'state','v':2,'g':0,'ack':0,'card':{'present':false,'name':''},"
                            "'layout':{'inputs':[],'playbacks':[],'outputs':[]},'names':{},"
                            "'values':{},'warnings':['No card']}"))
                     .object());
        for (const char *change : { "{'t':'set','p':'/input/1/mute','v':1,'n':1}",
                                    "{'t':'cell','row':'input','ch':1,'out':1,'v':1,'n':2}",
                                    "{'t':'name','row':'input','ch':1,'v':'Vox','n':3}",
                                    "{'t':'readCard','n':4}" }) {
            a.send(change);
            QCOMPARE(a.next()["t"].toString(), QString("error"));
        }
        a.send("{'t':'meters','on':true}"); // for when there is one

        // Only a new reason is news.
        reason = "No permission";
        QCOMPARE(a.next(), QJsonDocument::fromJson(
                               quoted("{'t':'status','present':false,'warnings':['No permission']}"))
                               .object());
        const int before = attempts;
        QTRY_VERIFY(attempts >= before + 2);
        QCOMPARE(a.pending(), {});

        available = true;
        const QJsonObject state = a.next();
        QCOMPARE(state["t"].toString(), QString("state"));
        QCOMPARE(state["ack"].toInt(), 4);
        QCOMPARE(state["card"]["present"].toBool(), true);
        QCOMPARE(state["layout"]["inputs"].toArray().size(), 26);
        QTRY_VERIFY(a.meterFrames > 0);
        a.send("{'t':'set','p':'/input/1/send/1/level','v':1}");
        QTRY_COMPARE(card->readGain(0, 0), std::optional(32768));
        const int opened = attempts;
        QTest::qWait(120);
        QCOMPARE(attempts, opened); // no more looking
    }

    // --- Socket file

    void socketIsPrivate()
    {
        Rig rig;
        struct stat info{};
        QCOMPARE(::stat(QFile::encodeName(rig.path).constData(), &info), 0);
        QVERIFY(S_ISSOCK(info.st_mode));
        QCOMPARE(info.st_mode & 077, mode_t(0));
    }

    void claimSocket()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("x.sock");
        QString error;
        {
            SocketClaim first, second;
            QCOMPARE(first.claim(path, &error), SocketClaim::Ok);
            // Not listening yet, but it will.
            QCOMPARE(second.claim(path, &error), SocketClaim::InUse);
        }
        makeDeadSocket(path);
        SocketClaim third;
        QCOMPARE(third.claim(path, &error), SocketClaim::Ok);
        QVERIFY(!QFile::exists(path));

        // Anything that is not a socket stays.
        const QString other = dir.filePath("notes.txt");
        QFile file(other);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.close();
        SocketClaim fourth;
        QCOMPARE(fourth.claim(other, &error), SocketClaim::Failed);
        QVERIFY(!error.isEmpty());
        QVERIFY(QFile::exists(other));

        SocketClaim fifth;
        QCOMPARE(fifth.claim(dir.filePath(QString(200, 'x')), &error), SocketClaim::Failed);
    }

    // --- The program

    void replacesDeadSocketAndRefusesSecondService()
    {
        QTemporaryDir dir;
        Daemon first(dir);
        makeDeadSocket(first.socketPath);
        first.start();
        TestClient a(first.socketPath);
        QTRY_VERIFY([&] {
            if (a.socket.state() == QLocalSocket::UnconnectedState)
                a.socket.connectToServer(first.socketPath);
            return a.connected();
        }());
        const QJsonObject state = a.hello();
        QCOMPARE(state["layout"]["inputs"].toArray().size(), 26);

        Daemon second(dir);
        second.start();
        QVERIFY(second.finished());
        QCOMPARE(second.process.exitStatus(), QProcess::NormalExit);
        QCOMPARE(second.process.exitCode(), 3);
        QVERIFY(!second.process.readAllStandardError().isEmpty());
        QCOMPARE(a.pending(), {}); // the first one still answers
    }

    void signalsSaveAndExit_data()
    {
        QTest::addColumn<int>("signal");
        QTest::newRow("SIGTERM") << SIGTERM;
        QTest::newRow("SIGINT") << SIGINT;
    }
    void signalsSaveAndExit()
    {
        QFETCH(int, signal);
        QTemporaryDir dir;
        Daemon service(dir);
        service.start();
        QTRY_VERIFY(QFile::exists(service.socketPath));
        TestClient a(service.socketPath);
        a.hello();
        a.send("{'t':'name','row':'input','ch':1,'v':'Vox'}");
        a.pending();
        QCOMPARE(::kill(pid_t(service.process.processId()), signal), 0);
        QVERIFY(service.finished());
        QCOMPARE(service.process.exitStatus(), QProcess::NormalExit);
        QCOMPARE(service.process.exitCode(), 0);
        QCOMPARE(service.process.readAllStandardError().trimmed().split('\n').size(), 3);
        QVERIFY(!QFile::exists(service.socketPath));

        QFile saved(Store(service.configDir).path("sim-9652"));
        QVERIFY(saved.open(QIODevice::ReadOnly));
        QVERIFY(saved.readAll().contains("Vox"));
    }

    // --- hdspmixerd --stop. It gets a socket of ours each time.

    void stop()
    {
        QTemporaryDir dir, otherDir;
        Daemon service(dir), other(otherDir);
        service.start();
        other.start();
        QTRY_VERIFY(QFile::exists(service.socketPath) && QFile::exists(other.socketPath));
        TestClient a(service.socketPath);
        a.hello();
        a.send("{'t':'name','row':'input','ch':1,'v':'Vox'}");
        a.pending();

        QProcess stop;
        stop.start(HDSPMIXERD_PATH, { "--stop", "--socket", service.socketPath });
        // Our own process has to be waited for before it is gone.
        QVERIFY(service.finished());
        QVERIFY(stop.waitForFinished(6000));
        QCOMPARE(stop.exitCode(), 0);
        QCOMPARE(service.process.exitStatus(), QProcess::NormalExit);
        QCOMPARE(service.process.exitCode(), 0);
        QVERIFY(!QFile::exists(service.socketPath));
        QVERIFY(QTest::qWaitFor([&] { return !a.connected(); }));
        QFile saved(Store(service.configDir).path("sim-9652"));
        QVERIFY(saved.open(QIODevice::ReadOnly));
        QVERIFY(saved.readAll().contains("Vox"));
        QCOMPARE(other.process.state(), QProcess::Running);

        // Again: there is nothing to do, and it says so.
        stop.start(HDSPMIXERD_PATH, { "--stop", "--socket", service.socketPath });
        QVERIFY(stop.waitForFinished(6000));
        QCOMPARE(stop.exitCode(), 0);
        QVERIFY(stop.readAllStandardError().contains("No mixer service"));
    }

    // Whatever else listens there is not ours to stop.
    void stopLeavesOtherProgramsAlone()
    {
        QTemporaryDir dir;
        QLocalServer server; // this very program
        QVERIFY(server.listen(dir.filePath("s.sock")));
        QProcess stop;
        stop.start(HDSPMIXERD_PATH, { "--stop", "--socket", dir.filePath("s.sock") });
        QVERIFY(stop.waitForFinished(6000));
        QCOMPARE(stop.exitCode(), 1);
        QVERIFY(stop.readAllStandardError().contains("not a mixer service"));
    }

    // It listens, but takes no connections: its queue is full.
    void stopWhenTheServiceIsBusy()
    {
        QTemporaryDir dir;
        const QByteArray path = QFile::encodeName(dir.filePath("s.sock"));
        sockaddr_un address{};
        address.sun_family = AF_UNIX;
        qstrncpy(address.sun_path, path.constData(), sizeof address.sun_path);
        const auto *const name = reinterpret_cast<const sockaddr *>(&address);
        std::vector<int> sockets;
        const auto open = [&] {
            sockets.push_back(::socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0));
            return sockets.back();
        };
        const auto closeAll = qScopeGuard([&] {
            for (int fd : sockets)
                ::close(fd);
        });
        const int listener = open();
        QCOMPARE(::bind(listener, name, sizeof address), 0);
        QCOMPARE(::listen(listener, 0), 0);
        int error = 0;
        for (int i = 0; i < 10 && error == 0; ++i)
            error = ::connect(open(), name, sizeof address) == 0 ? 0 : errno;
        QCOMPARE(error, EAGAIN);

        QProcess stop;
        stop.start(HDSPMIXERD_PATH, { "--stop", "--socket", dir.filePath("s.sock") });
        QVERIFY(stop.waitForFinished(6000));
        QCOMPARE(stop.exitCode(), 1);
        const QByteArray said = stop.readAllStandardError();
        QVERIFY2(said.contains("is busy and did not answer"), said.constData());
    }

    void simulationHasItsOwnPlaces()
    {
        QTemporaryDir dir;
        QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
        for (const char *name : { "run", "config" })
            QVERIFY(QDir(dir.path()).mkdir(name));
        QFile::setPermissions(dir.filePath("run"), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        environment.insert("XDG_RUNTIME_DIR", dir.filePath("run"));
        environment.insert("XDG_CONFIG_HOME", dir.filePath("config"));
        QProcess sim, usual, stop;
        for (QProcess *process : { &sim, &usual, &stop })
            process->setProcessEnvironment(environment);
        const QString simSocket = dir.filePath("run/hdspmixer-ng-sim.sock");
        const QString usualSocket = dir.filePath("run/hdspmixer-ng.sock");
        sim.start(HDSPMIXERD_PATH, { "--sim" });
        // In the place of the one for the real card
        usual.start(HDSPMIXERD_PATH, { "--card", "sim", "--socket", usualSocket });
        QTRY_VERIFY(QFile::exists(simSocket) && QFile::exists(usualSocket));
        stop.start(HDSPMIXERD_PATH, { "--stop", "--sim" });
        QVERIFY(sim.waitForFinished(6000));
        QVERIFY(stop.waitForFinished(6000));
        QCOMPARE(stop.exitCode(), 0);
        QCOMPARE(usual.state(), QProcess::Running);
        stop.start(HDSPMIXERD_PATH, { "--stop" });
        QVERIFY(usual.waitForFinished(6000));
        QVERIFY(stop.waitForFinished(6000));
        QCOMPARE(stop.exitCode(), 0);

        stop.start(HDSPMIXERD_PATH, { "--sim", "--card", "alsa", "--stop" }); // which one?
        QVERIFY(stop.waitForFinished(6000));
        QCOMPARE(stop.exitCode(), 1);
    }

    void logFile()
    {
        QTemporaryDir dir;
        const QString log = dir.filePath("state/service.log");
        Daemon service(dir);
        service.extra = { "--log", log };
        service.start();
        QTRY_VERIFY(QFile::exists(service.socketPath));
        service.process.terminate();
        QVERIFY(service.finished());
        QCOMPARE(service.process.readAllStandardError(), QByteArray());
        QFile file(log);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QByteArray text = file.readAll();
        QVERIFY2(text.contains("started on") && text.endsWith("stopped\n"), text.constData());
    }

    void logFileThatCannotBeWritten()
    {
        QTemporaryDir dir;
        Daemon service(dir);
        service.extra = { "--log", "/proc/no/such.log" };
        service.start();
        QTRY_VERIFY(QFile::exists(service.socketPath)); // it works all the same
        service.process.terminate();
        QVERIFY(service.finished());
        QVERIFY(service.process.readAllStandardError().contains("such.log"));
    }

    void logDoesNotGrowForever()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("service.log"), old = path + ".old";
        const int out = ::dup(STDOUT_FILENO), err = ::dup(STDERR_FILENO);
        const auto size = [](const QString &file) { return QFileInfo(file).size(); };
        qint64 first = 0, second = 0, third = 0, oldSize = 0;
        {
            LogFile log(path, 1000);
            const bool ok = log.open();
            for (int i = 0; i < 100; ++i)
                std::fprintf(stderr, "a line of text\n");
            first = size(path);
            log.check();
            second = size(path);
            oldSize = size(old);
            std::fprintf(stderr, "and on\n");
            log.check(); // not full
            third = size(path);
            ::dup2(out, STDOUT_FILENO);
            ::dup2(err, STDERR_FILENO);
            QVERIFY(ok);
        }
        ::close(out);
        ::close(err);
        QCOMPARE(first, 1500);
        QCOMPARE(second, 0);
        QCOMPARE(oldSize, 1500);
        QCOMPARE(third, 7);
    }

    void failedSaveIsLogged()
    {
        QTemporaryDir dir;
        Daemon service(dir);
        QFile file(service.configDir); // where the directory should be
        QVERIFY(file.open(QIODevice::WriteOnly));
        service.start();
        QTRY_VERIFY(QFile::exists(service.socketPath));
        TestClient a(service.socketPath);
        a.hello();
        a.send("{'t':'name','row':'input','ch':1,'v':'Vox'}");
        a.pending();
        service.process.terminate();
        QVERIFY(service.finished());
        QCOMPARE(service.process.exitCode(), 0);
        QVERIFY(service.process.readAllStandardError().contains("could not be saved"));
    }

    void badOptionsExit()
    {
        QTemporaryDir dir;
        QProcess process;
        process.start(HDSPMIXERD_PATH, { "--card", "toaster", "--socket", dir.filePath("s"),
                                         "--config", dir.path() });
        QVERIFY(process.waitForFinished(5000));
        QCOMPARE(process.exitCode(), 1);
        QVERIFY(process.readAllStandardError().contains("toaster"));
        for (const char *option : { "--help", "--version" }) {
            process.start(HDSPMIXERD_PATH, { "--card", "sim", option });
            QVERIFY(process.waitForFinished(5000));
            QCOMPARE(process.exitCode(), 0);
            QVERIFY(!process.readAllStandardOutput().isEmpty());
        }
    }
};

QTEST_GUILESS_MAIN(TestServer)
#include "tst_server.moc"
