// SPDX-License-Identifier: GPL-2.0-or-later
#include "card/sim_card.h"
#include "core/gain.h"
#include "service/osc_remote.h"
#include "service/store.h"

#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include <algorithm>
#include <cmath>
#include <deque>
#include <map>
#include <optional>
#include <utility>

using namespace hdsp;

namespace {

using Values = std::vector<osc::Argument>;

constexpr quint16 kA = 5001, kB = 5002; // ports of two programs
constexpr ParamId kLevel{ Kind::SendLevel, Row::Input, 0, 0 };
constexpr ParamId kPan{ Kind::SendPan, Row::Input, 0, 0 };
constexpr ParamId kMute{ Kind::Mute, Row::Input, 0 };
constexpr ParamId kTalkback{ Kind::Talkback };
const std::string kFader = "/input/1/send/1/level";
const QHostAddress kTablet(QStringLiteral("192.0.2.7"));

struct Rig {
    QTemporaryDir dir;
    SimCard card;
    Store store{ dir.path() };
    Engine engine{ card, store, [] { return false; } };
    qint64 now = 100'000;
    int failing = 0; // how many sends are refused
    std::map<quint16, std::vector<osc::Message>> sent; // by port
    std::function<void(quint16, const osc::Message &)> onSent;
    std::unique_ptr<OscRemote> remote;

    explicit Rig(bool start = true)
    {
        if (start)
            begin();
        remote = std::make_unique<OscRemote>(
            engine,
            [this](const QHostAddress &, quint16 port, std::span<const std::byte> data) {
                if (failing > 0 && failing--)
                    return false;
                const auto messages = osc::decode(data);
                for (const osc::Message &message : messages.value()) {
                    sent[port].push_back(message);
                    if (onSent)
                        onSent(port, message);
                }
                return true;
            },
            [this] { return now; });
        remote->setDevices({ { kTablet } }, false);
        settle();
        card.resetWriteCount();
    }
    void begin()
    {
        engine.start();
        engine.setRole(0, Role::Main);
        engine.setRole(1, Role::Phones1);
        engine.setTalkInput(5);
        settle();
    }
    static void settle() { QCoreApplication::processEvents(); }

    void say(quint16 port, const std::string &address, Values values = {}, const QHostAddress &from = kTablet)
    {
        const osc::Message message{ address, std::move(values) };
        for (const auto &packet : osc::encode(std::span(&message, 1)))
            remote->receive(QByteArray(reinterpret_cast<const char *>(packet.data()), qsizetype(packet.size())), from,
                            port);
    }
    void pass(qint64 ms)
    {
        for (const qint64 end = now + ms; now < end;) {
            now += std::min<qint64>(20, end - now);
            if (remote->busy())
                remote->tick();
        }
    }
    // It is told everything it asked for, and all is quiet.
    void follow(quint16 port, const std::string &address = "/")
    {
        say(port, "/subscribe", { address });
        pass(1500);
        sent.clear();
    }
    void window(const ParamId &id, double value) { engine.set(id, value, 1); }

    double position(const ParamId &id = kLevel) const { return levelToPos(*engine.mixer().get(id)); }
    double value(const ParamId &id) const { return *engine.mixer().get(id); }
    std::vector<osc::Message> got(quint16 port, const std::string &address)
    {
        std::vector<osc::Message> some = sent[port];
        std::erase_if(some, [&](const osc::Message &message) { return message.address != address; });
        return some;
    }
    std::optional<float> last(quint16 port, const std::string &address = kFader)
    {
        const auto some = got(port, address);
        return some.empty() ? std::nullopt : std::optional(float(*osc::number(some.back().arguments.at(0))));
    }
    int writes()
    {
        settle();
        return card.writeCount();
    }
};

bool near(double a, double b)
{
    return std::abs(a - b) < 1e-5;
}

} // namespace

