// SPDX-License-Identifier: GPL-2.0-or-later
#include "card/sim_card.h"
#include "fake_mappings.h"
#include "ipc/frame.h"
#include "ipc/messages.h"
#include "service/engine.h"
#include "service/log_file.h"
#include "service/server.h"
#include "service/service.h"
#include "service/store.h"

#include <QElapsedTimer>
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
    bool failReads = false;
    std::optional<int> readGain(int src, int dst) override
    {
        return failReads ? std::nullopt : SimCard::readGain(src, dst);
    }
    bool noLayout = false; // at a speed without one
    Speed speed() const override { return noLayout ? Speed::Quad : SimCard::speed(); }
    void setNoLayout(bool on)
    {
        noLayout = on;
        emit speedChanged();
    }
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
    static const QByteArray changing[] = { "'set'", "'cell'", "'restore'", "'hold'", "'name'", "'role'",
                                           "'talkInput'", "'group'", "'snapshot'", "'undo'",
                                           "'redo'", "'midiLearn'" };
    for (const QByteArray &type : changing)
        if (json.startsWith("{'t':" + type) && !json.contains("'g':"))
            json.insert(json.lastIndexOf('}'), ",'g':1");
    return encodeFrame(FrameType::Json, quoted(json));
}

struct TestClient {
    QLocalSocket socket;
    FrameReader reader;
    QList<QJsonObject> inbox;
    QList<QJsonObject> histories; // apart, because they come along with most edits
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
                const QJsonObject message = QJsonDocument::fromJson(frame->payload).object();
                (message["t"] == "history" ? histories : inbox).append(message);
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
        send("{'t':'hello','v':7}");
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
    // The same without a message that the service cannot understand, which would end
    // this client's talkback.
    QList<QJsonObject> beforeState()
    {
        send("{'t':'hello','v':7}");
        return untilState();
    }
    QList<QJsonObject> untilState()
    {
        QList<QJsonObject> before;
        for (;;) {
            const QJsonObject message = next();
            if (message.isEmpty() || message["t"] == "state")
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
    bool talks() const { return value("/talkback/on") == 1.0; }
    // The microphone is input 26 and goes to outputs 25 and 26, but only on talkback.
    void setUpTalkback()
    {
        engine.setTalkInput(25);
        engine.setRole(12, Role::Phones1);
        engine.setRole(0, Role::Main);
    }
    bool micIsOpen() { return card.readGain(25, 24) != 0; }
    // The service's end of the newest connection.
    QLocalSocket *newestSocket() const { return server.findChildren<QLocalSocket *>().last(); }
};

const QByteArray kTalk = "{'t':'set','p':'/talkback/on','v':1}";
const QByteArray kTalkAtDouble = "{'t':'set','p':'/talkback/on','v':1,'g':2}";
const QByteArray kStopTalking = "{'t':'set','p':'/talkback/on','v':0}";

QJsonObject object(const QByteArray &json)
{
    return QJsonDocument::fromJson(quoted(json)).object();
}

// Without the members that only come with an event.
QJsonObject body(QJsonObject event)
{
    event.remove("t");
    event.remove("ack");
    return event;
}

QByteArray snapshotSlots(const QByteArray &first = "{'filled':false,'name':'Snapshot 1'}")
{
    QByteArray json = "[" + first;
    for (int slot = 2; slot <= 8; ++slot)
        json += ",{'filled':false,'name':'Snapshot " + QByteArray::number(slot) + "'}";
    return json + "]";
}

// The members of a state for roles, groups, snapshots and history, if there are none.
QByteArray nothingSet()
{
    return "'roles':{'main':0,'speakerB':0,'phones':[0,0,0,0],'talkInput':0},"
           "'groups':{'fader':[[],[],[],[]],'mute':[[],[],[],[]],'solo':[[],[],[],[]]},"
           "'snapshots':{'slots':" + snapshotSlots() + ",'active':0,'modified':false},"
           "'history':{'undo':false,'redo':false},"
           "'midi':{'problem':'MIDI is switched off.','devices':[],'mappings':[]},"
           "'osc':{'on':false,'interface':'','network':'','port':8000,'any':false,'pickup':'untold',"
           "'devices':[],'state':'off','at':'','problem':'','heard':false,'strangers':[],'choices':[]},"
           "'web':{'on':false,'interface':'','network':'','port':8480,'state':'off','at':'','problem':'',"
           "'choices':[],'browsers':[],'waiting':[]},"
           "'cardSettings':{'controls':[],'kept':[],'problem':''}";
}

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
            "{'t':'hello','v':7}",
            "{'g':3,'p':'/input/1/send/2/level','t':'set','v':0.1}",
            "{'ch':1,'g':3,'out':26,'row':'input','t':'cell','v':2}",
            "{'ch':3,'g':3,'row':'output','t':'name','v':'Vox'}",
            "{'on':true,'t':'meters'}",
            "{'ch':5,'g':3,'level':0.7,'pair':13,'pan':0.2,'row':'playback','t':'restore'}",
            "{'ch':5,'g':3,'level':0,'n':8,'pair':1,'pan':0.2,'partnerPan':0,'row':'input','t':'restore'}",
            "{'g':3,'n':7,'p':'/input/1/mute','t':'set','v':1}",
            "{'ch':1,'g':3,'n':9007199254740991,'out':26,'row':'input','t':'cell','v':2}",
            "{'ch':3,'g':3,'n':1,'row':'output','t':'name','v':'Vox'}",
            "{'e':5,'g':3,'p':'/input/1/mute','t':'set','v':1}",
            "{'ch':1,'e':5,'g':3,'out':26,'row':'input','t':'cell','v':2}",
            "{'ch':5,'e':5,'g':3,'level':0.7,'pair':13,'pan':0.2,'row':'playback','t':'restore'}",
            "{'e':5,'g':3,'n':1,'p':'/input/1/send/1/level','t':'hold','v':0.5}",
            "{'g':3,'n':1,'pair':1,'role':'main','t':'role'}",
            "{'g':3,'pair':2,'role':'none','t':'role'}",
            "{'g':3,'pair':2,'role':'speakerB','t':'role'}",
            "{'g':3,'pair':2,'role':'phones1','t':'role'}",
            "{'g':3,'pair':2,'role':'phones4','t':'role'}",
            "{'ch':26,'g':3,'n':1,'t':'talkInput'}",
            "{'ch':0,'g':3,'t':'talkInput'}",
            "{'ch':3,'g':3,'group':1,'kind':'fader','n':1,'on':true,'row':'input','t':'group'}",
            "{'ch':3,'g':3,'group':4,'kind':'mute','on':false,'row':'playback','t':'group'}",
            "{'ch':3,'g':3,'group':4,'kind':'solo','on':false,'row':'playback','t':'group'}",
            "{'do':'store','g':3,'n':1,'slot':1,'t':'snapshot'}",
            "{'do':'recall','g':3,'slot':8,'t':'snapshot'}",
            "{'do':'clear','g':3,'slot':8,'t':'snapshot'}",
            "{'do':'rename','g':3,'name':'Tracking','slot':8,'t':'snapshot'}",
            "{'g':3,'n':1,'t':'undo'}",
            "{'g':3,'n':1,'t':'redo'}",
            "{'g':3,'n':1,'p':'/input/1/send/1/level','t':'midiLearn'}",
            "{'g':3,'p':'/snapshot/8/recall','t':'midiLearn'}",
            "{'n':1,'t':'midiCancel'}",
            "{'button':'toggle','channel':16,'device':'Box','encoder':'signBitReversed','id':3,"
            "'number':127,'pickup':'jump','t':'midiEdit','target':'/undo','type':'cc'}",
            "{'button':'follow','channel':1,'device':'Box','encoder':'absolute','id':3,'n':1,"
            "'pickup':'soft','t':'midiEdit','target':'/input/adat1.3/mute','type':'pitchbend'}",
            "{'id':3,'n':1,'t':'midiRemove'}",
            "{'device':'Box','n':1,'on':false,'t':'midiFeedback'}",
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
        for (const char *bad : { "1.5", "1e300" })
            QTest::addRow("version %s", bad) << QByteArray("{'t':'hello','v':" + QByteArray(bad) + "}");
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
        for (const char *bad : { "'p':'/input/1/mute'", "'v':1", "'p':'/input/0/mute','v':1", "'p':'','v':1",
                                 "'p':1,'v':1", "'p':'/input/1/mute','v':'1'",
                                 "'p':'/input/1/mute','v':1e999",
                                 "'path':'/input/1/mute','value':1" })
            QTest::addRow("hold %s", bad) << QByteArray("{'t':'hold','e':1,'g':1," + QByteArray(bad) + "}");
        for (const char *bad : { "'g':1", "'g':1,'e':0", "'g':1,'e':'1'", "'g':1,'e':-1", "'e':1" })
            QTest::addRow("hold with %s", bad)
                << QByteArray("{'t':'hold','p':'/input/1/mute','v':1," + QByteArray(bad) + "}");
        QTest::newRow("bad row") << QByteArray("{'t':'name','row':'bus','ch':1,'v':'x','g':1}");
        QTest::newRow("name is a number") << QByteArray("{'t':'name','row':'input','ch':1,'v':1,'g':1}");
        QTest::newRow("n is text") << QByteArray("{'t':'undo','n':'1','g':1}");
        QTest::newRow("n is null") << QByteArray("{'t':'undo','n':null,'g':1}");
        QTest::newRow("n is negative") << QByteArray("{'t':'undo','n':-1,'g':1}");
        QTest::newRow("n is a fraction") << QByteArray("{'t':'undo','n':1.5,'g':1}");
        QTest::newRow("n is huge") << QByteArray("{'t':'undo','n':1e300,'g':1}");
        QTest::newRow("no g") << QByteArray("{'t':'undo','n':1}");
        QTest::newRow("g is text") << QByteArray("{'t':'undo','g':'1'}");
        QTest::newRow("g is negative") << QByteArray("{'t':'undo','g':-1}");
        QTest::newRow("g is a fraction") << QByteArray("{'t':'undo','g':1.5}");
        QTest::newRow("g is huge") << QByteArray("{'t':'undo','g':1e300}");
        for (const char *bad : { "-1", "1.5", "'1'", "null", "1e300", "9007199254740992" })
            for (const char *request : { "'set','p':'/input/1/mute','v':1",
                                         "'cell','row':'input','ch':1,'out':1,'v':1",
                                         "'restore','row':'input','ch':1,'pair':1,'level':1,'pan':1" })
                QTest::newRow("e " + QByteArray(bad) + ' ' + request)
                    << QByteArray("{'t':" + QByteArray(request) + ",'g':1,'e':" + bad + "}");
        for (const char *bad : {
                 "'role','pair':0,'role':'main'", "'role','pair':1.5,'role':'main'",
                 "'role','role':'main'", "'role','pair':1", "'role','pair':1,'role':'Main'",
                 "'role','pair':1,'role':''", "'role','pair':1,'role':1",
                 "'role','pair':1,'role':'phones5'",
                 "'talkInput'", "'talkInput','ch':-1", "'talkInput','ch':'1'", "'talkInput','ch':null",
                 "'group','kind':'pan','group':1,'row':'input','ch':1,'on':true",
                 "'group','group':1,'row':'input','ch':1,'on':true",
                 "'group','kind':'fader','group':0,'row':'input','ch':1,'on':true",
                 "'group','kind':'fader','group':5,'row':'input','ch':1,'on':true",
                 "'group','kind':'fader','group':1,'row':'bus','ch':1,'on':true",
                 "'group','kind':'fader','group':1,'row':'input','ch':0,'on':true",
                 "'group','kind':'fader','group':1,'row':'input','ch':1,'on':1",
                 "'group','kind':'fader','group':1,'row':'input','ch':1",
                 "'snapshot','slot':0,'do':'store'", "'snapshot','slot':9,'do':'store'",
                 "'snapshot','do':'store'", "'snapshot','slot':1", "'snapshot','slot':1,'do':'eat'",
                 "'snapshot','slot':1,'do':'rename'", "'snapshot','slot':1,'do':'rename','name':1" })
            QTest::newRow(bad) << QByteArray("{'t':" + QByteArray(bad) + ",'g':1}");
        for (const char *bad : { "1.5", "2147483648", "1e300" })
            for (const char *request : { "'cell','row':'input','ch':#,'out':1,'v':1",
                                         "'cell','row':'input','ch':1,'out':#,'v':1",
                                         "'restore','row':'input','ch':#,'pair':1,'level':1,'pan':1",
                                         "'restore','row':'input','ch':1,'pair':#,'level':1,'pan':1",
                                         "'name','row':'input','ch':#,'v':'x'",
                                         "'role','pair':#,'role':'main'", "'talkInput','ch':#",
                                         "'group','kind':'fader','group':#,'row':'input','ch':1,'on':true",
                                         "'group','kind':'fader','group':1,'row':'input','ch':#,'on':true",
                                         "'snapshot','slot':#,'do':'store'" })
                QTest::addRow("whole number %s in %s", bad, request)
                    << QByteArray("{'t':" + QByteArray(request).replace('#', bad) + ",'g':1}");
        for (const char *type : { "'role','pair':1,'role':'main'", "'talkInput','ch':1", "'undo'",
                                  "'redo'", "'snapshot','slot':1,'do':'store'",
                                  "'group','kind':'fader','group':1,'row':'input','ch':1,'on':true" })
            QTest::addRow("no g %s", type) << QByteArray("{'t':" + QByteArray(type) + "}");
        const QByteArray mapping = "'midiEdit','id':1,'device':'Box','type':'cc','channel':1,"
                                   "'number':7,'target':'/undo'";
        const QByteArray longName(257, 'x');
        QTest::newRow("no g midiLearn") << QByteArray("{'t':'midiLearn','p':'/undo'}");
        for (const QByteArray &bad : QList<QByteArray>{
                 "'midiLearn'", "'midiLearn','p':1", "'midiLearn','p':'/input/0/mute'",
                 "'midiLearn','p':'/snapshot/9/recall'", "'midiRemove'", "'midiRemove','id':0",
                 "'midiRemove','id':1.5", "'midiRemove','id':'1'", "'midiRemove','id':1e300",
                 "'midiFeedback','device':'Box'", "'midiFeedback','device':'Box','on':1",
                 "'midiFeedback','device':'','on':true", "'midiFeedback','device':1,'on':true",
                 "'midiFeedback','device':'" + longName + "','on':true",
                 QByteArray(mapping).replace("'id':1", "'id':0"),
                 QByteArray(mapping).replace("'id':1,", ""),
                 QByteArray(mapping).replace("'Box'", "''"),
                 QByteArray(mapping).replace("Box", longName),
                 QByteArray(mapping).replace("/undo", longName),
                 QByteArray(mapping).replace("'cc'", "'sysex'"),
                 QByteArray(mapping).replace("'cc'", "'cc14'").replace("'number':7", "'number':32"),
                 QByteArray(mapping).replace("'channel':1", "'channel':0"),
                 QByteArray(mapping).replace("'channel':1", "'channel':17"),
                 QByteArray(mapping).replace("'number':7", "'number':128"),
                 QByteArray(mapping).replace("'number':7", "'number':nan"),
                 QByteArray(mapping).replace("'number':7", "'number':null"),
                 QByteArray(mapping).replace("'number':7,", ""), mapping + ",'pickup':'hard'",
                 mapping + ",'encoder':1", mapping + ",'button':null" })
            QTest::newRow(bad.left(200)) << QByteArray("{'t':" + bad + ",'g':1}");
        QTest::newRow("on is a number") << QByteArray("{'t':'meters','on':1}");
    }
    void badRequests()
    {
        QFETCH(QByteArray, json);
        QString error;
        Numbers numbers;
        QVERIFY(!parseRequest(quoted(json), &numbers, &error));
        QVERIFY(!error.isEmpty());

        // To the service it is an error as well, and nothing more.
        Rig rig;
        TestClient a(rig.path);
        const QJsonObject before = a.hello();
        a.socket.write(encodeFrame(FrameType::Json, quoted(json)));
        QCOMPARE(a.next()["t"].toString(), QString("error"));
        QJsonObject after = a.hello();
        after["ack"] = before["ack"];
        QCOMPARE(after, before);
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
            "{'ack':2,'main':1,'phones':[13,0,0,2],'speakerB':0,'t':'roles','talkInput':26}",
            "{'ack':2,'fader':[[['input',3],['output',1]],[],[],[]],'mute':[[],[['playback',26]],[],[]],"
            "'solo':[[],[],[],[['input',1]]],'t':'groups'}",
            "{'ack':2,'active':1,'modified':true,'slots':"
                + snapshotSlots("{'filled':true,'name':'Tracking'}") + ",'t':'snapshots'}",
            "{'ack':2,'active':0,'modified':false,'slots':" + snapshotSlots() + ",'t':'snapshots'}",
            "{'ack':2,'redo':false,'t':'history','undo':true}",
            "{'ack':2,'devices':[{'feedback':true,'name':'Box','output':false,'present':true}],"
            "'mappings':[{'button':'toggle','channel':1,'device':'Box','encoder':'absolute','id':3,"
            "'number':7,'p':'/input/3/mute','pickup':'soft','target':'/input/adat1.3/mute','type':'note'},"
            "{'button':'toggle','channel':1,'device':'Box','encoder':'absolute','id':4,"
            "'number':7,'pickup':'soft','target':'/input/gone.3/mute','type':'cc14'}],"
            "'problem':'','t':'midi'}",
            "{'ack':2,'how':'learned','id':3,'p':'/undo','t':'midiLearn'}",
            "{'ack':2,'how':'learning','oneWay':true,'p':'/input/1/send/1/level','t':'midiLearn'}",
            "{'ack':2,'how':'timedOut','p':'/input/1/send/1/level','t':'midiLearn'}",
            "{'ack':2,'p':'/input/1/send/1/level','pos':0.42,'t':'midiWait'}",
        };
        for (const QByteArray &json : events) {
            qint64 ack = -1;
            const auto event = parseEvent(quoted(json), &ack);
            QVERIFY2(event, json.constData());
            QCOMPARE(buildEvent(*event, ack), quoted(json));
        }
        for (const char *bad : { "", "{'t':'changed','c':[['/input/1/mute']]}",
                                 "{'t':'changed','c':[['/nowhere',1]]}", "{'t':'state','v':7}",
                                 "{'t':'roles','main':1,'speakerB':0,'phones':[0,0,0],'talkInput':0}",
                                 "{'t':'roles','main':-1,'speakerB':0,'phones':[0,0,0,0],'talkInput':0}",
                                 "{'t':'roles','main':1,'speakerB':0,'phones':[0,0,0,'1'],'talkInput':0}",
                                 "{'t':'roles','main':1,'speakerB':0,'phones':[0,0,0,0]}",
                                 "{'t':'groups','fader':[[],[],[],[]],'mute':[[],[],[],[]]}",
                                 "{'t':'groups','fader':[[],[],[]],'mute':[[],[],[],[]],'solo':[[],[],[],[]]}",
                                 "{'t':'groups','fader':[[],[],[],1],'mute':[[],[],[],[]],'solo':[[],[],[],[]]}",
                                 "{'t':'groups','fader':[[['input',0]],[],[],[]],'mute':[[],[],[],[]],'solo':[[],[],[],[]]}",
                                 "{'t':'groups','fader':[[['bus',1]],[],[],[]],'mute':[[],[],[],[]],'solo':[[],[],[],[]]}",
                                 "{'t':'snapshots','slots':[],'active':0,'modified':false}",
                                 "{'t':'midi','problem':'','devices':[]}",
                                 "{'t':'midi','problem':'','devices':[{'name':'Box'}],'mappings':[]}",
                                 "{'t':'midi','problem':'','devices':[],'mappings':[{'id':1}]}",
                                 "{'t':'midiLearn','p':'/undo','how':'learned'}",
                                 "{'t':'midiLearn','p':'/undo','how':'forgotten'}",
                                 "{'t':'midiWait','p':'/input/1/mute','pos':1.1}",
                                 "{'t':'midiWait','p':'/undo','pos':0.1}",
                                 "{'t':'history','undo':true}", "{'t':'history','undo':1,'redo':false}" })
            QVERIFY2(!parseEvent(quoted(bad)), bad);
        const QByteArray list = snapshotSlots();
        QVERIFY(parseEvent(quoted("{'t':'snapshots','slots':" + list + ",'active':8,'modified':false}")));
        for (const char *bad : { "'active':9,'modified':false", "'active':-1,'modified':false",
                                 "'modified':false", "'active':0" })
            QVERIFY2(!parseEvent(quoted("{'t':'snapshots','slots':" + list + "," + bad + "}")), bad);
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
            state.roles.main = 1;
            state.groups.members[1][2] = { { Row::Input, 4 } };
            state.snapshots.entries[7] = { "Live", true };
            state.snapshots.active = 7;
            state.history.redo = true;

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
            QVERIFY(parsed.roles == state.roles);
            QVERIFY(parsed.groups.members == state.groups.members);
            QCOMPARE(parsed.snapshots.entries[7].name, QString("Live"));
            QVERIFY(parsed.snapshots.entries[7].filled);
            QCOMPARE(parsed.snapshots.active, 7);
            QVERIFY(parsed.history.redo && !parsed.history.undo);
            for (const char *member : { "roles", "groups", "snapshots", "history", "midi" }) {
                QJsonObject json = QJsonDocument::fromJson(buildEvent(state)).object();
                json.remove(member);
                QVERIFY2(!parseEvent(QJsonDocument(json).toJson()), member);
            }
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
        state.midi.problem = "MIDI is switched off.";
        for (int slot = 0; slot < kSnapshotSlots; ++slot)
            state.snapshots.entries[size_t(slot)].name = QString("Snapshot %1").arg(slot + 1);
        const QByteArray json = buildEvent(state);
        QCOMPARE(QJsonDocument::fromJson(json).object(),
                 object("{'ack':0,'card':{'name':'','present':false},'g':0,'layout':{'inputs':[],"
                        "'outputs':[],'playbacks':[]},'names':{},'t':'state','v':7,"
                        "'values':{},'warnings':['No card'],"
                        + nothingSet() + "}"));
        const auto event = parseEvent(json);
        QVERIFY(event);
        QVERIFY(!std::get<State>(*event).card.type);
        QVERIFY(std::get<State>(*event).layout.inputs.empty());
        // Only an absent card may be unknown.
        QVERIFY(!parseEvent(QByteArray(json).replace("\"present\":false", "\"present\":true")));
    }

    // Said only of a card without: a service that says nothing means that all have.
    void stateTellsWhetherOutputsHaveRms()
    {
        State state;
        state.card = { CardType::Digiface, Speed::Single, {}, "Card", true };
        state.layout = *layoutFor(CardType::Digiface, Speed::Single);
        state.values = Mixer(state.layout).all();
        const auto card = [&] { return QJsonDocument::fromJson(buildEvent(state)).object()["card"].toObject(); };
        const auto parsed = [&] { return std::get<State>(parseEvent(buildEvent(state)).value()).card.outputRms; };
        QVERIFY(!card().contains("outputRms"));
        QVERIFY(parsed());
        state.card.outputRms = false;
        QCOMPARE(card()["outputRms"], QJsonValue(false));
        QVERIFY(!parsed());
    }

    void stateSaysWhatTheCardMeasures()
    {
        Rig rig;
        rig.card.setOutputRms(false);
        TestClient a(rig.path);
        QCOMPARE(a.hello()["card"].toObject()["outputRms"], QJsonValue(false));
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
        QCOMPARE(state["v"].toInt(), 7);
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
        for (int ch : { 0, 2 })
            rig.engine.setGroupMember(GroupKind::Solo, 0, Row::Input, ch, true);
        TestClient a(rig.path), b(rig.path);
        a.hello();
        b.hello();
        a.send("{'t':'set','p':'/input/1/solo','v':1}");
        QCOMPARE(a.pending(), { changed("[['/input/3/solo',1]]") });
        QCOMPARE(b.pending(), { changed("[['/input/1/solo',1],['/input/3/solo',1]]") });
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
        a.send("{'t':'undo','n':9}");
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

    // Gains that are read late replace values, but no channels.
    void layoutsAreNumbered()
    {
        Rig rig;
        TestClient a(rig.path);
        QCOMPARE(a.hello()["g"].toInt(), 1);
        const auto next = [&] {
            const QList<QJsonObject> messages = a.pending();
            return messages.isEmpty() ? -1 : messages.last()["g"].toInt(-1);
        };
        rig.card.failReads = true;
        rig.card.setSpeed(Speed::Double);
        QCOMPARE(next(), 2);
        rig.card.failReads = false;
        QSignalSpy reset(&rig.engine, &Engine::reset);
        QTRY_COMPARE_WITH_TIMEOUT(reset.count(), 1, 3000);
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
            "{'t':'hold','p':'/input/20/mute','v':1,'e':1,'n':4,'g':1}",
            "{'t':'name','row':'input','ch':1,'v':'Vox','n':4,'g':1}",
            "{'t':'role','pair':1,'role':'main','n':6,'g':1}",
            "{'t':'talkInput','ch':1,'n':6,'g':1}",
            "{'t':'group','kind':'mute','group':1,'row':'input','ch':1,'on':true,'n':6,'g':1}",
            "{'t':'snapshot','slot':1,'do':'store','n':6,'g':1}",
            "{'t':'snapshot','slot':1,'do':'rename','name':'x','n':6,'g':1}",
            "{'t':'undo','n':6,'g':1}",
            "{'t':'redo','n':6,'g':1}",
            "{'t':'set','p':'/talkback/on','v':1,'n':6,'g':1}",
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
                                     "{'t':'undo','n':5}" }) {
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

    // --- Roles, groups, snapshots and history

    void rolesReachEveryone()
    {
        Rig rig;
        TestClient a(rig.path), b(rig.path);
        a.hello();
        b.hello();
        const auto roles = [](const QByteArray &members, int ack) {
            return object("{'t':'roles'," + members + ",'ack':" + QByteArray::number(ack) + "}");
        };
        a.send("{'t':'role','pair':1,'role':'main','n':1}");
        QByteArray members = "'main':1,'speakerB':0,'phones':[0,0,0,0],'talkInput':0";
        QCOMPARE(a.pending(), { roles(members, 1) });
        QCOMPARE(b.pending(), { roles(members, 0) });
        b.send("{'t':'role','pair':13,'role':'phones1'}");
        b.send("{'t':'role','pair':2,'role':'phones4'}");
        b.send("{'t':'role','pair':3,'role':'speakerB'}");
        b.send("{'t':'talkInput','ch':26}");
        members = "'main':1,'speakerB':3,'phones':[13,0,0,2],'talkInput':26";
        QCOMPARE(b.pending().last(), roles(members, 0));
        QCOMPARE(a.pending().last(), roles(members, 1));
        QCOMPARE(a.hello()["roles"].toObject(), body(roles(members, 0)));

        a.send("{'t':'role','pair':1,'role':'none'}");
        a.send("{'t':'talkInput','ch':0}");
        QCOMPARE(a.pending().last(), roles("'main':0,'speakerB':3,'phones':[13,0,0,2],'talkInput':0", 1));

        b.pending();
        for (const char *none : { "{'t':'role','pair':14,'role':'main'}", "{'t':'talkInput','ch':27}",
                                  "{'t':'role','pair':2147483647,'role':'main'}" }) {
            a.send(none);
            const QList<QJsonObject> answer = a.pending();
            QCOMPARE(answer.size(), 1);
            QCOMPARE(answer[0]["t"].toString(), QString("error"));
        }
        QCOMPARE(b.pending(), {});
    }

    void groupsReachEveryone()
    {
        Rig rig;
        TestClient a(rig.path), b(rig.path);
        a.hello();
        b.hello();
        a.send("{'t':'group','kind':'fader','group':1,'row':'input','ch':3,'on':true,'n':4}");
        const QByteArray groups = "{'t':'groups','fader':[[['input',3]],[],[],[]],"
                                  "'mute':[[],[],[],[]],'solo':[[],[],[],[]],'ack':";
        QCOMPARE(a.pending(), { object(groups + "4}") });
        QCOMPARE(b.pending(), { object(groups + "0}") });
        QCOMPARE(b.hello()["groups"].toObject(), body(object(groups + "0}")));
        b.send("{'t':'group','kind':'fader','group':1,'row':'input','ch':3,'on':false}");
        QCOMPARE(a.pending().value(0)["fader"][0].toArray().size(), 0);
        b.pending();
        b.send("{'t':'group','kind':'solo','group':4,'row':'playback','ch':26,'on':true}");
        QCOMPARE(b.pending().value(0)["solo"][3], QJsonValue(QJsonArray{ QJsonArray{ "playback", 26 } }));
        a.pending();
        for (const char *none : { "'kind':'fader','group':1,'row':'input','ch':27,'on':true",
                                  "'kind':'fader','group':1,'row':'input','ch':27,'on':false",
                                  "'kind':'mute','group':1,'row':'output','ch':1,'on':true" }) {
            b.send("{'t':'group'," + QByteArray(none) + "}");
            const QList<QJsonObject> answer = b.pending();
            QCOMPARE(answer.size(), 1);
            QCOMPARE(answer[0]["t"].toString(), QString("error"));
        }
        QCOMPARE(a.pending(), {});
    }

    void snapshotsReachEveryone()
    {
        Rig rig;
        TestClient a(rig.path), b(rig.path);
        a.hello();
        b.hello();
        const auto snapshots = [](const QByteArray &first, const QByteArray &rest, int ack) {
            return object("{'t':'snapshots','slots':" + snapshotSlots(first) + "," + rest + ",'ack':"
                          + QByteArray::number(ack) + "}");
        };
        a.send("{'t':'snapshot','slot':1,'do':'store','n':1}");
        QJsonObject stored = snapshots("{'name':'Snapshot 1','filled':true}", "'active':1,'modified':false", 1);
        QCOMPARE(a.pending(), { stored });
        QCOMPARE(body(b.pending().value(0)), body(stored));
        a.send("{'t':'snapshot','slot':1,'do':'rename','name':' Tracking ','n':2}");
        stored = snapshots("{'name':'Tracking','filled':true}", "'active':1,'modified':false", 2);
        QCOMPARE(a.pending(), { stored });
        QCOMPARE(body(b.pending().value(0)), body(stored));
        // Changes nothing, but the sender may show something else.
        a.send("{'t':'snapshot','slot':1,'do':'rename','name':'Tracking '}");
        QCOMPARE(a.pending(), { stored });
        a.send("{'t':'snapshot','slot':1,'do':'rename','name':'Tracking'}");
        QCOMPARE(a.pending(), {});
        QCOMPARE(b.pending(), {});

        b.send("{'t':'set','p':'/input/1/mute','v':1}");
        QCOMPARE(b.pending(), { snapshots("{'name':'Tracking','filled':true}", "'active':1,'modified':true", 0) });
        QCOMPARE(a.pending().last()["modified"].toBool(), true);
        QCOMPARE(a.hello()["snapshots"].toObject()["modified"].toBool(), true);

        // What a recall changes is told to everyone, with an answer to the request.
        a.send("{'t':'snapshot','slot':1,'do':'recall','n':3}");
        const QList<QJsonObject> recalled = a.pending();
        QCOMPARE(recalled.size(), 2);
        QCOMPARE(recalled[0], changed("[['/input/1/mute',0]]", 3));
        QCOMPARE(recalled[1]["modified"].toBool(true), false);
        QCOMPARE(b.pending().value(0), changed("[['/input/1/mute',0]]"));
        // Again: nothing changes, and that is no error.
        a.send("{'t':'snapshot','slot':1,'do':'recall'}");
        for (const QJsonObject &message : a.pending())
            QCOMPARE(message["t"].toString(), QString("snapshots"));

        a.send("{'t':'snapshot','slot':1,'do':'clear'}");
        QCOMPARE(body(a.pending().value(0)),
                 body(snapshots("{'name':'Snapshot 1','filled':false}", "'active':0,'modified':false", 0)));
        b.pending();
        a.send("{'t':'snapshot','slot':1,'do':'recall'}");
        QCOMPARE(a.pending().value(0)["t"].toString(), QString("error"));
        QCOMPARE(b.pending(), {});
    }

    void undoAndRedo()
    {
        Rig rig;
        TestClient a(rig.path), b(rig.path);
        a.hello();
        b.hello();
        const double before = *rig.value("/input/1/send/1/level");
        // One gesture, then another.
        a.send("{'t':'set','p':'/input/1/send/1/level','v':0.1,'n':1,'e':1}");
        a.send("{'t':'set','p':'/input/1/send/1/level','v':0.2,'n':2,'e':1}");
        a.send("{'t':'set','p':'/input/1/send/1/level','v':0.3,'n':3,'e':2}");
        a.pending();
        b.pending();
        QCOMPARE(a.histories, { object("{'t':'history','undo':true,'redo':false,'ack':1}") });
        QCOMPARE(b.histories, { object("{'t':'history','undo':true,'redo':false,'ack':0}") });

        a.send("{'t':'undo','n':4}");
        QCOMPARE(a.pending(), { changed("[['/input/1/send/1/level',0.2]]", 4) });
        QCOMPARE(b.pending(), { changed("[['/input/1/send/1/level',0.2]]", 0) });
        QCOMPARE(a.histories.last(), object("{'t':'history','undo':true,'redo':true,'ack':4}"));
        QCOMPARE(a.hello()["history"].toObject(), object("{'undo':true,'redo':true}"));
        b.send("{'t':'undo'}"); // anybody's
        b.pending();
        QCOMPARE(rig.value("/input/1/send/1/level"), before);
        QCOMPARE(body(b.histories.last()), object("{'undo':false,'redo':true}"));
        a.pending();
        a.send("{'t':'undo','n':5}"); // nothing left
        QCOMPARE(a.pending(), {});
        a.send("{'t':'redo','n':6}");
        QCOMPARE(a.pending(), { changed("[['/input/1/send/1/level',0.2]]", 6) });
        QCOMPARE(rig.value("/input/1/send/1/level"), 0.2);
    }

    void cellsAndRestoresOfAGestureAreUndoneTogether()
    {
        Rig rig;
        TestClient a(rig.path);
        a.hello();
        const double before = *rig.value("/input/1/send/1/level");
        a.send("{'t':'cell','row':'input','ch':1,'out':1,'v':0.1,'n':1,'e':7}");
        a.send("{'t':'restore','row':'input','ch':1,'pair':1,'level':0.5,'pan':0.5,'n':2,'e':7}");
        a.send("{'t':'cell','row':'input','ch':1,'out':1,'v':0.7,'n':3,'e':8}");
        a.send("{'t':'undo'}");
        a.pending();
        QCOMPARE(rig.value("/input/1/send/1/level"), 0.5);
        a.send("{'t':'undo'}");
        a.pending();
        QCOMPARE(rig.value("/input/1/send/1/level"), before);
    }

    void holding()
    {
        Rig rig;
        rig.engine.set({ Kind::SendLevel, Row::Input, 0, 0 }, 0.5, 0);
        rig.engine.set({ Kind::SendLevel, Row::Input, 1, 0 }, 0.25, 0);
        for (int ch : { 0, 1 })
            rig.engine.setGroupMember(GroupKind::Fader, 0, Row::Input, ch, true);
        TestClient a(rig.path), b(rig.path);
        a.hello();
        b.hello();
        rig.engine.set({ Kind::Mute, Row::Input, 9 }, 1.0, 0);
        rig.engine.undo(); // so there is something to redo, which an edit would end
        a.pending();
        b.pending();
        a.histories.clear();
        QTest::qWait(20);
        rig.card.resetWriteCount();
        a.send("{'t':'hold','p':'/input/1/send/1/level','v':0.9,'e':1,'n':1}"); // out of date
        QCOMPARE(a.pending(), {});
        QCOMPARE(b.pending(), {});
        QTest::qWait(20);
        QCOMPARE(rig.card.writeCount(), 0);
        QCOMPARE(a.histories.size(), 0);
        QVERIFY(rig.engine.canRedo());
        QCOMPARE(rig.value("/input/1/send/1/level"), 0.5);
        // The first step moves it alone, the next one its group as well.
        a.send("{'t':'set','p':'/input/1/send/1/level','v':0.8,'e':1,'n':2}");
        QCOMPARE(a.pending(), {});
        QCOMPARE(rig.value("/input/1/send/1/level"), 0.8);
        QCOMPARE(rig.value("/input/2/send/1/level"), 0.25);
        a.send("{'t':'set','p':'/input/1/send/1/level','v':0.7,'e':1,'n':3}");
        a.pending();
        QVERIFY(*rig.value("/input/2/send/1/level") < 0.25);

        a.send("{'t':'hold','p':'/input/27/mute','v':1,'e':2,'n':4}");
        const QJsonObject answer = a.next();
        QCOMPARE(answer["t"].toString(), QString("error"));
        QCOMPARE(answer["m"].toString(), QString("There is no control /input/27/mute."));
    }

    // A new layout has other roles, groups, snapshots and history, and no event of
    // its own for them.
    void stateCarriesEverything()
    {
        Rig rig;
        rig.engine.setRole(12, Role::Phones1);
        rig.engine.setGroupMember(GroupKind::Fader, 0, Row::Input, 20, true);
        rig.engine.set({ Kind::Mute, Row::Input, 0 }, 1.0, 0);
        rig.engine.storeSnapshot(0);
        TestClient a(rig.path);
        const QJsonObject before = a.hello();
        QCOMPARE(before["roles"]["phones"][0].toInt(), 13);
        QCOMPARE(before["groups"]["fader"][0].toArray().size(), 1);
        QCOMPARE(before["snapshots"]["active"].toInt(), 1);
        QCOMPARE(before["history"]["undo"].toBool(), true);
        rig.card.setNoLayout(true);
        const QJsonObject state = a.pending().last();
        QCOMPARE(state["t"].toString(), QString("state"));
        QCOMPARE(state["layout"]["inputs"].toArray().size(), 0);
        for (const char *member : { "roles", "groups", "snapshots", "history" })
            QCOMPARE(state[member].toObject(), object("{" + nothingSet() + "}")[member].toObject());
        QVERIFY(parseEvent(QJsonDocument(state).toJson()));
        for (const char *request : { "'snapshot','slot':1,'do':'store'", "'snapshot','slot':1,'do':'recall'",
                                     "'role','pair':1,'role':'main'", "'talkInput','ch':1" }) {
            a.send("{'t':" + QByteArray(request) + ",'g':2}");
            QCOMPARE(a.pending().value(0)["t"].toString(), QString("error"));
        }
    }

    // --- Talkback. The microphone must not stay open for somebody who is gone.

    void talkbackIsHeldByEachClient()
    {
        Rig rig;
        rig.setUpTalkback();
        auto a = std::make_unique<TestClient>(rig.path);
        TestClient b(rig.path), c(rig.path);
        for (TestClient *client : { a.get(), &b, &c })
            client->hello();
        a->send(kTalk);
        QTRY_VERIFY(rig.micIsOpen());
        QCOMPARE(c.beforeState(), { changed("[['/talkback/on',1]]") });
        b.send(kTalk);
        QCOMPARE(b.beforeState().size(), 1); // what A did
        a->beforeState();
        a->send(kStopTalking);
        QCOMPARE(a->beforeState(), { changed("[['/talkback/on',1]]") }); // by B
        a->send(kTalk);
        QCOMPARE(a->beforeState(), {});
        // C has never held it, so that ends nothing. It hears that it is still on.
        c.send(kStopTalking);
        QCOMPARE(c.beforeState(), { changed("[['/talkback/on',1]]") });
        a->socket.abort();
        QTRY_COMPARE(rig.server.findChildren<QLocalSocket *>().size(), 2);
        QVERIFY(rig.talks());
        b.send(kStopTalking);
        QTRY_VERIFY(!rig.micIsOpen());
        QVERIFY(!rig.talks());
        QCOMPARE(c.beforeState(), { changed("[['/talkback/on',0]]") });
    }

    void talkbackEndsWithTheConnection()
    {
        Rig rig;
        rig.setUpTalkback();
        TestClient other(rig.path);
        other.hello();
        {
            TestClient a(rig.path);
            a.hello();
            a.send(kTalk);
            QTRY_VERIFY(rig.micIsOpen());
        }
        QTRY_VERIFY(!rig.micIsOpen());
        QCOMPARE(other.beforeState().last(), changed("[['/talkback/on',0]]"));
    }

    // It is gone, but the service has not come to its request yet.
    void theDeadCannotTalk()
    {
        Rig rig;
        rig.setUpTalkback();
        int opened = 0;
        connect(&rig.engine, &Engine::changed, this, [&] { opened += rig.talks(); });
        {
            DeafClient a(rig.path);
            a.write(jsonFrame("{'t':'hello','v':7}") + jsonFrame(kTalk)
                    + jsonFrame("{'t':'set','p':'/input/1/mute','v':1}"));
        }
        QTRY_COMPARE(rig.value("/input/1/mute"), 1.0);
        QTRY_COMPARE(rig.server.findChildren<QLocalSocket *>().size(), 0);
        QCOMPARE(opened, 0);
        QVERIFY(!rig.talks());
    }

    // Its last words count, but it does not talk while they are handled.
    void talkbackEndsBeforeTheLastWords()
    {
        Rig rig;
        rig.setUpTalkback();
        int reads = 0, readsWhileOpen = 0;
        {
            DeafClient a(rig.path);
            a.write(jsonFrame("{'t':'hello','v':7}") + jsonFrame(kTalk));
            QTRY_VERIFY(rig.micIsOpen());
            connect(&rig.engine, &Engine::groupsChanged, this, [&] {
                ++reads;
                readsWhileOpen += rig.talks();
                QTest::qSleep(1); // so that each takes a pass of its own
            });
            QByteArray words;
            for (int i = 0; i < 50; ++i)
                words += jsonFrame("{'t':'group','kind':'mute','group':1,'row':'input','ch':1,'on':"
                                   + QByteArray(i % 2 ? "false}" : "true}"));
            a.write(words);
        }
        QTRY_COMPARE(reads, 50);
        QCOMPARE(readsWhileOpen, 0);
    }

    void talkbackEndsForARefusedClient_data()
    {
        QTest::addColumn<QByteArray>("last");
        QTest::newRow("version") << jsonFrame("{'t':'hello','v':2}");
        QTest::newRow("too long") << QByteArray("\x01\xff\xff\xff\xff", 5);
    }
    void talkbackEndsForARefusedClient()
    {
        QFETCH(QByteArray, last);
        Rig rig;
        rig.setUpTalkback();
        DeafClient a(rig.path);
        a.write(jsonFrame("{'t':'hello','v':7}") + jsonFrame(kTalk));
        QTRY_VERIFY(rig.micIsOpen());
        // The service waits a second for it to read all this and the reason.
        while (rig.newestSocket()->bytesToWrite() == 0) {
            a.write(jsonFrame("{'t':'hello','v':7}"));
            QCoreApplication::processEvents();
        }
        a.write(last);
        QTRY_VERIFY_WITH_TIMEOUT(!rig.micIsOpen(), 500);
        QCOMPARE(rig.server.findChildren<QLocalSocket *>().size(), 1);
        a.write(jsonFrame(kTalk)); // no longer heard
        QTest::qWait(50);
        QVERIFY(!rig.talks());
    }

    // Perhaps it wanted to let go.
    void talkbackEndsOnRubbish_data()
    {
        QTest::addColumn<QByteArray>("rubbish");
        QTest::newRow("json") << jsonFrame("{nonsense");
        QTest::newRow("value") << jsonFrame("{'t':'set','p':'/talkback/on','v':false}");
        QTest::newRow("no g") << encodeFrame(FrameType::Json, quoted(kStopTalking));
        QTest::newRow("frame type") << encodeFrame(FrameType(9), "{}");
    }
    void talkbackEndsOnRubbish()
    {
        QFETCH(QByteArray, rubbish);
        Rig rig;
        rig.setUpTalkback();
        TestClient a(rig.path);
        a.hello();
        a.send(kTalk);
        QTRY_VERIFY(rig.micIsOpen());
        a.socket.write(rubbish);
        QTRY_VERIFY(!rig.micIsOpen());
        QVERIFY(a.connected());
        QTRY_COMPARE(a.inbox.size(), 2); // the error, and that it is off
        QVERIFY(a.inbox.contains(changed("[['/talkback/on',0]]")));

        // If somebody else still talks, it hears that.
        a.inbox.clear();
        a.send(kTalk);
        QTRY_VERIFY(rig.micIsOpen());
        TestClient b(rig.path);
        b.hello();
        b.send(kTalk);
        b.beforeState();
        a.socket.write(rubbish);
        QTRY_COMPARE(a.inbox.size(), 2);
        QCOMPARE(a.inbox[1], changed("[['/talkback/on',1]]"));
        QVERIFY(rig.micIsOpen());
        b.send(kStopTalking); // nor does A hold it any more
        QTRY_VERIFY(!rig.micIsOpen());
    }

    void talkbackEndsForAClientThatDoesNotRead()
    {
        Rig rig;
        rig.setUpTalkback();
        TestClient a(rig.path);
        a.hello();
        DeafClient deaf(rig.path);
        deaf.write(jsonFrame("{'t':'hello','v':7}") + jsonFrame(kTalk));
        QTRY_VERIFY(rig.micIsOpen());
        // It asks for states until it is dropped.
        for (int i = 0; i < 5000 && rig.server.findChildren<QLocalSocket *>().size() == 2; ++i) {
            QVERIFY(rig.talks() || rig.newestSocket()->state() != QLocalSocket::ConnectedState);
            deaf.write(jsonFrame("{'t':'hello','v':7}"));
            QCoreApplication::processEvents();
        }
        QTRY_COMPARE(rig.server.findChildren<QLocalSocket *>().size(), 1);
        QTRY_VERIFY(!rig.micIsOpen());
        QVERIFY(a.connected());
    }

    void talkbackAcrossRates()
    {
        Rig rig;
        rig.engine.setTalkInput(0);
        rig.engine.setRole(1, Role::Phones1);
        rig.card.setSpeed(Speed::Double);
        rig.engine.set({ Kind::SendLevel, Row::Input, 5, 0 }, 0.5, 0);
        rig.card.setSpeed(Speed::Single);
        rig.engine.set({ Kind::SendLevel, Row::Input, 5, 0 }, 0.5, 0);
        TestClient a(rig.path);
        const int g = a.hello()["g"].toInt();
        const auto numbered = [](QByteArray json, int g) {
            return json.insert(json.size() - 1, ",'g':" + QByteArray::number(g));
        };
        a.send(numbered(kTalk, g));
        QTRY_VERIFY(rig.talks());
        rig.card.setSpeed(Speed::Double);
        QVERIFY(rig.talks()); // there is a mix, so it goes on
        a.untilState();
        // Letting go counts, whatever layout it is meant for. The state on its way
        // says that talkback is on, so the sender is told as well.
        a.send(numbered(kStopTalking, g));
        QTRY_VERIFY(!rig.talks());
        QCOMPARE(a.beforeState().last(), changed("[['/talkback/on',0]]"));
        // Pressing does not.
        a.send(numbered(kTalk, g));
        QCOMPARE(a.beforeState(), {});
        QVERIFY(!rig.talks());
        // And a holder may disappear at another rate than it began.
        a.send(numbered(kTalk, g + 1));
        QTRY_VERIFY(rig.talks());
        rig.card.setSpeed(Speed::Single);
        QVERIFY(rig.talks());
        a.socket.abort();
        QTRY_VERIFY(!rig.talks());
    }

    void talkbackWhileTheCardIsLost()
    {
        Rig rig;
        rig.setUpTalkback();
        rig.engine.set({ Kind::Mute, Row::Input, 0 }, 1.0, 0);
        auto a = std::make_unique<TestClient>(rig.path);
        a->hello();
        a->send(kTalk);
        QTRY_VERIFY(rig.micIsOpen());
        rig.card.setPresent(false);
        a.reset();
        QTRY_VERIFY(!rig.talks());
        rig.card.setPresent(true);
        QTest::qWait(20);
        QVERIFY(!rig.micIsOpen());
    }

    // The engine ends it by itself when it adopts gains. Then nobody holds it.
    void talkbackEndedByTheEngine()
    {
        Rig rig;
        rig.setUpTalkback();
        TestClient a(rig.path), b(rig.path);
        a.hello();
        b.hello();
        a.send(kTalk);
        QTRY_VERIFY(rig.talks());
        rig.card.setSpeed(Speed::Double); // for the first time
        QVERIFY(!rig.talks());
        a.untilState();
        b.untilState();
        // If A still counted, B could not end this.
        b.send(kTalkAtDouble);
        QTRY_VERIFY(rig.talks());
        b.send(kStopTalking);
        QTRY_VERIFY(!rig.talks());
        a.send(kTalkAtDouble); // pressed again
        QTRY_VERIFY(rig.talks());
        a.send(kStopTalking);
        QTRY_VERIFY(!rig.talks());
    }

    // MIDI and the network hold it beside the windows, in the engine.
    void talkbackIsHeldBesideTheClients_data()
    {
        QTest::addColumn<int>("holder");
        QTest::newRow("MIDI") << kMidiOrigin;
        QTest::newRow("OSC") << oscOrigin(3);
    }
    void talkbackIsHeldBesideTheClients()
    {
        QFETCH(int, holder);
        Rig rig;
        rig.setUpTalkback();
        auto a = std::make_unique<TestClient>(rig.path);
        TestClient b(rig.path);
        a->hello();
        b.hello();
        a->send(kTalk);
        QTRY_VERIFY(rig.micIsOpen());
        rig.engine.holdTalk(holder);
        a->beforeState();
        a->send(kStopTalking);
        QCOMPARE(a->beforeState(), { changed("[['/talkback/on',1]]") }); // still held
        rig.engine.releaseTalk(holder);
        QVERIFY(!rig.talks());
        QTRY_VERIFY(!rig.micIsOpen());
        // The other way round, and the client is killed.
        rig.engine.holdTalk(holder);
        a->send(kTalk);
        a->beforeState();
        rig.engine.releaseTalk(holder);
        QVERIFY(rig.talks());
        a->socket.abort();
        QTRY_VERIFY(!rig.talks());
        QTRY_VERIFY(!rig.micIsOpen());
        QCOMPARE(b.beforeState().last(), changed("[['/talkback/on',0]]"));
    }

    // As a controller will: without a new layout, and not through a client.
    void talkbackSwitchedOffBesideItsHolder()
    {
        Rig rig;
        rig.setUpTalkback();
        TestClient a(rig.path), b(rig.path);
        a.hello();
        b.hello();
        a.send(kTalk);
        QTRY_VERIFY(rig.micIsOpen());
        rig.engine.set({ Kind::Talkback }, 0.0, 0);
        QTRY_VERIFY(!rig.micIsOpen());
        QCOMPARE(a.beforeState(), { changed("[['/talkback/on',0]]") });
        b.beforeState();
        // If A still counted, B could not end this.
        b.send(kTalk);
        QTRY_VERIFY(rig.micIsOpen());
        QCOMPARE(a.beforeState(), { changed("[['/talkback/on',1]]") });
        b.send(kStopTalking);
        QTRY_VERIFY(!rig.micIsOpen());
        QCOMPARE(a.beforeState(), { changed("[['/talkback/on',0]]") });
    }

    void noTalkbackWithoutStrips()
    {
        Rig rig;
        rig.setUpTalkback();
        TestClient a(rig.path);
        a.hello();
        a.send(kTalk);
        QTRY_VERIFY(rig.talks());
        rig.card.setNoLayout(true);
        QVERIFY(!rig.talks());
        a.untilState();
        a.send("{'t':'set','p':'/talkback/on','v':1,'g':2}");
        QCOMPARE(a.beforeState(), { changed("[['/talkback/on',0]]") });
        rig.card.setNoLayout(false);
        QVERIFY(!rig.talks());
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
        for (const char byte : jsonFrame("{'t':'hello','v':7}")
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
        a.send("{'t':'hello','v':3}"); // a window from before MIDI
        a.send("{'t':'hello','v':7}"); // too late
        const QJsonObject answer = a.next();
        QCOMPARE(answer["t"].toString(), QString("error"));
        QCOMPARE(answer["version"].toInt(), 7);
        QCOMPARE(answer["m"].toString(), QString("This service speaks version 7 of the protocol, not 3."));
        QTRY_VERIFY(!a.connected());
        QVERIFY(a.inbox.isEmpty());
    }

    // --- MIDI, with mappings that do what the test says

    void learning()
    {
        Rig rig;
        FakeMappings midi(rig.engine);
        midi.connected = { { 1, "Box", true, true }, { 2, "Box", true, false }, { 3, "Keys", true, false } };
        rig.server.setMidi(midi);
        TestClient a(rig.path), b(rig.path);
        const QJsonObject before = a.hello();
        QCOMPARE(before["midi"].toObject(),
                 object("{'problem':'','mappings':[],'devices':["
                        "{'name':'Box','present':true,'output':true,'feedback':true},"
                        "{'name':'Keys','present':true,'output':false,'feedback':true}]}"));
        b.hello();
        const int writes = rig.card.writeCount();
        a.send("{'t':'midiLearn','p':'/input/1/send/1/level'}");
        QCOMPARE(body(a.next()), object("{'how':'learning','p':'/input/1/send/1/level'}"));
        b.send("{'t':'midiLearn','p':'/master/dim'}");
        QCOMPARE(body(b.next()), object("{'how':'busy','p':'/master/dim'}"));
        b.send("{'t':'midiCancel'}"); // is not b's to end
        QCOMPARE(b.pending(), {});
        QVERIFY(midi.learning);
        midi.move({ "Box", SourceType::Cc, 0, 7 });
        // Both see the same list; how it ended is for the learner.
        const QJsonObject list = a.next();
        QCOMPARE(list["t"].toString(), QString("midi"));
        const QJsonObject mapping = list["mappings"][0].toObject();
        QCOMPARE(mapping["p"].toString(), QString("/input/1/send/1/level"));
        QCOMPARE(mapping["target"].toString(), QString("/input/adat1.1/send/adat1.1/level"));
        QCOMPARE(body(a.next()), object("{'how':'learned','id':1,'p':'/input/1/send/1/level'}"));
        QCOMPARE(body(b.next()), body(list));
        QCOMPARE(b.pending(), {});
        QCOMPARE(rig.card.writeCount(), writes);
        emit midi.waiting(fromPath("/input/1/send/1/level").value(), 0.25);
        for (TestClient *client : { &a, &b })
            QCOMPARE(body(client->next()), object("{'p':'/input/1/send/1/level','pos':0.25}"));
        // A knob that is turned says it for every step. The last always arrives.
        for (int i = 1; i <= 100; ++i)
            emit midi.waiting(fromPath("/input/1/send/1/level").value(), i / 128.0);
        QTRY_VERIFY(!a.inbox.isEmpty() && a.inbox.last()["pos"].toDouble() == 100 / 128.0);
        QVERIFY(a.inbox.size() <= 3);
        // But often enough to look like a movement.
        a.inbox.clear();
        QElapsedTimer time;
        time.start();
        for (int i = 1; i <= 100; ++i) {
            emit midi.waiting(fromPath("/input/1/send/1/level").value(), i / 128.0);
            QTest::qWait(4);
        }
        const qint64 ms = time.elapsed();
        QVERIFY2(a.inbox.size() > ms / 35, qPrintable(QStringLiteral("%1 in %2 ms").arg(a.inbox.size()).arg(ms)));
    }

    void learningEnds_data()
    {
        QTest::addColumn<QString>("how");
        for (const char *how : { "cancel", "dies", "dies after asking", "refused", "layout", "time" })
            QTest::newRow(how) << QString(how);
    }
    void learningEnds()
    {
        QFETCH(QString, how);
        Rig rig;
        FakeMappings midi(rig.engine);
        rig.server.setMidi(midi);
        const int writes = rig.card.writeCount();
        TestClient a(rig.path);
        a.hello();
        a.send("{'t':'midiLearn','p':'/input/1/send/1/level'}");
        if (how == "dies after asking") {
            a.socket.flush();
            a.socket.abort();
            QTest::qWait(100);
            QVERIFY(!midi.learning);
            return;
        }
        QCOMPARE(a.next()["how"].toString(), QString("learning"));
        emit midi.turnedOneWay(midi.learning->second, midi.learning->first);
        QCOMPARE(a.next()["oneWay"].toBool(), true);
        if (how == "cancel")
            a.send("{'t':'midiCancel'}");
        else if (how == "dies")
            a.socket.abort();
        else if (how == "refused")
            a.socket.write(QByteArray("\x01\xff\xff\xff\xff", 5));
        else if (how == "layout")
            rig.card.setSpeed(Speed::Double);
        else
            midi.end(LearnResult::TimedOut);
        QTRY_VERIFY(!midi.learning);
        if (how == "cancel" || how == "time")
            QCOMPARE(a.next()["how"].toString(), QString(how == "time" ? "timedOut" : "cancelled"));
        if (how != "layout")
            QCOMPARE(rig.card.writeCount(), writes);
        // Somebody else can learn now.
        TestClient b(rig.path);
        const int g = b.hello()["g"].toInt();
        b.send("{'t':'midiLearn','p':'/undo','g':" + QByteArray::number(g) + "}");
        QCOMPARE(b.next()["how"].toString(), QString("learning"));
    }

    void midiRequestsThatDoNothing()
    {
        Rig rig;
        TestClient a(rig.path);
        a.hello();
        a.send("{'t':'midiLearn','p':'/undo'}");
        QCOMPARE(a.next()["m"].toString(), QString("MIDI is switched off."));
        FakeMappings midi(rig.engine);
        rig.server.setMidi(midi);
        QCOMPARE(a.next()["problem"].toString(), QString());
        a.send("{'t':'midiLearn','p':'/undo','g':2}"); // of another layout
        QCOMPARE(a.pending(), {});
        QVERIFY(!midi.learning);
        a.send("{'t':'midiLearn','p':'/input/99/mute'}");
        QCOMPARE(a.next()["t"].toString(), QString("error"));
        // It may show already what it asked for.
        for (const char *request : { "{'t':'midiRemove','id':3}",
                                     "{'t':'midiEdit','id':3,'device':'Box','type':'cc','channel':1,"
                                     "'number':7,'target':'/undo'}" }) {
            a.send(request);
            QCOMPARE(a.next()["t"].toString(), QString("error"));
            QCOMPARE(a.next()["t"].toString(), QString("midi"));
        }
    }

    void mappingsAreChanged()
    {
        Rig rig;
        FakeMappings midi(rig.engine);
        midi.now.mappings = { { 3, { "Box", SourceType::Cc, 0, 7 }, "/input/adat2.8/mute" } };
        rig.server.setMidi(midi);
        TestClient a(rig.path);
        a.hello();
        a.send("{'t':'midiEdit','id':3,'device':'Box','type':'cc','channel':1,'number':7,"
               "'target':'/input/adat2.8/mute','button':'follow'}");
        QCOMPARE(a.next()["mappings"][0]["button"].toString(), QString("follow"));
        a.send("{'t':'midiFeedback','device':'Box','on':false}");
        QCOMPARE(a.next()["devices"].toArray().first().toObject(),
                 object("{'name':'Box','present':false,'output':false,'feedback':false}"));
        rig.card.setSpeed(Speed::Double); // has no such channel
        a.untilState();
        a.send("{'t':'midiFeedback','device':'Box','on':true}");
        const QJsonObject mapping = a.next()["mappings"][0].toObject();
        QCOMPARE(mapping["target"].toString(), QString("/input/adat2.8/mute"));
        QVERIFY(!mapping.contains("p"));
        a.send("{'t':'midiRemove','id':3}");
        QCOMPARE(a.next()["mappings"].toArray(), {});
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
            a.write(jsonFrame("{'t':'hello','v':7}")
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
        deaf.write(jsonFrame("{'t':'hello','v':7}") + jsonFrame("{'t':'meters','on':true}"));
        QTRY_COMPARE(rig.server.findChildren<QLocalSocket *>().size(), 2);
        QLocalSocket *socket = rig.newestSocket();
        for (int i = 0; i < 100 && socket->bytesToWrite() <= 256 * 1024; ++i) {
            emit rig.engine.reset(); // sends a whole state to everyone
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
        deaf.write(jsonFrame("{'t':'hello','v':7}"));
        QTRY_COMPARE(rig.server.findChildren<QLocalSocket *>().size(), 2);
        qint64 most = 0;
        for (int i = 0; i < 2000 && rig.server.findChildren<QLocalSocket *>().size() == 2; ++i) {
            most = std::max(most, rig.newestSocket()->bytesToWrite());
            for (int n = 0; n < 5; ++n)
                emit rig.engine.reset();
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
        flood.write(jsonFrame("{'t':'hello','v':7}"));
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
        flood.write(jsonFrame("{'t':'hello','v':7}"));
        QTRY_COMPARE(rig.server.findChildren<QLocalSocket *>().size(), 1);
        TestClient b(rig.path);
        b.hello();

        rig.engine.storeSnapshot(0);
        for (int ch = 0; ch < 26; ++ch)
            for (int pair = 0; pair < 13; ++pair)
                rig.engine.set({ Kind::SendLevel, Row::Input, ch, pair }, 0.5, 0);
        rig.engine.storeSnapshot(1);
        int recalls = 0;
        connect(&rig.engine, &Engine::changed, this,
                [&](const std::vector<Change> &, int origin) { recalls += origin == 0; });
        flood.write((jsonFrame("{'t':'snapshot','slot':1,'do':'recall'}")
                     + jsonFrame("{'t':'snapshot','slot':2,'do':'recall'}")).repeated(50));
        b.send("{'t':'set','p':'/input/3/mute','v':1}");
        b.socket.flush();
        int before = -1;
        connect(&rig.engine, &Engine::changed, this, [&](const std::vector<Change> &, int origin) {
            if (origin != 0)
                before = recalls;
        });
        QTRY_COMPARE(recalls, 100);
        QVERIFY(before >= 0);
        QVERIFY2(before < 10, qPrintable(QString::number(before)));
    }

    void clientsThatLeaveInTheMiddle()
    {
        Rig rig;
        for (int i = 0; i < 20; ++i) {
            DeafClient flood(rig.path);
            QByteArray data = jsonFrame("{'t':'hello','v':7}");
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
        const QList<QJsonObject> messages = a.pending();
        QVERIFY(!messages.isEmpty());
        const QJsonObject state = messages.last();
        QCOMPARE(state["t"].toString(), QString("state"));
        QCOMPARE(state["card"]["speed"].toString(), QString("double"));
        QCOMPARE(state["layout"]["inputs"].toArray().size(), 14);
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
        QJsonObject without = a.hello();
        for (const char *part : { "osc", "web" }) {
            QJsonObject settings = without[part].toObject();
            settings["choices"] = QJsonArray(); // this computer's
            without[part] = settings;
        }
        QCOMPARE(without,
                 QJsonDocument::fromJson(
                     quoted("{'t':'state','v':7,'g':0,'ack':0,'card':{'present':false,'name':''},"
                            "'layout':{'inputs':[],'playbacks':[],'outputs':[]},'names':{},"
                            "'values':{},'warnings':['No card']," + nothingSet() + "}"))
                     .object());
        for (const char *change : { "{'t':'set','p':'/input/1/mute','v':1,'n':1}",
                                    "{'t':'cell','row':'input','ch':1,'out':1,'v':1,'n':2}",
                                    "{'t':'name','row':'input','ch':1,'v':'Vox','n':3}",
                                    "{'t':'talkInput','ch':0,'n':3}",
                                    "{'t':'set','p':'/talkback/on','v':0,'n':3}",
                                    "{'t':'set','p':'/talkback/on','v':1,'n':3}",
                                    "{'t':'undo','n':4}" }) {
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
