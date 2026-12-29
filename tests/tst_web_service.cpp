// SPDX-License-Identifier: GPL-2.0-or-later
// The web interface in the whole service, over the protocol and real connections on the
// loopback.
#include "card/sim_card.h"
#include "own_address.h"
#include "service/service.h"
#include "service_window.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QWebSocket>
#include <QtTest>

#include <optional>

using namespace hdsp;

namespace {

const QHostAddress kHere = ownAddress();
constexpr int kPatience = 30'000; // ms, for a computer that is busy with other things
const QByteArray kKey(32, 'a'), kOtherKey(32, 'b');

quint16 freePort()
{
    QTcpServer server;
    server.listen(kHere, 0);
    return server.serverPort();
}

QString at(quint16 port)
{
    return QStringLiteral("%1:%2").arg(kHere.toString()).arg(port);
}

WebSettings settings(quint16 port)
{
    WebSettings s;
    s.on = true;
    s.interface = QStringLiteral("lo");
    s.network = QStringLiteral("127.0.0.0/8");
    s.port = port;
    return s;
}

QByteArray quoted(QByteArray json)
{
    return json.replace('\'', '"');
}

struct Window : ServiceWindow {
    using ServiceWindow::ServiceWindow;
    bool shows(WebEvent::State wanted)
    {
        return QTest::qWaitFor([&] { return web && web->state == wanted; }, kPatience);
    }
    bool seesWaiting(size_t count)
    {
        return QTest::qWaitFor([&] { return web && web->waiting.size() == count; }, kPatience);
    }
    double value(const char *path)
    {
        double found = -1;
        for (const Change &change : state->values)
            if (toPath(change.id) == path)
                found = change.value;
        return found;
    }
};

// A tab of a browser, as our page uses it
struct Browser {
    QWebSocket socket;
    QList<QJsonObject> messages;
    int meters = 0;

    explicit Browser(quint16 port, const QByteArray &key = kKey, const QString &origin = QStringLiteral("http://%1"))
        : socket(origin.contains(QLatin1Char('%')) ? origin.arg(at(port)) : origin)
    {
        QObject::connect(&socket, &QWebSocket::textMessageReceived, &socket, [this](const QString &text) {
            messages.append(QJsonDocument::fromJson(text.toUtf8()).object());
        });
        QObject::connect(&socket, &QWebSocket::binaryMessageReceived, &socket, [this] { ++meters; });
        QNetworkRequest request(QUrl(QStringLiteral("ws://%1/socket").arg(at(port))));
        if (!key.isEmpty())
            request.setRawHeader("Cookie", "other=1; hdspmixer=" + key);
        request.setRawHeader("User-Agent", "Mozilla/5.0 (X11; Linux x86_64; rv:140.0) Gecko/20100101 Firefox/140.0");
        socket.open(request);
    }
    // Waits for the first message of this type; all before it are gone.
    QJsonObject hear(const char *type)
    {
        QJsonObject heard;
        (void)QTest::qWaitFor([&] {
            while (heard.isEmpty() && !messages.isEmpty())
                if (const QJsonObject message = messages.takeFirst(); message["t"] == QLatin1String(type))
                    heard = message;
            return !heard.isEmpty();
        }, kPatience);
        return heard;
    }
    void say(const QByteArray &json) { socket.sendTextMessage(QString::fromUtf8(quoted(json))); }
    bool isCutOff()
    {
        return QTest::qWaitFor([&] { return socket.state() == QAbstractSocket::UnconnectedState; }, kPatience);
    }
};

struct Rig {
    QTemporaryDir dir;
    QString path = dir.filePath(QStringLiteral("test.sock"));
    const quint16 port = freePort();
    std::unique_ptr<Service> service;

    const WebTimes times;