class TstOscRemote : public QObject {
    Q_OBJECT
private slots:
    void readAndSet()
    {
        Rig rig;
        rig.window(kLevel, posToLevel(0.25));
        rig.say(kA, kFader);
        QVERIFY(near(*rig.last(kA), 0.25));
        rig.say(kA, "/subscribe", { kFader });
        rig.pass(20);
        rig.say(kA, kFader, { 0.5f });
        QVERIFY(near(rig.position(), 0.5));
        rig.settle();
        QCOMPARE(*rig.card.readGain(0, 0), crosspoint(posToLevel(0.5), 1.0, 1.0 - rig.value(kPan)));
        rig.say(kA, "/ping");
        QCOMPARE(rig.got(kA, "/pong").size(), size_t(1));
        rig.say(kA, "/input/99/mute", { 1 });
        rig.say(kA, kFader, { 127.0f });
        rig.say(kA, kFader, { 0.1f, 0.2f });
        QCOMPARE(rig.got(kA, "/error").size(), size_t(3));
        QVERIFY(near(rig.position(), 0.5));
    }

    void othersAreTold()
    {
        Rig rig;
        rig.follow(kA);
        rig.follow(kB);
        rig.say(kA, kFader, { 0.5f });
        QVERIFY(near(*rig.last(kB), 0.5)); // at once
        QVERIFY(near(*rig.last(kB, kFader + "/db"), levelToDb(posToLevel(0.5))));
        rig.pass(1000);
        QVERIFY(!rig.last(kA));
        rig.window(kLevel, posToLevel(0.7));
        rig.pass(20);
        QVERIFY(near(*rig.last(kA), 0.7) && near(*rig.last(kB), 0.7));
        rig.pass(1000);
        QCOMPARE(rig.got(kB, kFader).size(), size_t(4)); // each once more, as packets get lost
    }

    void byRole()
    {
        Rig rig;
        const std::string main = "/input/1/send/main/level";
        rig.follow(kA, "/input/*/send/main/level");
        rig.window(kLevel, 1.0);
        QVERIFY(rig.last(kA, main) && !rig.last(kA));
        // The hand stays on the fader while Main becomes another pair.
        rig.say(kA, main, { 0.8f });
        QVERIFY(near(rig.position(), 0.8));
        rig.engine.setRole(2, Role::Main);
        const ParamId other{ Kind::SendLevel, Row::Input, 0, 2 };
        for (int i = 0; i < 20; ++i, rig.pass(100))
            rig.say(kA, main, { 0.81f + float(i) / 1000 });
        QCOMPARE(rig.value(other), 0.0);
        QVERIFY(near(rig.position(), 0.8));
        rig.pass(1000);
        QCOMPARE(rig.last(kA, main), std::optional(0.0f));
        rig.say(kA, main, { 0.3f });
        QVERIFY(near(rig.position(other), 0.3));
    }

