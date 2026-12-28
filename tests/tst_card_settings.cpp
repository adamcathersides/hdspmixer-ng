// SPDX-License-Identifier: GPL-2.0-or-later
// The card's own settings, from a window to the card and to the file.
#include "card/sim_card.h"
#include "ipc/frame.h"
#include "ipc/messages.h"
#include "service/service.h"

#include <QFile>
#include <QJsonDocument>
#include <QLocalSocket>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace hdsp;

namespace {

const QString kClock = QStringLiteral("Sample Clock Source");
const QString kSpdifIn = QStringLiteral("IEC958 Input Connector");
const QString kProfessional = QStringLiteral("IEC958 Professional Bit");

int valueOf(const std::vector<CardControl> &controls, const QString &name, int index = 0)
{
    const CardControl *const control = findControl(controls, name, index);
    return control ? control->value : -1;
}

struct Settings {
    QTemporaryDir dir;
    QString path = dir.filePath(QStringLiteral("card.json"));
    SimCard card;
    std::unique_ptr<CardSettings> settings;

    Settings() { start(); }
    void start()
    {
        settings.reset();
        settings = std::make_unique<CardSettings>(card, path, 20);
        settings->restore();
    }
    void write(const QByteArray &json)
    {
        QFile file(path);
        QVERIFY(file.open(QFile::WriteOnly));
        file.write(json);
    }
    int now(const QString &name) { return valueOf(settings->event().controls, name); }
};

struct Window {
    QLocalSocket socket;
    FrameReader reader;
    std::optional<CardSettingsEvent> settings;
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
            if (const auto *message = std::get_if<CardSettingsEvent>(&*event))
                settings = *message;
            if (const auto *message = std::get_if<State>(&*event)) {
                state = *message;
                settings = message->cardSettings;
            }
            if (const auto *message = std::get_if<Error>(&*event))
                errors.append(message->text);
        }
    }
    void send(const Request &request) { socket.write(encodeFrame(FrameType::Json, buildRequest(request))); }
    int now(const QString &name) const { return settings ? valueOf(settings->controls, name) : -1; }
};

struct Rig {
    QTemporaryDir dir;
    QString path = dir.filePath(QStringLiteral("test.sock"));
    SimCard *card = nullptr;
    std::unique_ptr<Service> service;

    Rig() { start(); }
    void start()
    {
        service.reset();
        service = std::make_unique<Service>(
            [this](QString *) {
                auto made = std::make_unique<SimCard>();
                card = made.get();
                return made;
            },
            dir.path(), [] { return false; }, 30);
        QString error;
        QVERIFY2(service->listen(path, &error), qPrintable(error));
        service->start();
    }
};

} // namespace

class TstCardSettings : public QObject {
    Q_OBJECT
private slots:
    void nothingIsKeptAtFirst()
    {
        Settings s;
        QCOMPARE(s.now(kClock), 3);
        QVERIFY(s.settings->event().kept.isEmpty());
        QVERIFY(s.settings->event().problem.isEmpty());
        QVERIFY(!QFile::exists(s.path));
    }

    void keepsWhatWasSetHere()
    {
        Settings s;
        QString error;
        QVERIFY(s.settings->set(kSpdifIn, 0, &error));
        QVERIFY(s.settings->set(kProfessional, 1, &error));
        QCOMPARE(s.settings->event().kept, QStringList({ kSpdifIn, kProfessional }));
        // As after the computer was off, and with something from elsewhere
        s.card.putControl(kSpdifIn, 1);
        s.card.putControl(kProfessional, 0);
        s.card.putControl("Preferred Sync Reference", 5);
        s.start();
        QCOMPARE(s.now(kSpdifIn), 0);
        QCOMPARE(s.now(kProfessional), 1);
        QCOMPARE(s.now("Preferred Sync Reference"), 5);

        s.settings->forget();
        QVERIFY(s.settings->event().kept.isEmpty());
        QCOMPARE(s.now(kSpdifIn), 0); // the card stays as it is
        s.card.putControl(kSpdifIn, 1);
        s.start();
        QCOMPARE(s.now(kSpdifIn), 1);
    }

    // Until the next start: whoever did that may have a reason.
    void anotherProgramIsShownAndNotKept()
    {
        Settings s;
        s.settings->watch(true);
        QSignalSpy changed(s.settings.get(), &CardSettings::changed);
        s.card.putControl(kSpdifIn, 2);
        QTRY_COMPARE(s.now(kSpdifIn), 2);
        QVERIFY(s.settings->event().kept.isEmpty());
        const auto count = changed.count();
        QTest::qWait(100);
        QCOMPARE(changed.count(), count); // only what is new
        s.settings->watch(false);
        s.card.putControl(kSpdifIn, 1);
        QTest::qWait(100);
        QCOMPARE(s.now(kSpdifIn), 2);
    }