    explicit Rig(WebTimes webTimes = {}) : times(webTimes) { start(); }
    void start()
    {
        service.reset();
        service = std::make_unique<Service>(
            [](QString *) -> std::unique_ptr<CardBackend> { return std::make_unique<SimCard>(); }, dir.path(),
            [] { return false; }, 30, nullptr,
            [] { return std::vector<NetworkChoice>{ { QStringLiteral("lo"), QStringLiteral("127.0.0.0/8"), kHere, true } }; },
            times);
        QString error;
        QVERIFY2(service->listen(path, &error), qPrintable(error));
        service->start();
    }
    void allow(Window &window, Browser &browser)
    {
        QVERIFY(!browser.hear("wait").isEmpty());
        QVERIFY(window.seesWaiting(1));
        window.send(WebAllow{ window.web->waiting[0].id });
    }
    // Everything that the server says to this
    QByteArray ask(const QByteArray &request)
    {
        QTcpSocket socket;
        socket.connectToHost(kHere, port);
        socket.write(request);
        (void)QTest::qWaitFor([&] { return socket.state() == QAbstractSocket::UnconnectedState; }, kPatience);
        return socket.readAll();
    }
    QByteArray get(const QByteArray &path, const QByteArray &host = {}, const QByteArray &more = {})
    {
        return ask("GET " + path + " HTTP/1.1\r\nHost: " + (host.isEmpty() ? here() : host) + "\r\n" + more + "\r\n");
    }
    QByteArray here() const { return at(port).toLatin1(); }
};

} // namespace

class TstWebService : public QObject {
    Q_OBJECT
private slots:
    void settingsSurvive()
    {
        QVERIFY(!WebSettings().on);
        QVERIFY(webFromJson(toJson(settings(8123))) == settings(8123));
        QJsonObject json = toJson(settings(8123));
        json["port"] = 80;
        bool good = true;
        QVERIFY(!webFromJson(json, &good).on && !good);
    }

    void offUntilChosen()
    {
        Rig rig;
        Window window(rig.path);
        QVERIFY(window.shows(WebEvent::Off));
        QVERIFY(!window.web->choices.empty());
        QVERIFY(!QFile::exists(rig.dir.filePath("web.json")));
        window.send(SetWeb{ settings(rig.port) });
        QVERIFY(window.shows(WebEvent::Listening));
        QCOMPARE(window.web->at, QString::fromLatin1(rig.here()));
        QVERIFY(rig.get("/").startsWith("HTTP/1.1 200"));
        window.send(SetWeb{});
        QVERIFY(window.shows(WebEvent::Off));
        QVERIFY(QTcpServer().listen(kHere, rig.port));
    }

    void noSuchNetwork()
    {
        Rig rig;
        Window window(rig.path);
        WebSettings wrong = settings(rig.port);
        wrong.network = QStringLiteral("192.0.2.0/24");
        window.send(SetWeb{ wrong });
        QTRY_COMPARE_WITH_TIMEOUT(window.errors.size(), 1, kPatience);
        QVERIFY(!window.web->settings.on);
    }

    void pages()
    {
        Rig rig;
        Window window(rig.path);
        window.send(SetWeb{ settings(rig.port) });
        QVERIFY(window.shows(WebEvent::Listening));
        const QByteArray page = rig.get("/");
        QVERIFY(page.contains("Content-Type: text/html"));
        QVERIFY(page.contains("connect-src 'self' ws://" + rig.here() + ";"));
        QVERIFY(page.contains("frame-ancestors 'none'"));
        QVERIFY(page.contains("HttpOnly; SameSite=Lax"));
        const QRegularExpression key(QStringLiteral("hdspmixer=([0-9a-f]{32});"));
        const QString first = key.match(QString::fromUtf8(page)).captured(1);
        const QString second = key.match(QString::fromUtf8(rig.get("/"))).captured(1);
        QVERIFY(!first.isEmpty() && !second.isEmpty() && first != second);
        QVERIFY(rig.get("/", {}, "Cookie: hdspmixer=" + kKey + "\r\n").contains("hdspmixer=" + kKey + ";"));
        QVERIFY(!rig.get("/", {}, "Cookie: hdspmixer=x\r\n").contains("hdspmixer=x"));
        for (const char *file : { "/mixer.js", "/menus.js", "/pages.js", "/themes.js", "/mixer.css", "/font.ttf", "/icon.svg" }) {
            const QByteArray answer = rig.get(file);
            QVERIFY2(answer.startsWith("HTTP/1.1 200") && !answer.contains("Set-Cookie"), file);
        }
        QVERIFY(rig.get("/", "localhost:" + QByteArray::number(rig.port)).startsWith("HTTP/1.1 200"));
    }