    void deviceWithFeedbackPort()
    {
        Rig rig;
        rig.window(kLevel, 1.0);
        rig.remote->setDevices({ { kTablet, 9000 } }, false);
        rig.pass(3000);
        QVERIFY(near(*rig.last(9000), levelToPos(1.0)));
        QVERIFY(rig.last(9000, "/input/1/send/main/level"));
        QVERIFY(!rig.remote->busy());
        QSignalSpy wake(rig.remote.get(), &OscRemote::wake);
        rig.window(kLevel, 0.5);
        QCOMPARE(wake.count(), 1);
        rig.pass(60'000);
        QVERIFY(!rig.remote->busy());
        rig.sent.clear();
        rig.say(kA, kFader, { 0.1f }); // from any port; told, so at once
        QVERIFY(near(rig.position(), 0.1));
        rig.window(kLevel, 0.5);
        rig.pass(400);
        QVERIFY(rig.last(9000) && rig.sent[kA].empty());
    }

    void connectingChangesNothing()
    {
        Rig rig;
        rig.window(kLevel, 0.5);
        rig.writes();
        rig.card.resetWriteCount();
        rig.remote->setDevices({ { kTablet, 9000 } }, true);
        rig.pass(1000);
        rig.remote->setDevices({}, true);
        rig.say(kA, "/subscribe");
        rig.say(kA, "/state");
        rig.pass(500);
        rig.say(kA, "/unsubscribe");
        rig.window(kPan, 0.4);
        rig.sent.clear();
        rig.window(kPan, 0.5);
        rig.pass(40'000); // it is forgotten
        QVERIFY(rig.sent.empty() && !rig.remote->busy());
        rig.remote->setDevices({}, false);
        rig.window(kPan, 0.0);
        rig.settle();
        rig.card.resetWriteCount();
        rig.pass(1000);
        QCOMPARE(rig.writes(), 0);
        QCOMPARE(rig.value(kLevel), 0.5);
    }

    void outOfRangeIsRefused()
    {
        Rig rig;
        rig.follow(kA);
        rig.writes();
        rig.card.resetWriteCount();
        for (float wrong : { 1.01f, 100.0f, 127.0f, -1.0f, std::nanf(""), INFINITY })
            rig.say(kA, kFader, { wrong });
        rig.say(kA, kFader + "/db", { 12.0f });
        rig.say(kA, kFader, { std::string("1") });
        rig.say(kA, "/input/*/send/*/level", { 1.0f });
        rig.say(kA, "/*/dimLevel", { 1.0f });
        rig.pass(500);
        QCOMPARE(rig.writes(), 0);
    }

    void pickup()
    {
        Rig rig;
        rig.window(kLevel, posToLevel(0.2));
        rig.writes();
        rig.card.resetWriteCount();
        rig.say(kA, kFader, { 0.9f });
        QCOMPARE(rig.writes(), 0);
        rig.pass(320);
        QVERIFY(near(*rig.last(kA), 0.2)); // so that its fader may go there
        rig.pass(1200);
        rig.say(kA, kFader, { 0.25f });
        QCOMPARE(rig.writes(), 0);
        rig.pass(20);
        rig.say(kA, kFader, { 0.18f });
        QVERIFY(near(rig.position(), 0.18));
        for (int i = 1; i <= 20; ++i) {
            rig.pass(20);
            rig.say(kA, kFader, { 0.18f + float(i) * 0.03f });
            QVERIFY(near(rig.position(), 0.18 + i * 0.03));
        }
        // Somebody else moves it: it has to pick it up again.
        rig.window(kLevel, posToLevel(0.1));
        rig.pass(20);
        rig.say(kA, kFader, { 0.8f });
        QVERIFY(near(rig.position(), 0.1));
        // Taken hold of exactly where it is
        rig.pass(1500);
        rig.say(kA, kFader, { *rig.last(kA) });
        rig.pass(20);
        rig.say(kA, kFader, { 0.15f });
        QVERIFY(near(rig.position(), 0.15));
        // A number in dB is meant.
        rig.say(kA, kFader + "/db", { -10.0f });
        QVERIFY(std::abs(levelToDb(rig.value(kLevel)) + 10.0) < 1e-4);
    }

    void pickupIsASetting()
    {
        Rig rig;
        rig.window(kLevel, posToLevel(0.2));
        rig.follow(kA);
        rig.say(kA, kFader, { 0.9f }); // it sees where the fader is
        QVERIFY(near(rig.position(), 0.9));
        rig.window(kLevel, posToLevel(0.2));
        rig.pass(1500);
        rig.remote->setPickup(OscPickup::Always);
        rig.say(kA, kFader, { 0.8f });
        QVERIFY(near(rig.position(), 0.2));
        rig.say(kB, kFader, { 0.8f });
        QVERIFY(near(rig.position(), 0.2));
        rig.remote->setPickup(OscPickup::Never);
        rig.say(kB, kFader, { 0.7f });
        QVERIFY(near(rig.position(), 0.7));
    }

    void jumpsLeaveTheGroupAlone()
    {
        Rig rig;
        const ParamId other{ Kind::SendLevel, Row::Input, 1, 0 };
        rig.window(kLevel, posToLevel(0.2));
        rig.window(other, posToLevel(0.3));
        rig.engine.setGroupMember(GroupKind::Fader, 0, Row::Input, 0, true);
        rig.engine.setGroupMember(GroupKind::Fader, 0, Row::Input, 1, true);
        rig.follow(kA);
        rig.failing = 1000; // so it does not hear of the next one
        rig.window(kLevel, posToLevel(0.25));
        const double before = rig.position(other);
        rig.say(kA, kFader, { 0.8f });
        QVERIFY(near(rig.position(), 0.8));
        QCOMPARE(rig.position(other), before);
        rig.failing = 0;
        rig.pass(20);
        rig.say(kA, kFader, { 0.7f }); // from here on it goes along
        QVERIFY(rig.position(other) < before);

        // An unknown place, with pickup switched off
        rig.pass(2000);
        rig.remote->setPickup(OscPickup::Never);
        const double then = rig.position(other);
        rig.say(kB, kFader, { 0.1f });
        QVERIFY(near(rig.position(), 0.1));
        QCOMPARE(rig.position(other), then);
    }

    void aDragIsOneStep()
    {
        Rig rig;
        rig.window(kLevel, posToLevel(0.2));
        rig.follow(kA);
        for (int i = 1; i <= 50; ++i, rig.pass(20))
            rig.say(kA, kFader, { 0.2f + float(i) / 100 });
        rig.pass(1100);
        rig.say(kA, "/input/*/mute", { 1 });
        QCOMPARE(rig.value(kMute), 1.0);
        QCOMPARE(rig.value({ Kind::Mute, Row::Input, 25 }), 1.0);
        rig.engine.undo();
        QCOMPARE(rig.value(kMute), 0.0);
        QCOMPARE(rig.value({ Kind::Mute, Row::Input, 25 }), 0.0);
        rig.engine.undo();
        QVERIFY(near(rig.position(), 0.2));
        rig.pass(20);
        QVERIFY(near(*rig.last(kA), 0.2)); // the origin of undo is nobody
    }

    void allIsReturnedAtOnce()
    {
        Rig rig;
        int count = 0;
        std::deque<osc::Message> back;
        rig.onSent = [&](quint16, const osc::Message &message) {
            ++count;
            back.push_back(message);
        };
        const auto pass = [&](qint64 ms) {
            for (qint64 t = 0; t < ms; t += 20) {
                while (!back.empty()) {
                    const osc::Message message = back.front();
                    back.pop_front();
                    rig.say(kA, message.address, message.arguments);
                }
                rig.pass(20);
            }
        };
        rig.say(kA, "/subscribe");
        pass(2000);
        QVERIFY(count > 1000);
        QCOMPARE(rig.writes(), 0);
        QVERIFY(!rig.engine.canUndo());
        rig.window(kLevel, 0.5);
        rig.window({ Kind::Dim }, 1.0);
        pass(2000);
        const int before = std::exchange(count, 0);
        QVERIFY(before > 1000);
        pass(2000);
        QCOMPARE(count, 0);
        QCOMPARE(rig.value(kLevel), 0.5);
        QCOMPARE(rig.value({ Kind::Dim }), 1.0);
    }

    void allIsReturnedLate()
    {
        Rig rig;
        rig.follow(kA);
        std::deque<std::pair<qint64, osc::Message>> back;
        rig.onSent = [&](quint16, const osc::Message &message) { back.emplace_back(rig.now + 200, message); };
        double highest = 0.0;
        for (int i = 0; i <= 300; ++i) {
            if (i <= 100)
                rig.window(kLevel, posToLevel(i / 100.0));
            while (!back.empty() && back.front().first <= rig.now) {
                const osc::Message message = back.front().second;
                back.pop_front();
                rig.say(kA, message.address, message.arguments);
            }
            QVERIFY(rig.position() >= highest);
            highest = rig.position();
            rig.pass(20);
        }
        QCOMPARE(rig.position(), 1.0);
        QVERIFY(back.empty());
        rig.engine.undo(); // the window's only
        QVERIFY(!near(rig.position(), 1.0));
    }

    void twoServicesJoined()
    {
        Rig one, two;
        one.remote->setDevices({ { kTablet, 9000 } }, false);
        two.remote->setDevices({ { kTablet, 9000 } }, false);
        std::deque<osc::Message> toOne, toTwo;
        int count = 0;
        one.onSent = [&](quint16, const osc::Message &message) { toTwo.push_back(message); ++count; };
        two.onSent = [&](quint16, const osc::Message &message) { toOne.push_back(message); ++count; };
        const auto pass = [&](qint64 ms) {
            for (qint64 t = 0; t < ms; t += 20) {
                for (auto [rig, queue] : { std::pair(&one, &toOne), std::pair(&two, &toTwo) }) {
                    for (const osc::Message &message : std::exchange(*queue, {}))
                        rig->say(8000, message.address, message.arguments);
                    rig->pass(20);
                }
            }
        };
        pass(3000);
        one.window(kLevel, 0.777);
        one.window(kMute, 1.0);
        pass(2000);
        count = 0;
        pass(2000);
        QCOMPARE(count, 0);
        QVERIFY(near(one.position(), two.position()));
        QVERIFY(near(one.position(), levelToPos(0.777)));
        QCOMPARE(two.value(kMute), 1.0);
    }

    void otherSampleRateDuringADrag()
    {
        Rig rig;
        rig.follow(kA);
        const std::string address = "/input/5/send/1/level";
        const ParamId id{ Kind::SendLevel, Row::Input, 4, 0 };
        rig.say(kA, address, { 0.3f });
        QVERIFY(near(rig.position(id), 0.3));
        rig.card.setSpeed(Speed::Double);
        rig.settle();
        const double before = rig.value(id);
        rig.card.resetWriteCount();
        for (int i = 0; i < 30; ++i, rig.pass(100))
            rig.say(kA, address, { 0.31f + float(i) / 100 });
        QCOMPARE(rig.value(id), before);
        QCOMPARE(rig.writes(), 0);
        rig.pass(1000);
        QVERIFY(near(*rig.last(kA, address), levelToPos(before)));
        rig.say(kA, address, { 0.4f });
        QVERIFY(near(rig.position(id), 0.4));
    }

    void strangers()
    {
        Rig rig;
        QSignalSpy changed(rig.remote.get(), &OscRemote::strangersChanged);
        const QHostAddress stranger(QStringLiteral("192.0.2.99"));
        rig.say(kA, "/subscribe", {}, stranger);
        rig.say(kA, "/ping", {}, stranger);
        rig.say(kA, "/input/1/mute", { 1 }, stranger);
        rig.remote->receive("rubbish", QHostAddress(QStringLiteral("192.0.2.98")), kA);
        rig.pass(100);
        QVERIFY(rig.sent.empty());
        QCOMPARE(rig.value(kMute), 0.0);
        QCOMPARE(rig.remote->strangers(), std::vector{ stranger });
        QCOMPARE(changed.count(), 1);
        for (int i = 100; i < 200; ++i)
            rig.say(kA, "/ping", {}, QHostAddress(QStringLiteral("192.0.2.%1").arg(i)));
        QCOMPARE(rig.remote->strangers().size(), size_t(8));

        const QHostAddress newest(QStringLiteral("192.0.2.199"));
        rig.remote->setDevices({ { newest } }, false);
        QCOMPARE(rig.remote->strangers().size(), size_t(7));
        rig.say(kA, "/ping", {}, newest);
        QCOMPARE(rig.got(kA, "/pong").size(), size_t(1));
        rig.remote->setDevices({}, true);
        QVERIFY(rig.remote->strangers().empty());
        rig.say(kB, "/ping", {}, stranger);
        QCOMPARE(rig.got(kB, "/pong").size(), size_t(1));
    }

    // Some programs send each command from a new port. The newest is always heard, and
    // takes the place of the one that has been silent for the longest time.
    void aNewPortForEachCommand()
    {
        Rig rig;
        rig.follow(kA); // a program that only listens
        for (int i = 0; i < 40; ++i) {
            rig.say(quint16(6000 + i), "/output/1/level/db", { float(-10 - i) });
            QVERIFY2(std::abs(rig.value({ Kind::OutputLevel, Row::Output, 0 }) - std::pow(10.0, (-10 - i) / 20.0)) < 1e-6,
                     QByteArray::number(i));
            rig.pass(100);
        }
        rig.sent.clear();
        rig.window(kMute, 1);
        rig.pass(100);
        QCOMPARE(rig.last(kA, "/input/1/mute"), std::optional(1.0f));
        QVERIFY(rig.sent.size() <= OscRemote::kMaxPeers);
    }

    void talkStaysWhenOthersCome()
    {
        Rig rig;
        rig.say(kA, "/talkback/on", { 1 });
        for (quint16 port = 6000; port < 6040; ++port)
            rig.say(port, "/ping");
        QCOMPARE(rig.value(kTalkback), 1.0);
    }

    // "Off" may come from another port than "on" did.
    void talkEndsFromAnotherPort()
    {
        Rig rig;
        const QHostAddress other(QStringLiteral("192.0.2.8"));
        rig.remote->setDevices({ { kTablet }, { other } }, false);
        rig.say(kA, "/talkback/on", { 1 });
        rig.say(kA, "/talkback/on", { 0 }, other); // somebody else's
        QCOMPARE(rig.value(kTalkback), 1.0);
        rig.say(kB, "/talkback/on", { 0 });
        QCOMPARE(rig.value(kTalkback), 0.0);

        // But not if it only returns what it was told before.
        rig.pass(2000);
        rig.say(kB, "/subscribe", { std::string("/talkback/on") });
        rig.pass(100);
        QCOMPARE(rig.last(kB, "/talkback/on"), std::optional(0.0f));
        rig.say(kA, "/talkback/on", { 1 });
        rig.say(kB, "/talkback/on", { 0 });
        QCOMPARE(rig.value(kTalkback), 1.0);
    }

    void meters()
    {
        Rig rig;
        QSignalSpy wanted(rig.remote.get(), &OscRemote::metersWanted);
        const Layout &layout = rig.engine.mixer().layout();
        const size_t inputs = layout.inputs.size(), all = 2 * inputs + layout.outputs.size();
        Meters meters;
        meters.peak.assign(all, 0.0f);
        const auto show = [&](int times = 1) {
            rig.sent.clear();
            for (int i = 0; i < times; ++i) {
                rig.now += 50;
                rig.remote->showMeters(meters);
            }
            return rig.sent[kA].size();
        };
        rig.say(kA, "/ping");
        QVERIFY(!rig.remote->wantsMeters());
        QCOMPARE(show(), size_t(0));
        for (const Values &wrong : { Values{}, Values{ 2 }, Values{ std::string("on") } }) {
            rig.sent.clear();
            rig.say(kA, "/meters", wrong);
            QCOMPARE(rig.got(kA, "/error").size(), size_t(1));
        }
        rig.say(kB, "/meters", { 1 }, QHostAddress(QStringLiteral("192.0.2.8"))); // not allowed
        QVERIFY(!rig.remote->wantsMeters());

        // All of them once, then only what changes
        rig.say(kA, "/meters", { 1 });
        QCOMPARE(wanted.count(), 1);
        QVERIFY(rig.remote->wantsMeters());
        QCOMPARE(show(), all);
        QCOMPARE(show(), size_t(0));
        meters.peak[0] = 1.0f;
        meters.peak[inputs + 1] = float(dbToLevel(-30));
        meters.peak[2 * inputs + 2] = float(dbToLevel(-61));
        QCOMPARE(show(), size_t(2));
        QCOMPARE(rig.last(kA, "/meter/input/1"), 1.0f);
        QVERIFY(near(*rig.last(kA, "/meter/playback/2"), 0.5));
        QCOMPARE(show(), size_t(0));

        // Down slowly, and to the end; up at once, also between two rounds
        meters.peak.assign(all, 0.0f);
        show(20);
        QVERIFY(near(*rig.last(kA, "/meter/input/1"), 0.5));
        show(40);
        QCOMPARE(rig.last(kA, "/meter/input/1"), 0.0f);
        rig.sent.clear();
        meters.peak[0] = 1.0f;
        rig.now += 20;
        rig.remote->showMeters(meters);
        meters.peak[0] = 0.0f;
        rig.now += 20;
        rig.remote->showMeters(meters);
        QVERIFY(rig.sent[kA].empty());
        show();
        QVERIFY(*rig.last(kA, "/meter/input/1") > 0.95f);

        // As long as it says anything
        rig.now += 20'000;
        rig.say(kA, "/ping");
        rig.now += 20'000;
        QVERIFY(rig.remote->wantsMeters());
        rig.now += 11'000;
        QVERIFY(!rig.remote->wantsMeters());
        rig.say(kA, "/meters", { 1 });
        QVERIFY(rig.remote->wantsMeters());
        rig.say(kA, "/meters", { 0 });
        QVERIFY(!rig.remote->wantsMeters());
        QCOMPARE(show(), size_t(0));
    }
    void answersAreNotAnswered()
    {
        Rig rig;
        for (const char *address : { "/error", "/pong", "/meter/1", "/status/card" })
            rig.say(kA, address, { std::string("x") });
        QVERIFY(rig.sent.empty());
        for (int i = 0; i < 1000; ++i)
            rig.say(kA, "/nothing", { 1 });
        QCOMPARE(rig.got(kA, "/error").size(), size_t(10));
    }

    void flood()
    {
        Rig rig;
        rig.follow(kA);
        for (int i = 0; i < 20000; ++i)
            rig.say(kA, kFader, { i == 19999 ? 0.42f : float(i % 100) / 100 });
        rig.pass(20);
        QVERIFY(near(rig.position(), 0.42));
        rig.pass(1000);
        rig.say(kA, kFader, { 0.5f });
        QVERIFY(near(rig.position(), 0.5));
    }

    void nothingIsLostWhenSendingFails()
    {
        Rig rig;
        rig.engine.storeSnapshot(0);
        for (const Change &control : rig.engine.mixer().all())
            if (control.id.kind == Kind::SendLevel)
                rig.window(control.id, 0.3);
        rig.follow(kA);
        rig.failing = 1;
        QVERIFY(rig.engine.recallSnapshot(0));
        rig.pass(1000);
        for (const Change &control : rig.engine.mixer().all()) {
            if (control.id.kind != Kind::SendLevel)
                continue;
            const std::string address = toPath(control.id);
            QVERIFY2(rig.last(kA, address), address.c_str());
            QVERIFY(near(*rig.last(kA, address), levelToPos(control.value)));
        }
    }

    void talkEndsWithSilence()
    {
        Rig rig;
        rig.say(kA, "/talkback/on", { 1 });
        QCOMPARE(rig.value(kTalkback), 1.0);
        for (int i = 0; i < 60; ++i, rig.pass(1000))
            rig.say(kA, "/ping");
        QCOMPARE(rig.value(kTalkback), 1.0);
        rig.pass(3900);
        QCOMPARE(rig.value(kTalkback), 1.0);
        rig.pass(200);
        QCOMPARE(rig.value(kTalkback), 0.0);
        rig.say(kA, "/talkback/on", { 1 });
        rig.say(kA, "/talkback/on", { 0 });
        QCOMPARE(rig.value(kTalkback), 0.0);
    }

    void talkEndsWithTheDevice()
    {
        Rig rig;
        for (const std::vector<OscDevice> &devices :
             { std::vector<OscDevice>{}, std::vector<OscDevice>{ { kTablet, 9000 } } }) {
            rig.say(kA, "/talkback/on", { 1 });
            QCOMPARE(rig.value(kTalkback), 1.0);
            rig.remote->setDevices(devices, false);
            QCOMPARE(rig.value(kTalkback), 0.0);
            rig.remote->setDevices({ { kTablet } }, false);
        }
        // A device with a feedback port stays, but not its hold.
        rig.remote->setDevices({ { kTablet, 9000 } }, false);
        rig.say(kA, "/talkback/on", { 1 });
        QCOMPARE(rig.value(kTalkback), 1.0);
        rig.pass(5100);
        QCOMPARE(rig.value(kTalkback), 0.0);
    }

    void talkOfOthers()
    {
        Rig rig;
        rig.follow(kA);
        rig.engine.holdTalk(1);
        rig.pass(20);
        QCOMPARE(rig.last(kA, "/talkback/on"), std::optional(1.0f));
        rig.say(kA, "/talkback/on", { 0 }); // not its own
        QCOMPARE(rig.value(kTalkback), 1.0);
        rig.engine.releaseTalk(1);
        rig.say(kA, "/talkback/on", { 1 }); // only an echo
        QCOMPARE(rig.value(kTalkback), 0.0);
        rig.pass(1100);
        rig.say(kA, "/talkback/on", { 1 });
        rig.engine.holdTalk(1);
        rig.engine.releaseTalk(1);
        QCOMPARE(rig.value(kTalkback), 1.0);
        rig.say(kA, "/*/on", { 0 });
        QCOMPARE(rig.value(kTalkback), 1.0);
        rig.say(kA, "/talkback/on", { 0 });
        QCOMPARE(rig.value(kTalkback), 0.0);
        rig.say(kA, "/talkback/*", { 1 });
        QCOMPARE(rig.value(kTalkback), 0.0);
    }

    void withoutRolesNothingWaitsToHappen()
    {
        Rig rig;
        rig.engine.setRole(0, Role::None);
        rig.say(kA, "/talkback/on", { 1 });
        rig.say(kA, "/master/dim", { 1 });
        QCOMPARE(rig.value(kTalkback), 0.0);
        QCOMPARE(rig.value({ Kind::Dim }), 0.0);
        QCOMPARE(rig.got(kA, "/error").size(), size_t(2));
    }

    void beforeThereIsAMix()
    {
        Rig rig(false);
        rig.say(kA, "/subscribe");
        rig.say(kA, kFader, { 1.0f });
        rig.say(kA, "/talkback/on", { 1 });
        rig.pass(100);
        QCOMPARE(rig.writes(), 0);
        rig.begin();
        rig.pass(500);
        QVERIFY(rig.last(kA));
    }
};

QTEST_GUILESS_MAIN(TstOscRemote)
#include "tst_osc_remote.moc"