    void refused_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<int>("value");
        QTest::newRow("a state") << "System Clock Mode" << 1;
        QTest::newRow("unknown") << "Mixer" << 1;
        QTest::newRow("not on this card") << "DA Gain" << 1;
        QTest::newRow("too high") << kSpdifIn << 3;
        QTest::newRow("negative") << kSpdifIn << -1;
        QTest::newRow("no switch") << kProfessional << 2;
    }
    void refused()
    {
        QFETCH(QString, name);
        QFETCH(int, value);
        Settings s;
        const auto before = s.settings->event();
        QString error;
        QVERIFY(!s.settings->set(name, value, &error));
        QVERIFY(!error.isEmpty());
        QVERIFY(s.settings->event() == before);
    }
    void refusedByTheCard()
    {
        Settings s;
        s.card.refuseControls(true);
        QString error;
        QVERIFY(!s.settings->set(kClock, 2, &error));
        QVERIFY2(error.contains("Other programs are using the card."), qPrintable(error));
        QCOMPARE(s.now(kClock), 3);
        QVERIFY(s.settings->event().kept.isEmpty());
    }

    // The rest of them counts.
    void valuesThatTheCardDoesNotHave()
    {
        Settings s;
        s.write(R"({"version":1,"settings":{"DA Gain":"Hi Gain","Sample Clock Source":"Internal 192.0 kHz",)"
                R"("IEC958 Professional Bit":"yes","IEC958 Input Connector":"Internal"}})");
        s.start();
        QCOMPARE(s.now(kSpdifIn), 2);
        QCOMPARE(s.now(kClock), 3);
        const QString problem = s.settings->event().problem;
        for (const QString &name : { QStringLiteral("DA Gain"), kClock, kProfessional })
            QVERIFY2(problem.contains(name), qPrintable(problem));
        QVERIFY(!problem.contains(kSpdifIn));
    }
    void damagedFile_data()
    {
        QTest::addColumn<QByteArray>("json");
        QTest::newRow("no json") << QByteArray("{");
        QTest::newRow("no settings") << QByteArray(R"({"version":1})");
        QTest::newRow("a number") << QByteArray(R"({"version":1,"settings":{"DA Gain":1}})");
    }
    void damagedFile()
    {
        QFETCH(QByteArray, json);
        Settings s;
        s.write(json);
        s.start();
        QVERIFY(!s.settings->event().problem.isEmpty());
        QVERIFY(QFile::exists(s.path + ".bad"));
        QCOMPARE(s.now(kClock), 3);
    }

    void cardComesBack()
    {
        Settings s;
        QString error;
        QVERIFY(s.settings->set(kClock, 6, &error));
        s.card.setPresent(false);
        QVERIFY(s.settings->event().controls.empty());
        s.card.putControl(kClock, 3);
        // What the engine will find
        Speed speed = Speed::Single;
        connect(&s.card, &CardBackend::found, this, [&] { speed = s.card.speed(); });
        s.card.setPresent(true);
        QCOMPARE(s.now(kClock), 6);
        QVERIFY(speed == Speed::Double);
    }

    // --- With the service

    void toAllWindows()
    {
        Rig rig;
        Window one(rig.path), two(rig.path);
        QTRY_VERIFY(one.state && two.state);
        QCOMPARE(one.now(kClock), 3);
        one.send(SetCardControl{ kSpdifIn, 2 });
        QTRY_COMPARE(one.now(kSpdifIn), 2);
        QTRY_COMPARE(two.now(kSpdifIn), 2);
        QCOMPARE(two.settings->kept, QStringList{ kSpdifIn });
        two.send(ForgetCardSettings{});
        QTRY_VERIFY(one.settings->kept.isEmpty());

        rig.card->refuseControls(true);
        one.send(SetCardControl{ kSpdifIn, 0 });
        QTRY_COMPARE(one.errors.size(), 1);
        QVERIFY(two.errors.isEmpty());
        QCOMPARE(one.now(kSpdifIn), 2);
    }

    // The mix of the new speed is the first that there is.
    void clockBeforeTheMix()
    {
        Rig rig;
        {
            Window window(rig.path);
            QTRY_VERIFY(window.state);
            window.send(SetCardControl{ kClock, 6 });
            QTRY_VERIFY(window.state->card.speed == Speed::Double);
        }
        rig.start(); // with a new card at 48 kHz
        QCOMPARE(valueOf(rig.card->controls(), kClock), 6);
        Window window(rig.path);
        QTRY_VERIFY(window.state);
        QVERIFY(window.state->card.speed == Speed::Double);
    }

    void onlyWatchedWithAWindow()
    {
        Rig rig;
        Window window(rig.path);
        QTRY_VERIFY(window.state);
        rig.card->putControl("ADAT Lock Status", 0, 1);
        QTRY_COMPARE_WITH_TIMEOUT(valueOf(window.settings->controls, "ADAT Lock Status", 1), 0, 3000);
    }

    void messages()
    {
        const CardSettingsEvent event{ SimCard().controls(), { kClock }, "Problem." };
        const auto back = parseEvent(buildEvent(event));
        QVERIFY(back && std::holds_alternative<CardSettingsEvent>(*back));
        QVERIFY(std::get<CardSettingsEvent>(*back) == event);
        // An item that is not in the list
        QByteArray bad = buildEvent(event);
        const qsizetype at = bad.indexOf("\"value\":3");
        QVERIFY(at > 0);
        bad.replace(at, 9, "\"value\":7");
        QVERIFY(!parseEvent(bad));

        Numbers numbers;
        QString error;
        const auto request = parseRequest(R"({"t":"setCard","name":"DA Gain","value":2})", &numbers, &error);
        QVERIFY(request && std::holds_alternative<SetCardControl>(*request));
        QCOMPARE(std::get<SetCardControl>(*request).value, 2);
        QVERIFY(!parseRequest(R"({"t":"setCard","name":"DA Gain"})", &numbers, &error));
        QVERIFY(!parseRequest(R"({"t":"setCard","value":1})", &numbers, &error));
    }
};

QTEST_GUILESS_MAIN(TstCardSettings)
#include "tst_card_settings.moc"