    void badRequests()
    {
        Rig rig;
        Window window(rig.path);
        window.send(SetWeb{ settings(rig.port) });
        QVERIFY(window.shows(WebEvent::Listening));
        const QByteArray port = QByteArray::number(rig.port);
        for (const QByteArray &host : { QByteArray("example.com:" + port), kHere.toString().toLatin1(),
                                        kHere.toString().toLatin1() + ".example.com:" + port, QByteArray(":" + port) })
            QVERIFY2(rig.get("/", host).startsWith("HTTP/1.1 403"), host.constData());
        for (const char *path : { "/web.json", "/../web.json", "/src/web/index.html", "//", "/?x" })
            QVERIFY2(rig.get(path).startsWith("HTTP/1.1 404"), path);
        QVERIFY(rig.ask("POST / HTTP/1.1\r\nHost: " + rig.here() + "\r\n\r\n").startsWith("HTTP/1.1 405"));
        QVERIFY(rig.ask("nonsense\r\n\r\n").startsWith("HTTP/1.1 400"));
        QVERIFY(rig.get("/", {}, "Host: example.com\r\n").startsWith("HTTP/1.1 400"));
        QCOMPARE(rig.ask(QByteArray(20'000, 'x')), QByteArray());
        QVERIFY(rig.get("/").startsWith("HTTP/1.1 200"));
    }

    void slowRequest()
    {
        Rig rig({ .askMs = 200 });
        Window window(rig.path);
        window.send(SetWeb{ settings(rig.port) });
        QVERIFY(window.shows(WebEvent::Listening));
        QCOMPARE(rig.ask("GET / HTTP/1.1\r\nHost: "), QByteArray());
    }

    // Another website can have its visitor's browser connect, with the cookie even.
    void otherWebsites()
    {
        Rig rig;
        Window window(rig.path);
        window.send(SetWeb{ settings(rig.port) });
        QVERIFY(window.shows(WebEvent::Listening));
        for (const char *origin : { "http://example.com", "http://127.0.0.1", "https://%1", "null", "" }) {
            Browser browser(rig.port, kKey, QLatin1String(origin));
            QVERIFY2(browser.isCutOff(), origin);
            QVERIFY(browser.messages.isEmpty());
        }
        Browser noKey(rig.port, {});
        QVERIFY(noKey.isCutOff());
        QVERIFY(window.web->waiting.empty());
    }

    void allowedOnceAndForGood()
    {
        Rig rig;
        auto window = std::make_unique<Window>(rig.path);
        window->send(SetWeb{ settings(rig.port) });
        QVERIFY(window->shows(WebEvent::Listening));
        {
            Browser browser(rig.port), other(rig.port, kOtherKey);
            const QString code = browser.hear("wait")["code"].toString();
            QCOMPARE(code.size(), 4);
            QVERIFY(window->seesWaiting(2));
            const auto &waiting = window->web->waiting;
            const auto it = std::find_if(waiting.begin(), waiting.end(), [&](const auto &one) { return one.code == code; });
            QVERIFY(it != waiting.end());
            QCOMPARE(it->name, QStringLiteral("Firefox on Linux, 127.0.0.1"));
            window->send(WebAllow{ it->id });

            const QJsonObject state = browser.hear("state");
            QCOMPARE(state["layout"]["inputs"].toArray().size(), 26);
            for (const char *member : { "osc", "web", "midi", "cardSettings", "version" })
                QVERIFY2(state.contains(QLatin1String(member)), member);
            QVERIFY(window->seesWaiting(1));
            QVERIFY(window->web->browsers.size() == 1 && window->web->browsers[0].present);
            QCOMPARE(other.messages.size(), 1); // the code
        }
        QVERIFY(window->seesWaiting(0));
        QTRY_VERIFY_WITH_TIMEOUT(!window->web->browsers[0].present, kPatience);
        QFile file(rig.dir.filePath("web.json"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        QVERIFY(!file.readAll().contains(kKey));

        rig.start();
        window = std::make_unique<Window>(rig.path);
        QVERIFY(window->shows(WebEvent::Listening));
        Browser again(rig.port), tab(rig.port), other(rig.port, kOtherKey);
        QVERIFY(!again.hear("state").isEmpty() && !tab.hear("state").isEmpty());
        QVERIFY(!other.hear("wait").isEmpty());
        window->send(WebRemove{ window->web->browsers[0].id });
        QVERIFY(again.isCutOff() && tab.isCutOff());
        QTRY_VERIFY_WITH_TIMEOUT(window->web->browsers.empty(), kPatience);
        QCOMPARE(other.socket.state(), QAbstractSocket::ConnectedState);
        Browser stranger(rig.port);
        QVERIFY(!stranger.hear("wait").isEmpty());
    }

    void allowingOneThatHasGone()
    {
        Rig rig;
        Window window(rig.path);
        window.send(SetWeb{ settings(rig.port) });
        QVERIFY(window.shows(WebEvent::Listening));
        window.send(WebAllow{ 99 });
        QTRY_COMPARE_WITH_TIMEOUT(window.errors.size(), 1, kPatience);
        QVERIFY(window.web->browsers.empty());
    }

    void requests()
    {
        Rig rig;
        Window window(rig.path);
        window.send(SetWeb{ settings(rig.port) });
        QVERIFY(window.shows(WebEvent::Listening));
        Browser browser(rig.port);
        rig.allow(window, browser);
        const QJsonObject state = browser.hear("state");
        const QByteArray g = QByteArray::number(state["g"].toInt());
        browser.say("{'t':'set','p':'/input/1/mute','v':1,'n':1,'g':" + g + "}");
        browser.say("{'t':'cell','row':'input','ch':1,'out':1,'v':0.5,'n':2,'g':" + g + "}");
        QCOMPARE(browser.hear("changed")["ack"].toInt(), 2);
        QVERIFY(state["groups"].toObject()["mute"].isArray());
        window.send(SetGroupMember{ GroupKind::Mute, 0, Row::Input, 2, true });
        QCOMPARE(browser.hear("groups")["mute"][0][0][1].toInt(), 3);
        browser.say("{'t':'snapshot','slot':1,'do':'store','g':" + g + "}");
        QVERIFY(browser.hear("snapshots")["slots"][0]["filled"].toBool());
        browser.say("{'t':'undo','g':" + g + "}");
        QVERIFY(!browser.hear("changed").isEmpty());
        browser.say("{'t':'meters','on':true}");
        QTRY_VERIFY_WITH_TIMEOUT(browser.meters > 5, kPatience);
        browser.say("{'t':'meters','on':false}");
        browser.say("{'t':'set','p':'/master/mute','v':0,'n':3,'g':" + g + "}");

        Window later(rig.path);
        QTRY_VERIFY_WITH_TIMEOUT(later.state, kPatience);
        QCOMPARE(later.value("/input/1/mute"), 1.0);
        later.send(SetParam{ *fromPath("/input/2/mute"), 1.0 });
        QCOMPARE(browser.hear("changed")["c"][0][0].toString(), QStringLiteral("/input/2/mute"));
        const auto mutesAreOff = [&] {
            later.state.reset();
            later.send(Hello{});
            return QTest::qWaitFor([&] { return later.state.has_value(); }, kPatience) && later.value("/master/mute") == 0.0;
        };
        QTRY_VERIFY_WITH_TIMEOUT(mutesAreOff(), kPatience);
    }

    // An allowed browser is as good as a window, and what it does is told to others.
    void settingsFromBrowsers()
    {
        Rig rig;
        Window window(rig.path);
        window.send(SetWeb{ settings(rig.port) });
        QVERIFY(window.shows(WebEvent::Listening));
        Browser browser(rig.port), other(rig.port, kOtherKey);
        const QString code = browser.hear("wait")["code"].toString();
        QVERIFY(window.seesWaiting(2));
        const auto &waiting = window.web->waiting;
        window.send(WebAllow{ (waiting[0].code == code ? waiting[0] : waiting[1]).id });
        const QJsonObject state = browser.hear("state");
        const QByteArray g = QByteArray::number(state["g"].toInt());
        QVERIFY(window.seesWaiting(1));

        browser.say("{'t':'name','row':'input','ch':1,'v':' Vox ','g':" + g + "}");
        QCOMPARE(browser.hear("name")["v"].toString(), QStringLiteral("Vox")); // as it is stored
        browser.say("{'t':'role','pair':2,'role':'main','g':" + g + "}");
        QCOMPARE(browser.hear("roles")["main"].toInt(), 2);
        browser.say("{'t':'group','kind':'fader','group':1,'row':'input','ch':1,'on':true,'g':" + g + "}");
        QCOMPARE(browser.hear("groups")["fader"][0][0][1].toInt(), 1);
        browser.say("{'t':'set','p':'/input/1/link','v':1,'g':" + g + "}");
        QVERIFY(!browser.hear("changed").isEmpty());
        browser.say("{'t':'getOsc'}");
        QVERIFY(browser.hear("osc")["choices"].isArray());
        browser.say("{'t':'midiCancel'}");
        QVERIFY(!browser.hear("error").isEmpty()); // MIDI is off here, and the service says so

        browser.say("{'t':'webAllow','id':" + QByteArray::number(window.web->waiting[0].id) + "}");
        QVERIFY(!other.hear("state").isEmpty());
        QVERIFY(window.seesWaiting(0));
        browser.say("{'t':'setWeb','on':false}");
        QVERIFY(window.shows(WebEvent::Off));
        QVERIFY(browser.isCutOff() && other.isCutOff());
    }

    // The page has those of the window's theme, also after a restart and without a window.
    void colors()
    {
        Rig rig;
        {
            Window window(rig.path);
            window.send(SetWeb{ settings(rig.port) });
            QVERIFY(window.shows(WebEvent::Listening));
            Browser browser(rig.port);
            QVERIFY(!browser.hear("wait").isEmpty());
            window.send(SetWebColors{ { { QStringLiteral("ground"), QStringLiteral("#102030") },
                                        { QStringLiteral("ticks"), QStringLiteral("#ffffff22") } } });
            const QJsonObject message = browser.hear("colors");
            QCOMPARE(message["colors"].toObject()["ground"].toString(), QStringLiteral("#102030"));
            QCOMPARE(message["colors"].toObject()["ticks"].toString(), QStringLiteral("#ffffff22"));
        }
        rig.start();
        QTRY_VERIFY_WITH_TIMEOUT(!rig.get("/").isEmpty(), kPatience);
        Browser later(rig.port);
        QCOMPARE(later.hear("colors")["colors"].toObject()["ground"].toString(), QStringLiteral("#102030"));
    }
    void badColors_data()
    {
        QTest::addColumn<QByteArray>("colors");
        for (const char *colors : { "{}", "[]", "{'ground':'red'}", "{'ground':'#12345'}", "{'ground':'#123456;x:url(y)'}",
                                    "{'ground':'#123456\n'}", "{'a:b':'#123456'}", "{'':'#123456'}", "{'ground':1}" })
            QTest::newRow(colors) << QByteArray(colors);
    }
    void badColors()
    {
        QFETCH(QByteArray, colors);
        Numbers numbers;
        QString error;
        QVERIFY(!parseRequest(quoted("{'t':'webColors','colors':" + colors + "}"), &numbers, &error));
        QVERIFY(!error.isEmpty());
    }

    void notForBrowsers_data()
    {
        QTest::addColumn<QByteArray>("request");
        for (const char *request :
             { "{'t':'hello','v':8}", "{'t':'webColors','colors':{'ground':'#123456'}}", "{'t':'nonsense'}", "nonsense", "" })
            QTest::newRow(request) << QByteArray(request);
        QTest::newRow("too long") << "{'t':'undo','x':'" + QByteArray(5000, 'x') + "'}";
    }
    void notForBrowsers()
    {
        QFETCH(QByteArray, request);
        Rig rig;
        Window window(rig.path);
        window.send(SetWeb{ settings(rig.port) });
        QVERIFY(window.shows(WebEvent::Listening));
        Browser browser(rig.port);
        rig.allow(window, browser);
        QVERIFY(!browser.hear("state").isEmpty());
        browser.say(request);
        QVERIFY(browser.isCutOff());
        window.state.reset();
        window.send(Hello{}); // the answer comes after what the request would have led to
        QTRY_VERIFY_WITH_TIMEOUT(window.state, kPatience);
        QVERIFY(window.web->settings.on && window.web->browsers.size() == 1);
        QVERIFY(window.errors.isEmpty());
    }

    void nothingBeforeItIsAllowed()
    {
        Rig rig;
        Window window(rig.path);
        window.send(SetWeb{ settings(rig.port) });
        QVERIFY(window.shows(WebEvent::Listening));
        Browser browser(rig.port);
        QVERIFY(!browser.hear("wait").isEmpty());
        browser.say("{'t':'set','p':'/talkback/on','v':1}");
        QVERIFY(browser.isCutOff());
    }

    void notTooMany()
    {
        Rig rig;
        Window window(rig.path);
        window.send(SetWeb{ settings(rig.port) });
        QVERIFY(window.shows(WebEvent::Listening));
        std::vector<std::unique_ptr<Browser>> browsers;
        for (int i = 0; i < 8; ++i) {
            browsers.push_back(std::make_unique<Browser>(rig.port, QByteArray(32, char('0' + i))));
            QVERIFY(!browsers.back()->hear("wait").isEmpty());
        }
        Browser ninth(rig.port);
        QVERIFY(!ninth.hear("full").isEmpty() && ninth.isCutOff());
        QCOMPARE(window.web->waiting.size(), size_t(8));
        // They do not keep out one that is allowed.
        window.send(WebAllow{ window.web->waiting[0].id });
        QVERIFY(!browsers[0]->hear("state").isEmpty());
        Browser tab(rig.port, QByteArray(32, '0'));
        QVERIFY(!tab.hear("state").isEmpty());
    }

    void talkbackEnds_data()
    {
        QTest::addColumn<bool>("silently");
        QTest::newRow("closed") << false;
        QTest::newRow("silent") << true;
    }
    void talkbackEnds()
    {
        QFETCH(bool, silently);
        Rig rig(silently ? WebTimes{ .pingMs = 500 } : WebTimes{});
        Window window(rig.path);
        window.send(SetWeb{ settings(rig.port) });
        QVERIFY(window.shows(WebEvent::Listening));
        Browser browser(rig.port);
        rig.allow(window, browser);
        QVERIFY(!browser.hear("state").isEmpty());
        window.send(SetTalkInput{ 0 });
        window.send(SetRole{ 0, Role::Main });
        QVERIFY(!browser.hear("roles").isEmpty());

        const auto isTalking = [&] {
            window.state.reset();
            window.send(Hello{});
            return QTest::qWaitFor([&] { return window.state.has_value(); }, kPatience) && window.value("/talkback/on") == 1.0;
        };
        QTcpSocket mute; // does the handshake, and never answers again
        QByteArray request = "GET /socket HTTP/1.1\r\nHost: " + rig.here() + "\r\nOrigin: http://" + rig.here()
            + "\r\nConnection: Upgrade\r\nUpgrade: websocket\r\nSec-WebSocket-Version: 13\r\n"
              "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\nCookie: hdspmixer=" + kKey + "\r\n\r\n";
        const QByteArray talk = quoted("{'t':'set','p':'/talkback/on','v':1,'g':1}");
        if (silently) {
            mute.connectToHost(kHere, rig.port);
            mute.write(request);
            QTRY_VERIFY_WITH_TIMEOUT(mute.peek(100).startsWith("HTTP/1.1 101"), kPatience);
            mute.write(QByteArray("\x81") + char(0x80 | talk.size()) + QByteArray(4, 0) + talk);
        } else {
            browser.socket.sendTextMessage(QString::fromUtf8(talk));
        }
        QTRY_VERIFY_WITH_TIMEOUT(isTalking(), kPatience);
        if (!silently)
            browser.socket.abort();
        QTRY_VERIFY_WITH_TIMEOUT(!isTalking(), kPatience);
        if (silently) // the other tab answered
            QCOMPARE(browser.socket.state(), QAbstractSocket::ConnectedState);
    }

    void anotherPort()
    {
        Rig rig;
        Window window(rig.path);
        window.send(SetWeb{ settings(rig.port) });
        QVERIFY(window.shows(WebEvent::Listening));
        Browser browser(rig.port);
        rig.allow(window, browser);
        QVERIFY(!browser.hear("state").isEmpty());
        const quint16 other = freePort();
        window.send(SetWeb{ settings(other) });
        QVERIFY(browser.isCutOff());
        QTRY_COMPARE_WITH_TIMEOUT(window.web->at, at(other), kPatience);
        Browser again(other);
        QVERIFY(!again.hear("state").isEmpty());
    }
};

QTEST_GUILESS_MAIN(TstWebService)
#include "tst_web_service.moc"
