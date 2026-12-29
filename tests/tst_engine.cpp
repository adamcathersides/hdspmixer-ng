// SPDX-License-Identifier: GPL-2.0-or-later
#include "card/sim_card.h"
#include "core/gain.h"
#include "service/engine.h"
#include "service/store.h"

#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMetaMethod>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include <cmath>
#include <limits>
#include <map>
#include <numeric>
#include <optional>
#include <random>
#include <set>
#include <unistd.h>
#include <utility>

using namespace hdsp;

namespace {

constexpr int kUnity = 32768;
constexpr int kPlayback = 26; // the 9652's playback source offset

struct TestCard : SimCard {
    QString id = QStringLiteral("RME HDSP 9652 pci-0000:0b:00.0");
    QString label = QStringLiteral("HDSP 9652");
    bool failReads = false;
    int failSource = -1; // reads of this source fail
    bool noLayout = false; // pretends to run at a speed the 9652 lacks
    CardType kind = CardType::H9652; // the 9632 has a layout for that speed
    CardDriver module = CardDriver::Stock;
    std::function<void()> onRefresh; // called when the engine asks for the speed
    int failNext = 0; // so many writes fail
    int attempts = 0; // writes, failed ones included
    std::vector<GainWrite> writes;

    QString identity() const override { return id; }
    QString displayName() const override { return label; }
    CardType type() const override { return kind; }
    CardDriver driver() const override { return module; }
    void refreshSpeed() override
    {
        if (onRefresh)
            std::exchange(onRefresh, nullptr)();
    }
    // What snd-hdspe does when a program sets up a stream
    void setUpStream()
    {
        for (int ch = 0; ch < 26; ++ch)
            poke(26 + ch, ch, 32768);
    }
    Speed speed() const override { return noLayout ? Speed::Quad : SimCard::speed(); }
    std::optional<int> readGain(int src, int dst) override
    {
        if (failReads || src == failSource)
            return std::nullopt;
        return SimCard::readGain(src, dst);
    }
    bool writeGain(int src, int dst, int value) override
    {
        ++attempts;
        if (failNext > 0) {
            --failNext;
            return false;
        }
        if (!SimCard::writeGain(src, dst, value))
            return false;
        writes.push_back({ src, dst, value });
        return true;
    }

    // Changes a gain behind the engine's back.
    void poke(int src, int dst, int value) { QVERIFY(SimCard::writeGain(src, dst, value)); }
    int gain(int src, int dst) { return SimCard::readGain(src, dst).value_or(-1); }
    void setNoLayout(bool on)
    {
        noLayout = on;
        emit speedChanged();
    }
};

// One card and config directory; the engine can be restarted.
struct Rig {
    static constexpr int kLookMs = 30;
    QTemporaryDir dir;
    TestCard card;
    Store store{ dir.path() };
    bool otherMixer = false;
    int looks = 0; // how often the engine has looked for it
    std::function<void()> onLook; // called when the engine looks for it
    std::unique_ptr<Engine> engine;

    Engine &start()
    {
        stop();
        card.writes.clear();
        engine = std::make_unique<Engine>(card, store, [this] {
            ++looks;
            if (onLook)
                std::exchange(onLook, nullptr)();
            return otherMixer;
        }, kLookMs);
        engine->start();
        settle();
        return *engine;
    }
    // Starts or ends the old mixer; returns once the engine has noticed, however slow this
    // computer is at the moment.
    void setOtherMixer(bool running)
    {
        otherMixer = running;
        const int before = looks;
        QTest::qWait(4 * kLookMs);
        QTRY_VERIFY(looks >= before + 2);
    }
    // How many gains are not 0 that the layout for this speed lacks.
    int hiddenGains(Speed speed)
    {
        std::set<std::pair<int, int>> shown;
        for (const GainWrite &g : Mixer(*layoutFor(CardType::H9652, speed)).gains())
            shown.insert({ g.src, g.dst });
        int hidden = 0;
        for (int src = 0; src < 52; ++src)
            for (int dst = 0; dst < 26; ++dst)
                hidden += card.gain(src, dst) != 0 && !shown.contains({ src, dst });
        return hidden;
    }
    // Whether every fader shows what the card holds.
    bool showsTheCard()
    {
        for (const GainWrite &g : engine->mixer().gains())
            if (std::abs(card.gain(g.src, g.dst) - g.value) > 1)
                return false;
        return true;
    }
    // Whether all that was written is what the mix wants there, or silence where
    // the layout has nothing.
    bool wroteTheMix()
    {
        std::map<std::pair<int, int>, int> wanted;
        for (const GainWrite &g : engine->mixer().gains())
            wanted[{ g.src, g.dst }] = g.value;
        return std::all_of(card.writes.begin(), card.writes.end(),
                           [&](const GainWrite &w) { return w.value == wanted[{ w.src, w.dst }]; });
    }
    void stop() { engine.reset(); } // saves what is pending
    // Of a card without a service: all gains are 0 then.
    void reboot()
    {
        QVERIFY(!engine);
        card.setPresent(false);
        card.setPresent(true);
    }
    // Every crosspoint, whether the layout has it or not.
    std::vector<int> allGains()
    {
        std::vector<int> gains;
        for (int src = 0; src < 52; ++src)
            for (int dst = 0; dst < 26; ++dst)
                gains.push_back(card.gain(src, dst));
        return gains;
    }
    static void settle() { QCoreApplication::processEvents(); }

    QString file() const { return store.path(card.id); }
    static QByteArray read(const QString &path)
    {
        QFile f(path);
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
    }
    void write(const QByteArray &text) const
    {
        QFile f(file());
        QVERIFY(f.open(QIODevice::WriteOnly));
        QCOMPARE(f.write(text), text.size());
    }
    QJsonObject json() const { return QJsonDocument::fromJson(read(file())).object(); }
    QJsonObject saved(const char *speed) const
    {
        return json()[QLatin1String("speeds")][QLatin1String(speed)].toObject();
    }
};

// JSON with ' for ". (moc cannot parse this file if it has raw strings.)
QByteArray quoted(QByteArray json)
{
    return json.replace('\'', '"');
}

ParamId level(int ch, int pair = 0, Row row = Row::Input)
{
    return { Kind::SendLevel, row, ch, pair };
}

ParamId pan(int ch, int pair = 0, Row row = Row::Input)
{
    return { Kind::SendPan, row, ch, pair };
}

bool sameState(const Mixer &a, const Mixer &b)
{
    const auto x = a.all(), y = b.all();
    return std::equal(x.begin(), x.end(), y.begin(), y.end(), [](const Change &l, const Change &r) {
        return l.id == r.id && l.value == r.value;
    });
}

// Main and Speaker B on the first two pairs, which are the same outputs at both
// rates. Main plays playbacks 1, 2 and 4 at 0 dB; the last two exist at both rates.
void monitored(Rig &rig)
{
    Engine &e = rig.start();
    e.setRole(0, Role::Main);
    e.setRole(1, Role::SpeakerB);
    e.set(level(3, 0, Row::Playback), 1.0, 0);
    e.set(pan(3, 0, Row::Playback), 0.25, 0);
    rig.settle();
}

void setOutput(Engine &e, int pair, double left, double right)
{
    e.set({ Kind::OutputLevel, Row::Output, 2 * pair }, left, 0);
    e.set({ Kind::OutputLevel, Row::Output, 2 * pair + 1 }, right, 0);
}

// What the card plays of the talk input on each side of the phones while Talk is held
std::map<int, int> talkGains(Rig &rig)
{
    Engine &e = *rig.engine;
    e.set({ Kind::Talkback }, 1, 0);
    rig.settle();
    std::map<int, int> gains;
    const Mixer &m = e.mixer();
    if (m.roles().talkInput >= 0) {
        const int src = m.layout().inputs[size_t(m.roles().talkInput)].hw;
        for (int pair : m.roles().phones)
            for (int side = 0; pair >= 0 && side < 2; ++side) {
                const int dst = m.layout().outputs[size_t(2 * pair + side)].hw;
                gains[dst] = rig.card.gain(src, dst);
            }
    }
    e.set({ Kind::Talkback }, 0, 0);
    rig.settle();
    return gains;
}

const QString kRunning = "The old hdspmixer is running. Close it: the two overwrite each "
                         "other's levels.";
const QString kChanged = "The old hdspmixer has changed levels on the card. Restart the mixer "
                         "service to restore the mix.";

} // namespace

class TestEngine : public QObject {
    Q_OBJECT
private slots:
    // --- Talkback's holders

    void talkbackEndsWithItsLastHolder()
    {
        Rig rig;
        Engine &e = rig.start();
        QSignalSpy changed(&e, &Engine::changed);
        const auto talks = [&] { return e.mixer().get({ Kind::Talkback }) == 1.0; };
        connect(&e, &Engine::changed, this, [&](const auto &, int origin) {
            QCOMPARE(e.holdsTalk(origin), talks());
        });
        for (const auto &[first, second] : { std::pair(1, kMidiOrigin), std::pair(kMidiOrigin, 1) }) {
            changed.clear();
            e.holdTalk(1);
            e.holdTalk(kMidiOrigin);
            e.holdTalk(kMidiOrigin); // counts once
            QCOMPARE(changed.size(), 1);
            QCOMPARE(changed[0][1].toInt(), 1);
            e.releaseTalk(2); // has never held it
            e.releaseTalk(first);
            QVERIFY(talks() && !e.holdsTalk(first) && e.holdsTalk(second));
            e.releaseTalk(second);
            QVERIFY(!talks() && !e.holdsTalk(second));
            QCOMPARE(changed.size(), 2);
            QCOMPARE(changed[1][1].toInt(), kEngineOrigin); // so that everyone is told
        }
    }

    void talkbackThatEndedHasNoHolders_data()
    {
        QTest::addColumn<int>("how");
        QTest::newRow("a rate without a mix") << 0;
        QTest::newRow("no layout") << 1;
        QTest::newRow("switched off") << 2;
    }
    void talkbackThatEndedHasNoHolders()
    {
        QFETCH(int, how);
        Rig rig;
        Engine &e = rig.start();
        e.holdTalk(1);
        e.holdTalk(kMidiOrigin);
        if (how == 0) {
            rig.card.setSpeed(Speed::Double);
        } else if (how == 1) {
            rig.card.setNoLayout(true);
            QVERIFY(!e.holdsTalk(kMidiOrigin));
            e.holdTalk(kMidiOrigin); // nothing to talk to
            rig.card.setNoLayout(false);
        } else {
            e.set({ Kind::Talkback }, 0.0, 0);
        }
        QVERIFY(!e.holdsTalk(1) && !e.holdsTalk(kMidiOrigin));
        QCOMPARE(e.mixer().get({ Kind::Talkback }), std::optional(0.0));
        e.holdTalk(2);
        QVERIFY(e.holdsTalk(2) && !e.holdsTalk(1) && !e.holdsTalk(kMidiOrigin));
        e.releaseTalk(2); // nobody else may keep it on
        QCOMPARE(e.mixer().get({ Kind::Talkback }), std::optional(0.0));
    }

    void talkbackKeepsItsHoldersAcrossRates()
    {
        Rig rig;
        Engine &e = rig.start();
        for (Speed speed : { Speed::Double, Speed::Single }) { // both get a mix
            e.set(level(0), 0.5, 0);
            rig.card.setSpeed(speed);
        }
        e.set(level(0), 0.4, 0);
        e.holdTalk(kMidiOrigin);
        rig.card.setSpeed(Speed::Double);
        QVERIFY(e.holdsTalk(kMidiOrigin));
        e.releaseTalk(kMidiOrigin);
        QCOMPARE(e.mixer().get({ Kind::Talkback }), std::optional(0.0));
    }

    // --- Store

    void storeRoundTrip()
    {
        QTemporaryDir dir;
        Store store(dir.filePath("made/when/needed"));
        QString warning;
        QVERIFY(!store.load("a", &warning));
        QVERIFY(warning.isEmpty()); // no file is no problem
        QVERIFY(store.save("a", { { "names", QJsonObject{ { "input/x", "Vox" } } } }));
        const auto loaded = store.load("a", &warning);
        QVERIFY(loaded);
        QVERIFY(warning.isEmpty());
        QCOMPARE((*loaded)["version"].toInt(), 1);
        QCOMPARE((*loaded)["names"]["input/x"].toString(), QStringLiteral("Vox"));
        QVERIFY(!store.load("b", nullptr));
    }

    void storeFileNamesAreSafeAndUnique()
    {
        const Store store("/nowhere");
        QSet<QString> paths;
        const QStringList ids = { "a b", "a/b", "a:b", "a_b", "a-b", "", "..", "../../x",
                                  QString(400, 'x'), QString(401, 'x'), QStringLiteral("ä") };
        const QRegularExpression safe("^[A-Za-z0-9_-][A-Za-z0-9._-]*\\.json$");
        for (const QString &id : ids) {
            const QString path = store.path(id);
            QVERIFY(path.startsWith("/nowhere/"));
            const QString name = path.mid(9);
            QVERIFY2(safe.match(name).hasMatch(), qPrintable(name));
            QVERIFY(name.size() < 200);
            paths.insert(path);
        }
        QCOMPARE(paths.size(), ids.size());
    }

    void saveFailureIsReported()
    {
        Rig rig;
        QFile blocker(rig.dir.filePath("file"));
        QVERIFY(blocker.open(QIODevice::WriteOnly));
        QVERIFY(!Store(blocker.fileName() + "/sub").save("a", {}));
    }

    // --- Start

    void firstStartAdopts()
    {
        Rig rig;
        rig.card.poke(3, 4, 12345);
        Engine &e = rig.start();
        QVERIFY(e.cardPresent());
        QCOMPARE(e.warnings(), QStringList());
        QCOMPARE(e.mixer().get(level(0, 0, Row::Playback)), std::optional(1.0));
        QCOMPARE(e.mixer().get(level(3, 2)), std::optional(12345.0 / kUnity));
        QCOMPARE(rig.card.attempts, 0);
    }

    // The driver starts silent after a reboot, so what was taken over must be in
    // the file even if the user never changed anything.
    void adoptedMixSurvivesAReboot()
    {
        Rig rig;
        rig.card.poke(3, 4, 12345);
        const std::vector<int> before = rig.allGains();
        rig.start();
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(rig.file()), 3000); // not only at the end
        rig.stop();
        QCOMPARE(rig.card.attempts, 0);
        QCOMPARE(rig.saved("single")["/playback/1/send/1/level"].toDouble(), 1.0);

        rig.reboot();
        Engine &e = rig.start();
        QCOMPARE(e.warnings(), QStringList());
        QCOMPARE(rig.allGains(), before);
    }

    // Else silence would be what is restored from then on.
    void silenceIsNotSavedAsTheFirstMix()
    {
        Rig rig;
        rig.reboot();
        rig.start();
        QTest::qWait(700);
        rig.stop();
        QCOMPARE(rig.card.attempts, 0);
        QVERIFY(!QFile::exists(rig.file()));

        // So what plays at the next start is taken over.
        rig.card.poke(3, 4, 12345);
        QCOMPARE(rig.start().mixer().get(level(3, 2)), std::optional(12345.0 / kUnity));
        QCOMPARE(rig.card.attempts, 0);
    }

    // Nor may it get into the file along with something else.
    void silenceIsNotSavedWithOtherThings()
    {
        Rig rig;
        rig.reboot();
        Engine &e = rig.start();
        e.setName(Row::Input, 0, "Vox", 0);
        QVERIFY(e.savePending());
        rig.card.setSpeed(Speed::Double);
        rig.settle();
        e.set(level(0), 0.5, 0);
        QVERIFY(e.savePending());
        QCOMPARE(rig.json()["speeds"].toObject().keys(), QStringList("double"));
        rig.card.setSpeed(Speed::Single);
        rig.settle();
        QCOMPARE(e.mixer().get(level(0)), std::optional(0.0));
        QCOMPARE(e.mixer().get(level(1)), std::optional(0.5)); // source 1 is strip 2 here
        rig.stop();

        // But an edit makes it the user's mix, silent or not.
        Rig edited;
        edited.reboot();
        edited.start().set(level(0), 0.5, 0);
        edited.engine->set(level(0), 0.0, 0);
        edited.stop();
        QCOMPARE(edited.json()["speeds"].toObject().keys(), QStringList("single"));

        // A monitor switch does not make it one.
        Rig monitor;
        monitor.reboot();
        monitor.start().set({ Kind::Dim }, 1, 0);
        QCOMPARE(monitor.engine->mixer().get({ Kind::Dim }), std::optional(1.0));
        monitor.stop();
        QVERIFY(!QFile::exists(monitor.file()));

        // What is not saved with a mix gets into the file without it.
        monitor.start().set({ Kind::Dim }, 1, 0);
        monitor.engine->set({ Kind::DimLevel }, 0.5, 0);
        monitor.engine->setRole(0, Role::Main);
        monitor.stop();
        QCOMPARE(monitor.json()["speeds"].toObject(), QJsonObject());
        QCOMPARE(monitor.json()["monitor"].toObject(), (QJsonObject{ { "/master/dimLevel", 0.5 } }));
        QCOMPARE(monitor.json()["roles"].toObject(), (QJsonObject{ { "main", "output/adat1.1" } }));
    }

    void whatIsSavedWithTheMix()
    {
        Rig rig;
        rig.reboot(); // all gains are 0
        Engine &e = rig.start();
        const QStringList others{ "/master/dim", "/master/dimLevel", "/master/mono", "/master/speakerB",
                                  "/talkback/on", "/talkback/level", "/group/fader/1", "/group/mute/2",
                                  "/group/solo/4" };
        for (const QString &path : others) {
            const ParamId id = fromPath(path.toStdString()).value();
            e.set(id, e.mixer().get(id) == 0.0 ? 1.0 : 0.0, 0);
        }
        e.set(level(0), 0.5, 0);
        rig.stop();
        QCOMPARE(rig.saved("single"), (QJsonObject{ { "/input/1/send/1/level", 0.5 }, { "/group/mute/2", 1 },
                                                    { "/master/dim", 1 }, { "/master/mono", 1 }, { "/master/speakerB", 1 } }));
        QCOMPARE(rig.json()["monitor"].toObject(),
                 (QJsonObject{ { "/master/dimLevel", 0 }, { "/talkback/level", 0 }, { "/group/fader/1", 0 },
                               { "/group/solo/4", 0 } }));

        // Nor is anything else taken from there.
        rig.write(quoted("{'version':1,'speeds':{'single':{'/talkback/on':1,'/master/dim':1,"
                         "'/master/dimLevel':0.5,'/input/1/mute':1}},"
                         "'monitor':{'/talkback/on':1,'/master/mono':1,'/input/2/mute':1,"
                         "'/master/dimLevel':0.2,'/group/solo/9':0,'x':1}}"));
        const Mixer &mixer = rig.start().mixer();
        QCOMPARE(mixer.get({ Kind::Mute }), std::optional(1.0));
        QCOMPARE(mixer.get({ Kind::Talkback }), std::optional(0.0));
        QCOMPARE(mixer.get({ Kind::Dim }), std::optional(1.0));
        QCOMPARE(mixer.get({ Kind::DimLevel }), std::optional(0.2));
        QCOMPARE(mixer.get({ Kind::Mono }), std::optional(0.0));
        QCOMPARE(mixer.get({ Kind::Mute, Row::Input, 1 }), std::optional(0.0));
    }

    void mixOfTheOtherMixerReplacesNoSavedOne()
    {
        Rig rig;
        rig.start().set(level(0), 0.5, 0);
        rig.stop();
        const QByteArray saved = Rig::read(rig.file());
        rig.card.poke(0, 0, 77);
        rig.card.attempts = 0;
        rig.otherMixer = true;
        rig.start();
        QTest::qWait(700);
        QCOMPARE(Rig::read(rig.file()), saved);
        rig.stop();
        QCOMPARE(Rig::read(rig.file()), saved);
        QVERIFY(!QFile::exists(rig.file() + ".prev"));

        // Another speed's mix is no reason not to save this one, nor is it lost.
        rig.write(quoted("{'version':1,'speeds':{'double':{'/input/1/mute':1}}}"));
        rig.start();
        rig.stop();
        QCOMPARE(rig.saved("double"), (QJsonObject{ { "/input/1/mute", 1 } }));
        QCOMPARE(rig.saved("single")["/input/1/send/1/level"].toDouble(), 77.0 / kUnity);
        QCOMPARE(rig.card.attempts, 0);
    }

    // The saved mix holds only 0 dB on both sides. While the card still has more,
    // that is left alone; only after a reboot is it 6 dB less.
    void adoptedGainsOverTheLimit()
    {
        Rig rig;
        rig.card.poke(5, 0, 65535);
        rig.card.poke(5, 1, 65535);
        rig.card.poke(6, 0, 65535);
        rig.card.poke(6, 1, 40000);
        const std::vector<int> before = rig.allGains();
        rig.start();
        rig.stop();
        QCOMPARE(rig.saved("single")["/input/6/send/1/level"].toDouble(), 2.0);
        for (int i = 0; i < 2; ++i) {
            rig.start();
            QTest::qWait(50);
            rig.stop();
        }
        QCOMPARE(rig.card.attempts, 0);
        QCOMPARE(rig.allGains(), before);

        rig.reboot();
        rig.start();
        QCOMPARE(rig.card.gain(5, 0), kUnity);
        QCOMPARE(rig.card.gain(5, 1), kUnity);
        QVERIFY(rig.card.gain(6, 0) + rig.card.gain(6, 1) <= 2 * kUnity + 1);
    }

    void savedStateEqualToTheCardWritesNothing()
    {
        Rig rig;
        rig.start().set(level(0), 0.5, 0);
        rig.settle();
        Engine &e = rig.start();
        QCOMPARE(e.mixer().get(level(0)), std::optional(0.5));
        QCOMPARE(rig.card.writes.size(), size_t(0));
    }

    void savedStateDifferingInOneGainWritesIt()
    {
        Rig rig;
        rig.start().set(level(0), 0.5, 0);
        rig.settle();
        rig.stop();
        rig.card.poke(0, 0, 77);
        rig.start();
        QCOMPARE(rig.card.writes.size(), size_t(1));
        QVERIFY(rig.card.writes[0] == (GainWrite{ 0, 0, 16384 }));
    }

    void everyKindOfControlIsRestored()
    {
        Rig rig;
        Engine &e = rig.start();
        e.set(level(0), 0.7, 0);
        e.set(level(1), 0.3, 0);
        e.set({ Kind::Link, Row::Input, 0 }, 1, 0); // strip 2 follows from here
        e.set(level(1), 0.1234567890123, 0);
        e.set(pan(0), 0.3, 0);
        e.set({ Kind::Link, Row::Input, 2 }, 1, 0);
        e.set({ Kind::Mute, Row::Input, 5 }, 1, 0);
        e.set({ Kind::Link, Row::Input, 4 }, 1, 0); // mutes differ and stay so
        e.set({ Kind::Solo, Row::Playback, 3 }, 1, 0);
        e.set(pan(7, 3, Row::Playback), 0.0, 0);
        e.set({ Kind::OutputLevel, Row::Output, 2 }, 0.25, 0);
        e.set({ Kind::Link, Row::Output, 2 }, 1, 0);
        e.set({ Kind::MuteMaster }, 0, 0);
        const Mixer before = e.mixer();
        rig.settle();
        QVERIFY(sameState(rig.start().mixer(), before));
        QCOMPARE(rig.card.writes.size(), size_t(0));
    }

    void defaultsAreNotSaved()
    {
        Rig rig;
        for (int ch = 0; ch < 26; ++ch)
            rig.card.poke(kPlayback + ch, ch, 0);
        Engine &e = rig.start();
        e.set(level(0), 1.0, 0);
        e.set(level(1), 1.0, 0);
        e.set(level(1), 0.0, 0);
        rig.stop();
        QCOMPARE(rig.json()["version"].toInt(), 1);
        QCOMPARE(rig.saved("single"), (QJsonObject{ { "/input/1/send/1/level", 1.0 } }));
    }

    void loadedValuesAreCheckedByTheMixer()
    {
        Rig rig;
        rig.write(quoted("{'version':1,'speeds':{'single':{"
                  "'/input/1/send/1/level':99, '/input/1/send/1/pan':-3, '/input/2/mute':0.9,"
                  "'/input/99/mute':1, '/input/1/dim':1, 'rubbish':5}}}"));
        Engine &e = rig.start();
        QCOMPARE(e.warnings(), QStringList());
        QCOMPARE(e.mixer().get(level(0)), std::optional(2.0));
        QCOMPARE(e.mixer().get(pan(0)), std::optional(0.0));
        QCOMPARE(e.mixer().get({ Kind::Mute, Row::Input, 1 }), std::optional(1.0));
        QVERIFY(QFile::exists(rig.file()));
    }

    // Review Focus 3
    void stateFollowsIdentityNotDisplayName()
    {
        Rig rig;
        rig.start().set(level(0), 0.5, 0);
        rig.settle();
        rig.card.label = "HDSP 9652 (card 3)";
        QCOMPARE(rig.start().mixer().get(level(0)), std::optional(0.5));
        rig.stop();
        rig.card.id = "another card";
        rig.card.poke(0, 0, 0);
        QCOMPARE(rig.start().mixer().get(level(0)), std::optional(0.0));
    }

    // Review Focus 4
    void badFileIsKeptAside_data()
    {
        QTest::addColumn<QByteArray>("text");
        QTest::newRow("empty") << QByteArray();
        QTest::newRow("truncated") << quoted("{'version':1,'speeds':{'single':{'/inp");
        QTest::newRow("array") << QByteArray("[]");
        QTest::newRow("version 99") << quoted("{'version':99,'speeds':{'single':{}}}");
        QTest::newRow("no version") << quoted("{'speeds':{'single':{}}}");
        QTest::newRow("names type") << quoted("{'version':1,'names':[]}");
        QTest::newRow("name type") << quoted("{'version':1,'names':{'input/adat1.1':3}}");
        QTest::newRow("speeds type") << quoted("{'version':1,'speeds':3}");
        QTest::newRow("speed type") << quoted("{'version':1,'speeds':{'single':[]}}");
        QTest::newRow("other speed type") << quoted("{'version':1,'speeds':{'double':1}}");
        QTest::newRow("value type")
            << quoted("{'version':1,'speeds':{'single':{'/input/1/mute':'1'}}}");
        QTest::newRow("roles type") << quoted("{'version':1,'roles':[]}");
        QTest::newRow("role type") << quoted("{'version':1,'roles':{'main':1}}");
        QTest::newRow("monitor type") << quoted("{'version':1,'monitor':1}");
        QTest::newRow("monitor value type")
            << quoted("{'version':1,'monitor':{'/master/dimLevel':true}}");
        QTest::newRow("groups type") << quoted("{'version':1,'groups':[]}");
        QTest::newRow("group kind type") << quoted("{'version':1,'groups':{'fader':{}}}");
        QTest::newRow("group type") << quoted("{'version':1,'groups':{'fader':['input/adat1.1']}}");
        QTest::newRow("group member type") << quoted("{'version':1,'groups':{'fader':[[1]]}}");
        QTest::newRow("snapshots type") << quoted("{'version':1,'snapshots':{}}");
        QTest::newRow("snapshot type") << quoted("{'version':1,'snapshots':[1]}");
        QTest::newRow("snapshot name type") << quoted("{'version':1,'snapshots':[{'name':1}]}");
        QTest::newRow("snapshot speeds type") << quoted("{'version':1,'snapshots':[{'speeds':[]}]}");
        QTest::newRow("snapshot speed type") << quoted("{'version':1,'snapshots':[{'speeds':{'single':1}}]}");
        QTest::newRow("snapshot value type")
            << quoted("{'version':1,'snapshots':[{'speeds':{'single':{'/input/1/mute':'1'}}}]}");
    }

    void badFileIsKeptAside()
    {
        QFETCH(QByteArray, text);
        Rig rig;
        rig.write(text);
        QFile old(rig.file() + ".bad"); // an earlier one is in the way
        QVERIFY(old.open(QIODevice::WriteOnly));
        old.write("old");
        old.close();

        Engine &e = rig.start();
        QVERIFY(!QFile::exists(rig.file()));
        QCOMPARE(Rig::read(rig.file() + ".bad"), QByteArray("old")); // it may be the better one
        QCOMPARE(Rig::read(rig.file() + ".bad.2"), text);
        QVERIFY2(e.warnings()[0].contains(rig.file() + ".bad.2"), qPrintable(e.warnings()[0]));
        QCOMPARE(e.warnings().size(), 1);
        QCOMPARE(e.mixer().get(level(0, 0, Row::Playback)), std::optional(1.0));
        QCOMPARE(rig.card.attempts, 0);
    }

    // It may be all that is left of the user's mix.
    void badFileThatCannotBeKeptAsideIsNotOverwritten()
    {
        if (::geteuid() == 0)
            QSKIP("Root can write anywhere.");
        Rig rig;
        const QByteArray text = "{ my mix, cut off";
        rig.write(text);
        const QString folder = QFileInfo(rig.file()).path();
        const auto setWritable = [&](bool on) {
            QVERIFY(QFile::setPermissions(folder, on ? QFile::Permissions(0x7700) : QFile::Permissions(0x5500)));
        };
        const auto restore = qScopeGuard([&] { setWritable(true); });
        setWritable(false);
        Engine &e = rig.start();
        QCOMPARE(e.warnings().size(), 1);
        QVERIFY2(e.warnings()[0].contains(rig.file()), qPrintable(e.warnings()[0]));
        QTRY_COMPARE_WITH_TIMEOUT(e.warnings().size(), 2, 3000); // saving what was adopted
        QVERIFY(e.warnings()[1].contains("could not be saved"));
        e.set(level(0), 0.5, 0);
        QVERIFY(!e.savePending());
        QCOMPARE(Rig::read(rig.file()), text);

        setWritable(true);
        QVERIFY(e.savePending());
        QCOMPARE(e.warnings().size(), 1);
        QCOMPARE(Rig::read(rig.file() + ".bad"), text);
        QCOMPARE(rig.saved("single")["/input/1/send/1/level"].toDouble(), 0.5);
    }

    // Review Focus 1
    void otherMixerRunning()
    {
        Rig rig;
        Engine &first = rig.start();
        first.set(level(0), 0.5, 0);
        first.setName(Row::Input, 0, "Vox", 0);
        rig.settle();
        rig.stop();
        rig.card.poke(0, 0, 77);
        const QByteArray saved = Rig::read(rig.file());

        rig.otherMixer = true;
        Engine &e = rig.start();
        QCOMPARE(e.warnings().size(), 1);
        QVERIFY(e.warnings()[0].contains("hdspmixer"));
        QCOMPARE(rig.card.writes.size(), size_t(0));
        QCOMPARE(e.mixer().get(level(0)), std::optional(77.0 / kUnity));
        QCOMPARE(e.name(Row::Input, 0), QStringLiteral("Vox"));

        // Untouched until something changes; then the old mix is kept aside.
        rig.stop();
        QCOMPARE(Rig::read(rig.file()), saved);
        QVERIFY(!QFile::exists(rig.file() + ".prev"));

        rig.start().set(level(9), 1.0, 0);
        rig.settle();
        QCOMPARE(rig.card.writes.size(), size_t(1));
        rig.stop();
        QCOMPARE(Rig::read(rig.file() + ".prev"), saved);
        QCOMPARE(rig.saved("single")["/input/1/send/1/level"].toDouble(), 77.0 / kUnity);
    }

    void previousFileIsCopiedOnlyOnce()
    {
        Rig rig;
        rig.start().set(level(0), 0.5, 0);
        rig.stop();
        const QByteArray saved = Rig::read(rig.file());
        rig.otherMixer = true;
        Engine &e = rig.start();
        for (double value : { 0.6, 0.7 }) {
            const QByteArray before = Rig::read(rig.file());
            e.set(level(0), value, 0);
            QTRY_VERIFY_WITH_TIMEOUT(Rig::read(rig.file()) != before, 3000);
        }
        QCOMPARE(Rig::read(rig.file() + ".prev"), saved);
    }

    void previousFilesAreNeverOverwritten()
    {
        Rig rig;
        rig.start().set(level(0), 0.5, 0);
        rig.stop();
        const QByteArray original = Rig::read(rig.file());
        rig.otherMixer = true;
        rig.start().set(level(0), 0.6, 0);
        rig.stop();
        const QByteArray second = Rig::read(rig.file());
        rig.start().set(level(0), 0.7, 0);
        rig.stop();
        QCOMPARE(Rig::read(rig.file() + ".prev"), original);
        QCOMPARE(Rig::read(rig.file() + ".prev.2"), second);

        // The newest copy is not made twice.
        rig.write(second);
        rig.start().set(level(0), 0.8, 0);
        rig.stop();
        QVERIFY(Rig::read(rig.file()) != second);
        QVERIFY(!QFile::exists(rig.file() + ".prev.3"));
        rig.start().set(level(0), 0.9, 0);
        rig.stop();
        QVERIFY(QFile::exists(rig.file() + ".prev.3"));
        QCOMPARE(Rig::read(rig.file() + ".prev"), original);
    }

    void vanishedFileDoesNotBlockSaving()
    {
        Rig rig;
        rig.start().set(level(0), 0.5, 0);
        rig.stop();
        rig.otherMixer = true;
        Engine &e = rig.start();
        QVERIFY(QFile::remove(rig.file()));
        e.set(level(0), 0.75, 0);
        rig.stop();
        QCOMPARE(rig.saved("single")["/input/1/send/1/level"].toDouble(), 0.75);
        QVERIFY(!QFile::exists(rig.file() + ".prev"));
    }

    // The warning is about now, not about the start.
    void otherMixerComesAndGoes()
    {
        Rig rig;
        const QStringList warning(kRunning);
        rig.otherMixer = true;
        Engine &e = rig.start();
        QCOMPARE(e.warnings(), warning);
        const Mixer before = e.mixer();
        QSignalSpy status(&e, &Engine::statusChanged);
        QSignalSpy reset(&e, &Engine::reset);
        rig.otherMixer = false;
        QTRY_COMPARE_WITH_TIMEOUT(e.warnings(), QStringList(), 5000);
        rig.otherMixer = true;
        QTRY_COMPARE_WITH_TIMEOUT(e.warnings(), warning, 5000);
        QCOMPARE(status.count(), 2);
        // It is only a warning.
        QCOMPARE(reset.count(), 0);
        QVERIFY(sameState(e.mixer(), before));
        QCOMPARE(rig.card.writes.size(), size_t(0));
    }

    // --- What the old mixer leaves behind

    void otherMixerChangedLevels_data()
    {
        QTest::addColumn<bool>("beside"); // the service has started beside it
        QTest::newRow("it starts later") << false;
        QTest::newRow("it runs already") << true;
    }
    void otherMixerChangedLevels()
    {
        QFETCH(bool, beside);
        Rig rig;
        rig.start().set(level(0), 0.5, 0);
        rig.settle();
        const Mixer mix = rig.engine->mixer();
        const std::vector<int> gains = rig.allGains();
        rig.stop();
        const QByteArray saved = Rig::read(rig.file());
        rig.otherMixer = beside;
        if (beside)
            rig.card.poke(3, 4, 1234);
        rig.card.attempts = 0;
        Engine &e = rig.start();
        rig.setOtherMixer(true);
        rig.card.poke(0, 0, 9999);
        const std::vector<int> changed = rig.allGains();
        const Mixer before = e.mixer();
        QSignalSpy reset(&e, &Engine::reset);
        QTest::qWait(100);
        QCOMPARE(e.warnings(), QStringList(kRunning));
        rig.setOtherMixer(false);
        QCOMPARE(e.warnings(), QStringList(kChanged));
        QTest::qWait(100); // it stays
        QCOMPARE(e.warnings(), QStringList(kChanged));
        QVERIFY(sameState(e.mixer(), before));
        QCOMPARE(reset.count(), 0);

        QTest::qWait(700); // longer than saving takes
        QCOMPARE(rig.allGains(), changed);
        rig.stop();
        QCOMPARE(rig.card.attempts, 0);
        QCOMPARE(Rig::read(rig.file()), saved);

        Engine &again = rig.start();
        QCOMPARE(again.warnings(), QStringList());
        QVERIFY(sameState(again.mixer(), mix));
        QCOMPARE(rig.allGains(), gains);
        QCOMPARE(rig.card.writes.size(), size_t(beside ? 2 : 1)); // only what was changed
        rig.stop();
        QCOMPARE(Rig::read(rig.file()), saved);
    }

    void editAfterTheOtherMixerChangedLevels()
    {
        Rig rig;
        Engine &e = rig.start();
        e.set(level(0), 0.5, 0);
        rig.settle();
        std::vector<int> gains = rig.allGains();
        rig.setOtherMixer(true);
        rig.card.poke(0, 0, 9999);
        rig.setOtherMixer(false);
        rig.card.writes.clear();
        e.set(pan(1), 0.0, 0);
        e.set(level(1), 0.25, 0);
        rig.settle();
        QCOMPARE(rig.card.writes.size(), size_t(1));
        QCOMPARE(rig.card.gain(1, 0), kUnity / 4);
        QCOMPARE(rig.card.gain(0, 0), 9999);
        QCOMPARE(e.warnings(), QStringList(kChanged));

        rig.start();
        QCOMPARE(rig.card.writes.size(), size_t(1));
        gains[1 * 26 + 0] = kUnity / 4;
        QCOMPARE(rig.allGains(), gains);
    }

    // Nor is there a warning about what rounding or the model's limit hide.
    void otherMixerChangedNothing()
    {
        Rig rig;
        for (const auto &[src, left, right] : { std::tuple(5, 65535, 65535), std::tuple(6, 65535, 40000),
                                                std::tuple(7, 12345, 23456), std::tuple(8, 1, 3) }) {
            rig.card.poke(src, 0, left);
            rig.card.poke(src, 1, right);
        }
        rig.otherMixer = true;
        Engine &e = rig.start();
        e.set(level(1), 1.234, 0);
        e.set({ Kind::SendPan, Row::Input, 1, 0 }, 0.321, 0);
        rig.settle();
        const int attempts = rig.card.attempts;
        rig.setOtherMixer(false);
        QCOMPARE(e.warnings(), QStringList());
        QCOMPARE(rig.card.attempts, attempts);
    }

    // The faders cannot show it, but it is louder than what we have set.
    void otherMixerWentOverTheLimit()
    {
        Rig rig;
        rig.otherMixer = true;
        Engine &e = rig.start();
        e.set(level(0), 2.0, 0);
        e.set({ Kind::SendPan, Row::Input, 0, 0 }, 0.5, 0);
        rig.settle();
        QCOMPARE(rig.card.gain(0, 0), 32768);
        rig.card.poke(0, 0, 65535);
        rig.card.poke(0, 1, 65535);
        rig.setOtherMixer(false);
        QCOMPARE(e.warnings(), QStringList(kChanged));
    }

    void levelsAgreeAgain()
    {
        Rig rig;
        rig.otherMixer = true;
        Engine &e = rig.start();
        const int before = rig.card.gain(3, 4);
        rig.card.poke(3, 4, 9999);
        rig.setOtherMixer(false);
        QCOMPARE(e.warnings(), QStringList(kChanged));
        rig.card.poke(3, 4, before);
        QTRY_COMPARE_WITH_TIMEOUT(e.warnings(), QStringList(), 1000);
        QCOMPARE(rig.card.attempts, 0);
    }

    // An edit that is not at the card yet is no change by somebody else.
    void ownEditWhileTheOtherMixerCloses_data()
    {
        QTest::addColumn<bool>("changed");
        QTest::newRow("unchanged") << false;
        QTest::newRow("changed") << true;
    }
    void ownEditWhileTheOtherMixerCloses()
    {
        QFETCH(bool, changed);
        Rig rig;
        rig.otherMixer = true;
        Engine &e = rig.start();
        if (changed)
            rig.card.poke(3, 4, 9999);
        bool pending = false;
        rig.onLook = [&] {
            e.set(level(0), 0.4, 0);
            pending = rig.card.attempts == 0; // so the comparison comes before the write
            rig.otherMixer = false;
        };
        QTest::qWait(150);
        QVERIFY(pending);
        QCOMPARE(e.warnings(), changed ? QStringList(kChanged) : QStringList());
        QCOMPARE(e.mixer().get(level(0)), std::optional(0.4));
        QCOMPARE(rig.card.writes.size(), size_t(1));
    }

    void failedWriteWhileTheOtherMixerCloses()
    {
        Rig rig;
        rig.otherMixer = true;
        Engine &e = rig.start();
        rig.card.failWrites(true);
        e.set(level(0), 0.4, 0);
        rig.setOtherMixer(false);
        QCOMPARE(e.warnings().size(), 1);
        QVERIFY(e.warnings()[0].contains("does not accept"));
        rig.card.failWrites(false);
        QTRY_COMPARE_WITH_TIMEOUT(e.warnings(), QStringList(), 3000);
        QVERIFY(rig.showsTheCard());
    }

    void cannotReadWhenTheOtherMixerCloses_data() { ownEditWhileTheOtherMixerCloses_data(); }
    void cannotReadWhenTheOtherMixerCloses()
    {
        QFETCH(bool, changed);
        Rig rig;
        rig.otherMixer = true;
        Engine &e = rig.start();
        if (changed)
            rig.card.poke(3, 4, 9999);
        rig.card.failSource = 40; // not the first one that is read
        rig.setOtherMixer(false);
        QCOMPARE(e.warnings(), QStringList(kRunning));
        rig.card.failSource = -1;
        QTRY_COMPARE_WITH_TIMEOUT(e.warnings(), changed ? QStringList(kChanged) : QStringList(), 1000);
        QCOMPARE(rig.card.attempts, 0);
    }

    void otherMixerComesBack()
    {
        Rig rig;
        rig.otherMixer = true;
        Engine &e = rig.start();
        const int before = rig.card.gain(3, 4);
        rig.card.poke(3, 4, 9999);
        rig.setOtherMixer(false);
        rig.setOtherMixer(true);
        QCOMPARE(e.warnings(), QStringList({ kRunning, kChanged }));
        rig.setOtherMixer(false);
        rig.card.failReads = true;
        rig.setOtherMixer(true);
        QCOMPARE(e.warnings(), QStringList({ kRunning, kChanged }));
        rig.card.failReads = false;
        rig.card.poke(3, 4, before);
        QTRY_COMPARE_WITH_TIMEOUT(e.warnings(), QStringList(kRunning), 1000);
        rig.setOtherMixer(false);
        QCOMPARE(e.warnings(), QStringList());

        rig.setOtherMixer(true);
        rig.card.poke(3, 4, 7777);
        rig.setOtherMixer(false);
        QCOMPARE(e.warnings(), QStringList(kChanged));
        QCOMPARE(rig.card.attempts, 0);
    }

    // The saved mix of either rate is not what the card plays, and nobody has
    // decided against that. So each rate takes over what is there.
    void rateChangesAfterTheOtherMixer_data()
    {
        QTest::addColumn<int>("when");
        QTest::newRow("warning is shown") << 0;
        QTest::newRow("not noticed yet") << 1;
        QTest::newRow("card could not be read") << 2;
    }
    void rateChangesAfterTheOtherMixer()
    {
        QFETCH(int, when);
        Rig rig;
        Engine &e = rig.start();
        rig.card.setSpeed(Speed::Double);
        e.set(level(3), 0.123, 0);
        rig.settle();
        rig.card.setSpeed(Speed::Single);
        e.set(level(0), 0.4, 0);
        rig.settle();
        rig.setOtherMixer(true);
        rig.card.poke(0, 0, 9999);
        if (when == 1) {
            rig.otherMixer = false;
        } else {
            rig.card.failReads = when == 2;
            rig.setOtherMixer(false);
            QCOMPARE(e.warnings(), QStringList(when == 2 ? kRunning : kChanged));
            rig.card.failReads = false;
        }
        rig.card.attempts = 0;
        for (const Speed speed : { Speed::Double, Speed::Single }) {
            rig.card.setSpeed(speed);
            QTest::qWait(150);
            QCOMPARE(rig.card.attempts, 0);
            QVERIFY(rig.showsTheCard());
            QCOMPARE(e.warnings(), QStringList());
        }
        QCOMPARE(rig.card.gain(0, 0), 9999);

        // Both mixes are kept aside.
        rig.stop();
        QByteArray kept;
        for (const QString &name : QDir(rig.dir.path()).entryList({ "*.prev*" }))
            kept += Rig::read(rig.dir.filePath(name));
        QVERIFY(kept.contains("0.123"));
        QVERIFY(kept.contains("0.4"));

        // From then on each rate has its mix again.
        rig.start();
        rig.engine->set(level(0), 0.7, 0);
        rig.settle();
        rig.card.setSpeed(Speed::Double);
        rig.settle();
        rig.engine->set(level(0), 0.2, 0);
        rig.settle();
        rig.card.setSpeed(Speed::Single);
        rig.settle();
        QCOMPARE(rig.engine->mixer().get(level(0)), std::optional(0.7));
        QVERIFY(rig.showsTheCard());
    }

    // A card that comes back has lost its gains, so there is nothing to take over.
    void lostAfterTheOtherMixer_data()
    {
        QTest::addColumn<bool>("otherSpeed");
        QTest::newRow("same rate") << false;
        QTest::newRow("another rate") << true;
    }
    void lostAfterTheOtherMixer()
    {
        QFETCH(bool, otherSpeed);
        Rig rig;
        Engine &e = rig.start();
        rig.card.setSpeed(Speed::Double);
        e.set(level(3), 0.6, 0);
        rig.settle();
        rig.card.setSpeed(Speed::Single);
        e.set(level(3), 0.5, 0);
        rig.settle();
        rig.setOtherMixer(true);
        rig.card.poke(0, 0, 9999);
        rig.setOtherMixer(false);
        QCOMPARE(e.warnings(), QStringList(kChanged));
        rig.card.setPresent(false);
        QCOMPARE(e.warnings(), QStringList());
        rig.setOtherMixer(true); // in the meantime
        QCOMPARE(e.warnings(), QStringList(kRunning));
        rig.setOtherMixer(false);
        QCOMPARE(e.warnings(), QStringList());
        if (otherSpeed) {
            const QSignalBlocker quiet(rig.card);
            rig.card.setSpeed(Speed::Double);
        }
        rig.card.setPresent(true);
        QTest::qWait(150);
        QCOMPARE(e.mixer().get(level(3)), std::optional(otherSpeed ? 0.6 : 0.5));
        QVERIFY(rig.showsTheCard());
        QCOMPARE(e.warnings(), QStringList());
    }

    // Adoption takes over what is audible, so nothing may be written.
    void adoptionChangesNothingAtTheCard()
    {
        Rig rig;
        Engine &e = rig.start();
        e.set(level(0), 1.7, 0);
        e.set({ Kind::SendPan, Row::Input, 0, 0 }, 0.3, 0);
        e.set({ Kind::SendLevel, Row::Playback, 2, 1 }, 0.7, 0);
        e.set({ Kind::Mute, Row::Playback, 2 }, 1, 0);
        e.set({ Kind::Solo, Row::Playback, 4 }, 1, 0);
        rig.settle();
        rig.card.poke(5, 0, 65535); // more than the model can hold
        rig.card.poke(5, 1, 65535);
        rig.card.poke(6, 3, 12345);
        rig.card.writes.clear();
        const std::vector<int> before = rig.allGains();
        rig.card.setSpeed(Speed::Double); // for the first time
        QTest::qWait(1200); // longer than any retry
        QCOMPARE(rig.card.writes.size(), size_t(0));
        QCOMPARE(rig.allGains(), before);
        QCOMPARE(e.mixer().get({ Kind::Mute, Row::Playback, 2 }), std::optional(0.0));
        QCOMPARE(e.mixer().get({ Kind::Solo, Row::Playback, 4 }), std::optional(0.0));
    }

    void findsTheStockMixerInProc()
    {
        QTemporaryDir proc;
        const auto process = [&](const QString &pid, const QByteArray &comm) {
            QVERIFY(QDir(proc.path()).mkpath(pid));
            QFile f(proc.filePath(pid + "/comm"));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(comm);
        };
        process("1", "systemd\n");
        process("20", "hdspmixerd\n");
        process("21", "hdspmixer-ng\n");
        QVERIFY(!stockMixerRunning(proc.path()));
        process("300", "hdspmixer\n");
        QVERIFY(stockMixerRunning(proc.path()));
    }

    // --- Edits

    void editsInOnePassAreOneWrite()
    {
        Rig rig;
        Engine &e = rig.start();
        for (int i = 1; i <= 100; ++i)
            e.set(level(0), i / 100.0, 0);
        QCOMPARE(rig.card.attempts, 0);
        rig.settle();
        QCOMPARE(rig.card.writes.size(), size_t(1));
        QVERIFY(rig.card.writes[0] == (GainWrite{ 0, 0, kUnity }));
    }

    void soloWritesOnlyWhatChanges()
    {
        Rig rig;
        Engine &e = rig.start();
        e.set({ Kind::Solo, Row::Playback, 0 }, 1, 0);
        rig.settle();
        QCOMPARE(rig.card.writes.size(), size_t(25)); // the other playbacks go silent
        for (const GainWrite &w : rig.card.writes)
            QVERIFY(w.value == 0 && w.src == kPlayback + w.dst && w.dst != 0);
    }

    void changedCarriesWhatTheMixerReports()
    {
        Rig rig;
        Engine &e = rig.start();
        std::vector<std::pair<std::vector<Change>, int>> seen;
        connect(&e, &Engine::changed, this,
                [&](const std::vector<Change> &c, int origin) { seen.push_back({ c, origin }); });

        e.set({ Kind::Link, Row::Input, 0 }, 1, 7);
        QCOMPARE(seen.size(), size_t(1)); // at once
        QCOMPARE(seen[0].first.size(), size_t(2));
        QCOMPARE(seen[0].second, 7);
        e.set(level(0), 99, 8);
        QCOMPARE(seen.size(), size_t(2));
        QCOMPARE(seen[1].first.size(), size_t(2));
        QCOMPARE(seen[1].first[0].value, 2.0);
        QVERIFY(seen[1].first[1].id == level(1));

        e.setCell(Row::Input, 4, 1, 0.5, 9);
        QCOMPARE(seen.size(), size_t(3));
        QCOMPARE(seen[2].second, 9);
        rig.settle();
        QCOMPARE(rig.card.gain(4, 1), kUnity / 2);
        QCOMPARE(rig.card.gain(4, 0), 0);
    }

    // Both strips in one step: one signal, and the card never plays half of it.
    void restoredSend()
    {
        Rig rig;
        Engine &e = rig.start();
        for (int ch : { 4, 5 }) {
            e.set(level(ch), 1.0, 0);
            e.set(pan(ch), 0.25, 0);
        }
        e.set({ Kind::Link, Row::Input, 4 }, 1, 0);
        const SendState saved = e.mixer().send(Row::Input, 4, 0).value();
        e.setCell(Row::Input, 4, 0, 0.1, 0);
        rig.settle();
        QCOMPARE(rig.card.gain(5, 1), 3277); // mirrored
        rig.card.writes.clear();
        std::vector<std::pair<std::vector<Change>, int>> seen;
        connect(&e, &Engine::changed, this,
                [&](const std::vector<Change> &c, int origin) { seen.push_back({ c, origin }); });
        e.restoreSend(Row::Input, 4, 0, saved, 7);
        QCOMPARE(seen.size(), size_t(1));
        QCOMPARE(seen[0].first.size(), size_t(4));
        QCOMPARE(seen[0].second, 7);
        QCOMPARE(rig.card.writes.size(), size_t(0));
        rig.settle();
        for (int ch : { 4, 5 }) {
            QCOMPARE(rig.card.gain(ch, 0), 24576);
            QCOMPARE(rig.card.gain(ch, 1), 8192);
        }
        e.restoreSend(Row::Input, 4, 0, saved, 7); // as it is
        e.restoreSend(Row::Input, 4, 0, { 0.5, 0.5, {} }, 7); // not of linked strips
        e.restoreSend(Row::Input, 40, 0, saved, 7);
        QCOMPARE(seen.size(), size_t(1));
        rig.stop();
        for (const char *strip : { "5", "6" }) {
            const QString path = QStringLiteral("/input/%1/send/1/").arg(strip);
            QCOMPARE(rig.saved("single")[path + "level"].toDouble(), 1.0);
            QCOMPARE(rig.saved("single")[path + "pan"].toDouble(), 0.25);
        }
    }

    // Left and right of a send that the card held above the model's limit are
    // written together here as well.
    void restoredSendCorrectsBothSides()
    {
        Rig rig;
        rig.card.poke(5, 0, 65535);
        rig.card.poke(5, 1, 65535);
        Engine &e = rig.start();
        const SendState saved = e.mixer().send(Row::Input, 5, 0).value();
        e.restoreSend(Row::Input, 5, 0, { saved.level, 0.0, {} }, 0);
        rig.settle();
        QCOMPARE(rig.card.gain(5, 0), 65535);
        QCOMPARE(rig.card.gain(5, 1), 0);
        e.restoreSend(Row::Input, 5, 0, saved, 0);
        rig.settle();
        QCOMPARE(rig.card.gain(5, 0), kUnity);
        QCOMPARE(rig.card.gain(5, 1), kUnity);
    }

    void uselessEditsAreIgnored()
    {
        Rig rig;
        Engine &e = rig.start();
        int signalled = 0;
        connect(&e, &Engine::changed, this, [&] { ++signalled; });
        e.set(level(26), 1, 0);
        e.set({ Kind::Mute, Row::Output, 0 }, 1, 0);
        e.set(level(0), std::nan(""), 0);
        e.set(level(0), std::numeric_limits<double>::infinity(), 0);
        e.set(level(0), 0.0, 0); // as it was
        e.setCell(Row::Input, 0, 99, 1, 0);
        QCOMPARE(signalled, 0);
        rig.stop();
        QCOMPARE(rig.card.attempts, 0);
        QVERIFY(!rig.saved("single").contains("/input/1/send/1/level"));
    }

    // The model holds at most 2.0 per send, so it cannot represent this.
    void gainsTheModelCannotHoldStayUntilEdited()
    {
        Rig rig;
        rig.card.poke(5, 0, 65535);
        rig.card.poke(5, 1, 65535);
        Engine &e = rig.start();
        e.set(level(0), 1.0, 0);
        rig.settle();
        QCOMPARE(rig.card.writes.size(), size_t(1));
        QCOMPARE(rig.card.writes[0].src, 0);
        QCOMPARE(rig.card.gain(5, 0), 65535);
        e.set(level(5), 1.0, 0);
        rig.settle();
        QCOMPARE(rig.card.gain(5, 0), kUnity / 2);
        QCOMPARE(rig.card.gain(5, 1), kUnity / 2);
    }

    void gainsTheModelCannotHoldSurviveARestart()
    {
        Rig rig;
        rig.card.poke(5, 0, 65535);
        rig.card.poke(5, 1, 65535);
        rig.start().set(level(0), 1.0, 0);
        rig.settle();
        rig.stop();
        QCOMPARE(rig.saved("single")["/input/6/send/1/level"].toDouble(), 2.0);

        rig.card.attempts = 0;
        Engine &e = rig.start();
        QCOMPARE(rig.card.attempts, 0);
        QCOMPARE(rig.card.gain(5, 0), 65535);
        QCOMPARE(rig.card.gain(5, 1), 65535);

        // The same holds when the mix is restored by a speed change.
        rig.card.setSpeed(Speed::Double);
        rig.card.setSpeed(Speed::Single);
        rig.settle();
        QCOMPARE(rig.card.attempts, 0);
        QCOMPARE(e.mixer().get(level(5)), std::optional(2.0));
    }

    void savedLevelReplacesGainsTheModelCannotHold()
    {
        Rig rig;
        rig.card.poke(5, 0, 65535);
        rig.card.poke(5, 1, 65535);
        rig.start().set(level(5), 0.5, 0);
        rig.settle();
        rig.stop();
        rig.card.poke(5, 0, 65535);
        rig.card.poke(5, 1, 65535);
        rig.start();
        QCOMPARE(rig.card.writes.size(), size_t(2));
        QCOMPARE(rig.card.gain(5, 0), kUnity / 4);
        QCOMPARE(rig.card.gain(5, 1), kUnity / 4);
    }

    // The card holds 65535 where the app shows 32768, so editing one side has
    // to correct the other as well.
    void editingOneSideCorrectsBoth()
    {
        Rig rig;
        rig.card.poke(5, 0, 65535);
        rig.card.poke(5, 1, 65535);
        rig.card.poke(6, 0, 65535); // stays untouched
        rig.card.poke(6, 1, 65535);
        Engine &e = rig.start();
        e.setCell(Row::Input, 5, 1, 0, 0);
        rig.settle();
        QCOMPARE(rig.card.gain(5, 0), kUnity);
        QCOMPARE(rig.card.gain(5, 1), 0);
        QCOMPARE(rig.card.writes.size(), size_t(2));

        rig.card.attempts = 0;
        Engine &again = rig.start();
        QCOMPARE(rig.card.attempts, 0);
        QCOMPARE(rig.card.gain(5, 0), kUnity);
        QCOMPARE(rig.card.gain(5, 1), 0);

        // Only the edited side is written once both are right.
        again.setCell(Row::Input, 5, 1, 0.5, 0);
        rig.settle();
        QCOMPARE(rig.card.writes.size(), size_t(1));
        QCOMPARE(rig.card.gain(5, 1), kUnity / 2);
        QCOMPARE(rig.card.gain(6, 0), 65535);
        QCOMPARE(rig.card.gain(6, 1), 65535);
    }

    void restoringOneSideCorrectsBoth()
    {
        Rig rig;
        rig.start().set(level(5), 1.0, 0); // panned left: 32768 and 0
        rig.engine->set(pan(5), 0.0, 0);
        rig.settle();
        rig.stop();
        rig.card.poke(5, 0, 65535);
        rig.card.poke(5, 1, 65535);
        rig.start();
        QCOMPARE(rig.card.gain(5, 0), kUnity);
        QCOMPARE(rig.card.gain(5, 1), 0);
        QCOMPARE(rig.card.writes.size(), size_t(2));
    }

    void failedWritesAreRetriedSlowly()
    {
        Rig rig;
        Engine &e = rig.start();
        rig.card.failWrites(true);
        e.set(level(0), 1.0, 0);
        QTest::qWait(300);
        QCOMPARE(rig.card.attempts, 1);
        QCOMPARE(e.warnings().size(), 1);
        rig.card.failWrites(false);
        QTRY_COMPARE_WITH_TIMEOUT(rig.card.gain(0, 0), kUnity, 3000);
        QCOMPARE(rig.card.attempts, 2);
        QCOMPARE(e.warnings(), QStringList());
    }

    // --- Saving

    void savesAfterTheLastChange()
    {
        Rig rig;
        Engine &e = rig.start();
        QElapsedTimer sinceLast;
        for (int i = 1; i <= 4; ++i) {
            e.set(level(0), i / 10.0, 0);
            sinceLast.start();
            QTest::qWait(200);
            // On a stalled machine the timer may rightly have fired.
            if (sinceLast.elapsed() < 400)
                QVERIFY(!QFile::exists(rig.file()));
        }
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(rig.file()), 3000);
        QVERIFY(sinceLast.elapsed() >= 450);
        QCOMPARE(rig.saved("single")["/input/1/send/1/level"].toDouble(), 0.4);
    }

    // A controller that never rests must not keep the mix from being saved.
    void savesDuringEndlessMovement()
    {
        Rig rig;
        Engine &e = rig.start();
        QElapsedTimer moving;
        moving.start();
        qint64 firstSave = -1;
        for (int i = 0; moving.elapsed() < 8000 && firstSave < 0; ++i) {
            e.set(level(0), 0.25 + i % 100 / 200.0, 0);
            QTest::qWait(20);
            if (QFile::exists(rig.file()))
                firstSave = moving.elapsed();
        }
        QVERIFY2(firstSave > 4000, qPrintable(QString::number(firstSave)));
        QVERIFY(rig.saved("single").contains("/input/1/send/1/level"));
    }

    // Trying again at every change would be as bad.
    void savesNoMoreOftenAfterAFailure()
    {
        Rig rig;
        Engine &e = rig.start();
        QVERIFY(QDir().mkdir(rig.file())); // nothing can be saved there
        e.set(level(0), 0.5, 0);
        QTRY_VERIFY_WITH_TIMEOUT(e.warnings().join(' ').contains("could not be saved"), 3000);
        QVERIFY(QDir().rmdir(rig.file()));
        e.set(level(0), 0.6, 0);
        QTest::qWait(100);
        QVERIFY(!QFile::exists(rig.file())); // waits as usual
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(rig.file()), 3000);
        QVERIFY(!e.warnings().join(' ').contains("could not be saved"));
    }

    void savesAtShutdown()
    {
        Rig rig;
        rig.start().set(level(0), 0.5, 0);
        rig.stop();
        QCOMPARE(rig.saved("single")["/input/1/send/1/level"].toDouble(), 0.5);
    }

    // Else the card would play something else than the saved mix until the next
    // start.
    void lastChangeReachesTheCardAtShutdown()
    {
        Rig rig;
        rig.start().set(level(0), 0.5, 0);
        QVERIFY(rig.engine->savePending());
        QCOMPARE(rig.card.gain(0, 0), kUnity / 2);
        rig.engine->set(level(0), 1.0, 0);
        rig.stop();
        QCOMPARE(rig.card.gain(0, 0), kUnity);
    }

    void nothingIsWrittenAtShutdownUnlessInSync()
    {
        Rig rig;
        rig.start().set(level(0), 0.5, 0);
        rig.card.setPresent(false);
        rig.stop();
        QCOMPARE(rig.card.attempts, 0);
        QCOMPARE(rig.saved("single")["/input/1/send/1/level"].toDouble(), 0.5);

        rig.card.setPresent(true);
        rig.card.failReads = true;
        rig.start().set(level(0), 1.0, 0);
        rig.stop();
        QCOMPARE(rig.card.attempts, 0);
    }

    void saveFailureWarns()
    {
        Rig rig;
        QFile blocker(rig.dir.filePath("file"));
        QVERIFY(blocker.open(QIODevice::WriteOnly));
        Store store(blocker.fileName() + "/sub");
        Engine e(rig.card, store, [] { return false; });
        e.start();
        QSignalSpy status(&e, &Engine::statusChanged);
        e.set(level(0), 0.5, 0);
        QTRY_COMPARE_WITH_TIMEOUT(e.warnings().size(), 1, 3000);
        QCOMPARE(status.count(), 1);
    }

    // --- Speed. Review Focus 2

    void eachSpeedKeepsItsMix()
    {
        Rig rig;
        Engine &e = rig.start();
        e.set(level(0), 0.5, 0);
        e.set(level(20), 0.25, 0);
        e.set({ Kind::Mute, Row::Playback, 2 }, 1, 0);
        const Mixer single = e.mixer();
        rig.settle();
        rig.card.writes.clear();

        QSignalSpy reset(&e, &Engine::reset);
        rig.card.setSpeed(Speed::Double);
        rig.settle();
        QCOMPARE(reset.count(), 1);
        QCOMPARE(e.mixer().layout().inputs.size(), size_t(14));
        QCOMPARE(rig.card.writes.size(), size_t(0)); // first use adopts
        const std::vector<GainWrite> gains = e.mixer().gains();
        for (const GainWrite &g : gains)
            QCOMPARE(g.value, rig.card.gain(g.src, g.dst));
        e.set(level(0), 0.75, 0);
        const Mixer twice = e.mixer();
        rig.settle();

        rig.card.setSpeed(Speed::Single);
        rig.settle();
        QCOMPARE(reset.count(), 2);
        QVERIFY(sameState(e.mixer(), single));
        rig.card.setSpeed(Speed::Double);
        QVERIFY(sameState(e.mixer(), twice));

        // Both are in the file, and the one not loaded survives a save.
        QVERIFY(sameState(rig.start().mixer(), twice));
        rig.engine->set(level(1), 0.1, 0);
        rig.stop();
        rig.card.setSpeed(Speed::Single);
        QVERIFY(sameState(rig.start().mixer(), single));
    }

    // --- The driver snd-hdspe

    void resetsBySndHdspeAreUndone()
    {
        Rig rig;
        rig.card.module = CardDriver::SndHdspe;
        Engine &e = rig.start();
        setOutput(e, 0, 0.1, 0.1);
        e.set(level(5, 2, Row::Playback), 0.25, 0);
        rig.settle();
        const std::vector<int> mix = rig.allGains();
        const Mixer shown = e.mixer();
        for (int i = 0; i < 3; ++i) {
            rig.card.setUpStream();
            QVERIFY(rig.allGains() != mix);
            QTRY_VERIFY_WITH_TIMEOUT(rig.allGains() == mix, 500);
        }
        QVERIFY(sameState(e.mixer(), shown));
        QCOMPARE(e.warnings(), QStringList());
        rig.card.writes.clear();
        QTest::qWait(100);
        QCOMPARE(rig.card.writes.size(), size_t(0));

        // A fader that moves right after it does not hide it.
        rig.card.setUpStream();
        e.set(level(0, 0, Row::Playback), 0.5, 0);
        rig.settle();
        QTRY_VERIFY_WITH_TIMEOUT(rig.showsTheCard(), 500);
    }

    // The new rate's mix is right then, not the one that is loaded.
    void resetBySndHdspeAtANewRate()
    {
        Rig rig;
        rig.card.module = CardDriver::SndHdspe;
        Engine &e = rig.start();
        rig.card.setSpeed(Speed::Double);
        rig.settle();
        e.set(level(3), 0.75, 0);
        setOutput(e, 0, 0.2, 0.2);
        rig.settle();
        const Mixer doubleSpeed = e.mixer();
        rig.card.setSpeed(Speed::Single);
        rig.settle();
        setOutput(e, 0, 0.1, 0.1);
        rig.settle();

        rig.card.onRefresh = [&] { rig.card.setSpeed(Speed::Double); };
        rig.card.setUpStream();
        QTRY_VERIFY_WITH_TIMEOUT(e.speed() == Speed::Double, 500);
        rig.settle();
        QVERIFY(sameState(e.mixer(), doubleSpeed));
        QVERIFY(rig.showsTheCard());
    }

    // It can say 0 for a gain that it does not know.
    void zerosAreWrittenWithSndHdspe()
    {
        for (const bool other : { false, true }) {
            Rig rig;
            rig.card.module = other ? CardDriver::SndHdspe : CardDriver::Stock;
            const std::vector<int> before = rig.allGains();
            rig.start();
            QTest::qWait(50);
            QCOMPARE(rig.card.writes.size(), size_t(other ? 52 * 26 - 26 : 0));
            QVERIFY(std::all_of(rig.card.writes.begin(), rig.card.writes.end(),
                                [](const GainWrite &w) { return w.value == 0; }));
            QCOMPARE(rig.allGains(), before);
        }
    }

    void otherChangesAreLeftAlone_data()
    {
        QTest::addColumn<bool>("sndHdspe");
        QTest::addColumn<bool>("oldMixer");
        QTest::newRow("snd-hdspm") << false << false;
        QTest::newRow("old mixer runs") << true << true;
    }
    void otherChangesAreLeftAlone()
    {
        QFETCH(bool, sndHdspe);
        QFETCH(bool, oldMixer);
        Rig rig;
        rig.card.module = sndHdspe ? CardDriver::SndHdspe : CardDriver::Stock;
        Engine &e = rig.start();
        setOutput(e, 0, 0.1, 0.1);
        rig.settle();
        rig.setOtherMixer(oldMixer);
        rig.card.writes.clear();
        rig.card.setUpStream();
        QTest::qWait(150);
        QCOMPARE(rig.card.writes.size(), size_t(0));
        QCOMPARE(rig.card.gain(26, 0), kUnity);
    }

    // The window has no control for these, so nothing may play through them.
    void crosspointsOutsideTheLayoutAreSilenced()
    {
        Rig rig;
        Engine &e = rig.start();
        for (int ch = 0; ch < 26; ++ch)
            e.set(level(ch, ch / 2), 0.5, 0);
        rig.settle();
        const std::vector<int> single = rig.allGains();
        QVERIFY(rig.hiddenGains(Speed::Double) > 20);

        // Without a mix of its own, this rate takes over everything as it plays.
        rig.card.writes.clear();
        rig.card.setSpeed(Speed::Double);
        rig.settle();
        QCOMPARE(rig.card.writes.size(), size_t(0));
        QCOMPARE(rig.allGains(), single);
        e.set(level(3), 0.75, 0);
        rig.settle();
        rig.card.setSpeed(Speed::Single);
        rig.settle();
        QCOMPARE(rig.allGains(), single);

        for (int i = 0; i < 2; ++i) {
            rig.card.writes.clear();
            rig.card.setSpeed(Speed::Double);
            rig.settle();
            QCOMPARE(rig.hiddenGains(Speed::Double), 0);
            QVERIFY(rig.showsTheCard());
            QCOMPARE(rig.card.gain(7, 1), kUnity * 3 / 4); // strip 4 is source 7 here
            for (const GainWrite &w : rig.card.writes) // and none for what is silent already
                QVERIFY(w.value != 0 || single[size_t(w.src * 26 + w.dst)] != 0);
            const size_t written = rig.card.writes.size();
            QTest::qWait(1200); // longer than any retry
            QCOMPARE(rig.card.writes.size(), written);
            rig.card.setSpeed(Speed::Single);
            rig.settle();
            QCOMPARE(rig.allGains(), single);
        }

        // Also if the service ends in between: the mix was saved first.
        rig.card.setSpeed(Speed::Double);
        rig.settle();
        const QJsonObject saved = rig.saved("single");
        QCOMPARE(saved["/input/26/send/13/level"].toDouble(), 0.5);
        rig.start();
        rig.card.setSpeed(Speed::Single);
        rig.settle();
        QCOMPARE(rig.allGains(), single);
    }

    void crosspointsOutsideTheLayoutAreLeftAlone_data()
    {
        QTest::addColumn<QString>("why");
        for (const char *why : { "start", "old mixer runs", "old mixer changed levels",
                                 "old mixer has just ended", "mix cannot be saved",
                                 "mix was never read" })
            QTest::newRow(why) << QString(why);
    }
    void crosspointsOutsideTheLayoutAreLeftAlone()
    {
        QFETCH(QString, why);
        Rig rig;
        Engine &e = rig.start();
        rig.card.setSpeed(Speed::Double); // so that both rates have a mix
        e.set(level(3), 0.75, 0);
        rig.settle();
        if (why != "start")
            rig.card.setSpeed(Speed::Single);
        rig.settle();
        if (why == "start") {
            rig.stop();
            rig.card.poke(0, 0, 4711);
            rig.start();
        } else if (why == "old mixer runs") {
            rig.setOtherMixer(true);
        } else if (why == "old mixer changed levels") {
            rig.setOtherMixer(true);
            rig.card.poke(0, 0, 4711);
            rig.setOtherMixer(false);
            QCOMPARE(e.warnings(), QStringList(kChanged));
        } else if (why == "old mixer has just ended") {
            rig.setOtherMixer(true);
            rig.otherMixer = false;
        } else if (why == "mix cannot be saved") {
            QFile::remove(rig.file()); // if it is there yet
            QVERIFY(QDir().mkdir(rig.file()));
        } else if (why == "mix was never read") {
            rig.stop();
            QVERIFY(QFile::exists(rig.file()));
            rig.write(quoted("{'version':1,'speeds':{'double':{'/input/4/send/1/level':0.75}}}"));
            rig.card.failReads = true;
            rig.start();
            rig.card.failReads = false;
        }
        const int hidden = rig.hiddenGains(Speed::Double);
        QVERIFY(hidden > 0);
        if (why != "start")
            rig.card.setSpeed(Speed::Double);
        QTest::qWait(1200);
        QCOMPARE(rig.card.speed(), Speed::Double);
        QCOMPARE(rig.hiddenGains(Speed::Double), hidden);
        QVERIFY(rig.showsTheCard());
    }

    void silencingTriesAgain_data()
    {
        QTest::addColumn<bool>("reads");
        QTest::addColumn<bool>("otherMixer"); // starts before it has worked
        QTest::newRow("reads fail") << true << false;
        QTest::newRow("writes fail") << false << false;
        QTest::newRow("reads fail, old mixer starts") << true << true;
        QTest::newRow("writes fail, old mixer starts") << false << true;
    }
    void silencingTriesAgain()
    {
        QFETCH(bool, reads);
        QFETCH(bool, otherMixer);
        Rig rig;
        Engine &e = rig.start();
        rig.card.setSpeed(Speed::Double);
        rig.settle();
        rig.card.setSpeed(Speed::Single);
        rig.settle();
        const int hidden = rig.hiddenGains(Speed::Double);
        rig.card.attempts = 0;
        if (reads)
            rig.card.failSource = 0; // it has no strip at double speed
        else
            rig.card.failWrites(true);
        rig.card.setSpeed(Speed::Double);
        rig.settle();
        QCOMPARE(e.warnings().size(), 1);
        if (reads)
            QCOMPARE(rig.card.attempts, 0);
        rig.otherMixer = otherMixer;
        rig.card.failSource = -1;
        rig.card.failWrites(false);
        QCOMPARE(rig.hiddenGains(Speed::Double), hidden);
        QTRY_COMPARE_WITH_TIMEOUT(e.warnings(), otherMixer ? QStringList(kRunning) : QStringList(), 3000);
        QTest::qWait(100);
        QCOMPARE(rig.hiddenGains(Speed::Double), otherMixer ? hidden : 0);
    }

    void otherSpeedsArePreservedUntouched()
    {
        Rig rig;
        rig.write(quoted("{'version':1,'speeds':{'double':{"
                  "'/input/1/send/1/level':99, '/new/thing':3}}}"));
        const QJsonObject before = rig.saved("double");
        rig.start().set(level(0), 0.5, 0);
        rig.stop();
        QCOMPARE(rig.saved("double"), before);
        QVERIFY(!rig.saved("single").isEmpty());
    }

    void speedWithoutLayout()
    {
        Rig rig;
        Engine &e = rig.start();
        e.set(level(0), 0.5, 0);
        const Mixer single = e.mixer();
        rig.settle();
        rig.card.writes.clear();

        rig.card.setNoLayout(true);
        QCOMPARE(e.warnings().size(), 1);
        e.set(level(0), 1.0, 0);
        e.set({ Kind::MuteMaster }, 0, 0);
        rig.settle();
        QCOMPARE(rig.card.writes.size(), size_t(0));

        rig.card.setNoLayout(false);
        rig.settle();
        QCOMPARE(e.warnings(), QStringList());
        QVERIFY(sameState(e.mixer(), single));
        QCOMPARE(rig.card.writes.size(), size_t(0));
        rig.stop();
        QVERIFY(!rig.json()["speeds"].toObject().contains("quad"));
    }

    // --- Roles and monitor switches

    void rolesComeBack()
    {
        Rig rig;
        Engine &e = rig.start();
        QVERIFY(e.mixer().roles() == Roles{});
        QSignalSpy signalled(&e, &Engine::rolesChanged);
        e.setRole(0, Role::Main);
        e.setRole(12, Role::Phones1);
        e.setRole(2, Role::Phones4);
        e.setRole(1, Role::SpeakerB);
        e.setTalkInput(24);
        QCOMPARE(signalled.count(), 5);
        const Roles roles{ 0, 1, { 12, -1, -1, 2 }, 24 };
        QVERIFY(e.mixer().roles() == roles);
        // As they are, or of nothing that exists
        e.setRole(0, Role::Main);
        e.setRole(3, Role::None);
        e.setTalkInput(24);
        e.setRole(-1, Role::Main);
        e.setRole(13, Role::Main);
        e.setTalkInput(26);
        QCOMPARE(signalled.count(), 5);
        rig.stop();
        QCOMPARE(rig.json()["roles"].toObject(),
                 (QJsonObject{ { "main", "output/adat1.1" }, { "speakerB", "output/adat1.3" },
                               { "phones1", "output/spdif.1" }, { "phones4", "output/adat1.5" },
                               { "talkInput", "input/spdif.1" } }));

        Engine &again = rig.start();
        QVERIFY(again.mixer().roles() == roles);
        again.setRole(1, Role::Main); // from pair 1, and no longer Speaker B
        again.setRole(2, Role::None);
        again.setTalkInput(-1);
        QVERIFY(again.mixer().roles() == (Roles{ 1, -1, { 12, -1, -1, -1 }, -1 }));
        rig.stop();
        QVERIFY(rig.start().mixer().roles() == (Roles{ 1, -1, { 12, -1, -1, -1 }, -1 }));
    }

    void rolesAreHeardAtOnce()
    {
        Rig rig;
        Engine &e = rig.start();
        e.set({ Kind::Dim }, 1, 0);
        rig.settle();
        QCOMPARE(rig.card.attempts, 0);
        e.setRole(0, Role::Main);
        rig.settle();
        QCOMPARE(rig.card.gain(kPlayback, 0), 3277);
        e.setRole(1, Role::SpeakerB);
        rig.settle();
        QCOMPARE(rig.card.gain(kPlayback + 2, 2), 0);
    }

    void monitorSwitchesComeBack()
    {
        Rig rig;
        monitored(rig);
        Engine &e = *rig.engine;
        for (Kind kind : { Kind::Dim, Kind::Mono, Kind::SpeakerB, Kind::Talkback })
            e.set({ kind }, 1, 0);
        e.set({ Kind::DimLevel }, 0.25, 0);
        e.set({ Kind::TalkbackLevel }, 0.75, 0);
        e.set({ Kind::MuteGroup, {}, 2 }, 1, 0);
        e.set({ Kind::FaderGroup, {}, 1 }, 0, 0);
        const Mixer before = e.mixer();
        const Mixer &after = rig.start().mixer();
        QCOMPARE(after.get({ Kind::Talkback }), std::optional(0.0));
        Mixer expected = before;
        expected.set({ Kind::Talkback }, 0);
        QVERIFY(sameState(after, expected));
        QVERIFY(after.roles() == before.roles());
    }

    void rolesOfChannelsThatARateLacks()
    {
        Rig rig;
        Engine &e = rig.start();
        e.setRole(3, Role::Main); // adat1.7
        e.setRole(0, Role::Phones1);
        e.setTalkInput(7); // adat1.8
        const Roles roles = e.mixer().roles();
        rig.card.setSpeed(Speed::Double);
        QVERIFY((e.mixer().roles() == Roles{ .phones = { 0, -1, -1, -1 } }));
        e.setTalkInput(-1); // as it is
        rig.card.setSpeed(Speed::Single);
        QVERIFY(e.mixer().roles() == roles);
        rig.card.setSpeed(Speed::Double);
        rig.start();
        rig.card.setSpeed(Speed::Single);
        QVERIFY(rig.engine->mixer().roles() == roles);
    }

    // What the rest of the program keeps in the file is not lost either.
    void planOneFile()
    {
        Rig rig;
        rig.start().set(level(0), 0.5, 0);
        rig.stop();
        const QJsonObject saved = rig.json();
        QVERIFY(!saved.contains("roles"));
        QVERIFY(!saved.contains("monitor"));
        Engine &e = rig.start();
        QCOMPARE(e.warnings(), QStringList());
        QVERIFY(e.mixer().roles() == Roles{});
        rig.stop();
        QCOMPARE(rig.card.writes.size(), size_t(0));
        QCOMPARE(rig.json(), saved);
    }

    void stockMixerAtStartWithSwitchesOn()
    {
        Rig rig;
        monitored(rig);
        for (Kind kind : { Kind::Dim, Kind::Mono, Kind::SpeakerB })
            rig.engine->set({ kind }, 1, 0);
        rig.settle();
        rig.stop();
        const QByteArray saved = Rig::read(rig.file());
        const std::vector<int> atCard = rig.allGains();
        rig.otherMixer = true;
        Engine &e = rig.start();
        QTest::qWait(700);
        QCOMPARE(rig.card.writes.size(), size_t(0));
        QVERIFY(rig.showsTheCard());
        QCOMPARE(e.mixer().get({ Kind::Dim }), std::optional(0.0));
        QCOMPARE(e.mixer().roles().speakerB, -1);
        rig.stop();
        // The mix, its switches and the role still belong together.
        QCOMPARE(Rig::read(rig.file()), saved);
        rig.otherMixer = false;
        rig.start();
        QCOMPARE(rig.card.writes.size(), size_t(0));
        QCOMPARE(rig.allGains(), atCard);
    }

    // The old mixer may have changed the gains, so nobody knows what the switches
    // have done to them.
    void adoptionWithSwitchesOn()
    {
        Rig rig;
        monitored(rig);
        for (Kind kind : { Kind::Dim, Kind::Mono, Kind::SpeakerB })
            rig.engine->set({ kind }, 1, 0);
        rig.settle();
        rig.card.writes.clear();
        QSignalSpy reset(rig.engine.get(), &Engine::reset);
        rig.otherMixer = true;
        rig.card.setSpeed(Speed::Double);
        QCOMPARE(reset.count(), 1);
        rig.settle();
        QCOMPARE(rig.card.writes.size(), size_t(0));
        rig.otherMixer = false;
        for (bool restarted : { false, true }) {
            if (restarted)
                rig.start();
            for (Kind kind : { Kind::Dim, Kind::Mono, Kind::SpeakerB })
                QCOMPARE(rig.engine->mixer().get({ kind }), std::optional(0.0));
            QCOMPARE(rig.engine->mixer().roles().speakerB, -1);
            QCOMPARE(rig.engine->mixer().roles().main, 0);
            QVERIFY(rig.showsTheCard());
            QCOMPARE(rig.card.writes.size(), size_t(0));
        }
        QCOMPARE(rig.saved("double").value("noSpeakerB").toDouble(), 1.0);
        QCOMPARE(rig.json()["roles"].toObject().value("speakerB").toString(), QStringLiteral("output/adat1.3"));

        rig.engine->setRole(1, Role::SpeakerB); // the user wants it again
        rig.stop();
        QVERIFY(!rig.saved("double").contains("noSpeakerB"));
        QCOMPARE(rig.start().mixer().roles().speakerB, 1);
    }

    // Adoption changes nothing that is heard, so it must not leave a jump for the next
    // press of the switch either.
    void speakerBIsNotLouderAfterAdoption_data()
    {
        QTest::addColumn<QString>("how");
        for (const char *how : { "rate", "old mixer runs at the start", "rate after the old mixer" })
            QTest::newRow(how) << QString(how);
    }
    void speakerBIsNotLouderAfterAdoption()
    {
        QFETCH(QString, how);
        Rig rig;
        monitored(rig);
        setOutput(*rig.engine, 1, 0.1, 0.1);
        // Playback 2, which exists at both rates
        const auto gainOfB = [&] {
            rig.engine->set({ Kind::SpeakerB }, 1, 0);
            rig.settle();
            const int gain = rig.card.gain(kPlayback + 1, 3);
            rig.engine->set({ Kind::SpeakerB }, 0, 0);
            rig.settle();
            return gain;
        };
        QCOMPARE(gainOfB(), 3277);
        if (how == "old mixer runs at the start") {
            rig.stop();
            rig.otherMixer = true;
            rig.start();
        } else {
            if (how == "rate after the old mixer") {
                rig.setOtherMixer(true);
                rig.card.poke(5, 10, 77);
                rig.setOtherMixer(false);
            }
            rig.card.setSpeed(Speed::Double);
            rig.settle();
        }
        QCOMPARE(rig.engine->mixer().roles().speakerB, 1);
        QCOMPARE(gainOfB(), 3277);
        QCOMPARE(rig.card.gain(kPlayback + 1, 1), kUnity);
    }

    // A rate's first mix has the switches on, too, and they count only once.
    void switchesStayWithTheirMix_data()
    {
        QTest::addColumn<QList<int>>("kinds");
        QTest::addColumn<bool>("restart");
        using enum Kind;
        for (bool restart : { false, true }) {
            const char *with = restart ? "with restarts" : "running";
            QTest::addRow("dim, %s", with) << QList<int>{ int(Dim) } << restart;
            QTest::addRow("mono, %s", with) << QList<int>{ int(Mono) } << restart;
            QTest::addRow("B, %s", with) << QList<int>{ int(SpeakerB) } << restart;
            QTest::addRow("all, %s", with)
                << QList<int>{ int(Dim), int(Mono), int(SpeakerB) } << restart;
        }
    }
    void switchesStayWithTheirMix()
    {
        QFETCH(QList<int>, kinds);
        QFETCH(bool, restart);
        Rig rig;
        monitored(rig);
        for (int kind : kinds)
            rig.engine->set({ Kind(kind) }, 1, 0);
        rig.settle();
        const Mixer single = rig.engine->mixer();
        rig.card.writes.clear();
        rig.card.setSpeed(Speed::Double);
        rig.settle();
        QCOMPARE(rig.card.writes.size(), size_t(0));
        QVERIFY(rig.showsTheCard());
        const Mixer twice = rig.engine->mixer();
        for (Kind kind : { Kind::Dim, Kind::Mono, Kind::SpeakerB })
            QCOMPARE(twice.get({ kind }), std::optional(kinds.contains(int(kind)) ? 1.0 : 0.0));
        QCOMPARE(twice.roles().speakerB, 1);

        for (int i = 0; i < 2; ++i) {
            for (const auto &[speed, mixer] : { std::pair(Speed::Single, &single), std::pair(Speed::Double, &twice) }) {
                if (restart) {
                    rig.start(); // at the old rate
                    QCOMPARE(rig.card.writes.size(), size_t(0));
                    if (i == 1)
                        rig.stop(); // and the rate changes meanwhile
                }
                rig.card.writes.clear();
                rig.card.setSpeed(speed);
                if (!rig.engine)
                    rig.start();
                rig.settle();
                QVERIFY(sameState(rig.engine->mixer(), *mixer));
                QVERIFY(rig.engine->mixer().roles() == mixer->roles());
                QVERIFY(rig.wroteTheMix());
                QVERIFY(rig.showsTheCard());
            }
        }
    }

    // Both rates have a mix, and dim is on for both.
    void dimHoldsAcrossRates()
    {
        Rig rig;
        monitored(rig);
        Engine &e = *rig.engine;
        rig.card.setSpeed(Speed::Double);
        e.set(level(0, 0, Row::Playback), 0.9, 0);
        rig.settle();
        rig.card.setSpeed(Speed::Single);
        rig.settle();
        e.set({ Kind::Dim }, 1, 0);
        rig.settle();
        rig.card.writes.clear();
        rig.card.setSpeed(Speed::Double);
        rig.settle();
        QCOMPARE(e.mixer().get({ Kind::Dim }), std::optional(1.0));
        int toMain = 0;
        for (const GainWrite &w : rig.card.writes) {
            if (w.dst > 1)
                continue;
            ++toMain;
            QVERIFY(w.value <= 3277);
        }
        QVERIFY(toMain > 0);
        QVERIFY(rig.showsTheCard());
    }

    void switchesSetAtTheOtherRate_data()
    {
        QTest::addColumn<bool>("restart");
        QTest::newRow("running") << false;
        QTest::newRow("with restarts") << true;
    }
    void switchesSetAtTheOtherRate()
    {
        QFETCH(bool, restart);
        for (Kind kind : { Kind::Dim, Kind::Mono, Kind::SpeakerB }) {
            Rig rig;
            monitored(rig);
            const auto change = [&](Speed speed) {
                rig.card.setSpeed(speed);
                rig.settle();
                if (restart)
                    rig.start();
            };
            rig.engine->set({ kind }, 1, 0);
            rig.settle();
            change(Speed::Double);
            QCOMPARE(rig.engine->mixer().get({ kind }), std::optional(1.0));
            change(Speed::Single);
            QCOMPARE(rig.engine->mixer().get({ kind }), std::optional(1.0));
            change(Speed::Double);
            QCOMPARE(rig.engine->mixer().get({ kind }), std::optional(1.0));
            rig.engine->set({ kind }, 0, 0);
            change(Speed::Single);
            QCOMPARE(rig.engine->mixer().get({ kind }), std::optional(0.0));
            rig.engine->set({ kind }, 1, 0);
            change(Speed::Double);
            QCOMPARE(rig.engine->mixer().get({ kind }), std::optional(1.0));
        }
    }

    void speakerBRoleSetAtTheOtherRate()
    {
        Rig rig;
        monitored(rig);
        Engine &e = *rig.engine;
        e.set({ Kind::SpeakerB }, 1, 0);
        rig.settle();
        rig.setOtherMixer(true); // so that the switch goes off, and B's pair plays its own sends
        rig.card.setSpeed(Speed::Double);
        rig.setOtherMixer(false);
        QCOMPARE(e.mixer().roles().speakerB, -1);
        e.setRole(1, Role::None); // as it is, so the other rate keeps it
        rig.card.setSpeed(Speed::Single);
        QCOMPARE(e.mixer().roles().speakerB, 1);
        e.setRole(4, Role::SpeakerB); // pair 2 at the other rate
        rig.card.setSpeed(Speed::Double);
        QCOMPARE(e.mixer().roles().speakerB, 2);
        rig.card.setSpeed(Speed::Single);
        rig.settle();
        rig.setOtherMixer(true);
        rig.card.poke(kPlayback + 9, 9, 1234); // of that pair
        rig.setOtherMixer(false);
        rig.card.setSpeed(Speed::Double); // takes over the gains again
        QCOMPARE(e.mixer().roles().speakerB, -1);
        e.setRole(2, Role::Phones1); // a pair has one role, at every rate
        rig.card.setSpeed(Speed::Single);
        QCOMPARE(e.mixer().roles().speakerB, -1);
        QCOMPARE(e.mixer().roles().phones[0], 4);
    }

    // What the user does at one rate must do the same at the other.
    void speakerBOffAfterTheFirstVisit()
    {
        Rig rig;
        monitored(rig);
        Engine &e = *rig.engine;
        const auto toBoth = [&](int main, int b) { // playback 2, which both rates have
            return rig.card.gain(kPlayback + 1, 1) == main && rig.card.gain(kPlayback + 1, 3) == b;
        };
        const auto change = [&](Speed speed) {
            rig.card.writes.clear();
            rig.card.setSpeed(speed);
            rig.settle();
            return rig.wroteTheMix() && rig.showsTheCard();
        };
        e.set({ Kind::SpeakerB }, 1, 0);
        rig.settle();
        QVERIFY(toBoth(0, kUnity));
        QVERIFY(change(Speed::Double));
        QVERIFY(rig.card.writes.empty());
        QVERIFY(change(Speed::Single));
        QVERIFY(toBoth(0, kUnity));
        e.set({ Kind::SpeakerB }, 0, 0);
        rig.settle();
        QVERIFY(toBoth(kUnity, 0));
        QVERIFY(change(Speed::Double));
        QVERIFY(toBoth(kUnity, 0));
        QVERIFY(change(Speed::Single));
        QVERIFY(toBoth(kUnity, 0));
    }

    // Else Main would play with the gains of Speaker B's faders, or the reverse.
    void outputLevelsComeAlongOnTheFirstVisit_data()
    {
        QTest::addColumn<QList<double>>("levels"); // Main, then Speaker B
        QTest::addColumn<bool>("linked");
        QTest::addColumn<bool>("dim");
        QTest::addColumn<bool>("startsWithB");
        using Levels = QList<double>;
        for (bool b : { true, false }) {
            const char *first = b ? "B first" : "Main first";
            QTest::addRow("Main low, %s", first) << Levels{ 0.1, 0.1, 1, 1 } << false << false << b;
            QTest::addRow("B low, %s", first) << Levels{ 1, 1, 0.1, 0.1 } << false << false << b;
            QTest::addRow("sides differ, %s", first) << Levels{ 0.2, 0.7, 0.9, 0.4 } << false << false << b;
            QTest::addRow("linked, %s", first) << Levels{ 0.1, 0.1, 0.5, 0.5 } << true << false << b;
            QTest::addRow("dim, %s", first) << Levels{ 0.1, 0.3, 1, 0.5 } << false << true << b;
        }
    }
    void outputLevelsComeAlongOnTheFirstVisit()
    {
        QFETCH(QList<double>, levels);
        QFETCH(bool, linked);
        QFETCH(bool, dim);
        QFETCH(bool, startsWithB);
        Rig rig;
        monitored(rig);
        Engine &e = *rig.engine;
        for (int out = 0; out < 4; ++out) {
            if (linked && out % 2 == 0)
                e.set({ Kind::Link, Row::Output, out }, 1, 0);
            if (!linked || out % 2 == 0)
                e.set({ Kind::OutputLevel, Row::Output, out }, levels[out], 0);
        }
        e.set({ Kind::Dim }, dim, 0);
        // What playbacks 2 and 4 play on both pairs, with B off and on
        const auto played = [&] {
            std::vector<int> gains;
            for (int src : { 1, 3 })
                for (int dst = 0; dst < 4; ++dst)
                    gains.push_back(rig.card.gain(kPlayback + src, dst));
            return gains;
        };
        std::map<bool, std::vector<int>> single;
        for (bool b : { !startsWithB, startsWithB }) {
            e.set({ Kind::SpeakerB }, b, 0);
            rig.settle();
            single[b] = played();
        }
        QCOMPARE(single[false][1], int(std::lround(kUnity * levels[1] * (dim ? 0.1 : 1))));

        rig.card.writes.clear();
        rig.card.setSpeed(Speed::Double);
        rig.settle();
        QCOMPARE(rig.card.writes.size(), size_t(0));
        QVERIFY(rig.showsTheCard());
        for (int out = 0; out < 4; ++out)
            QCOMPARE(e.mixer().get({ Kind::OutputLevel, Row::Output, out }), std::optional(levels[out]));
        for (bool b : { !startsWithB, startsWithB }) {
            e.set({ Kind::SpeakerB }, b, 0);
            rig.settle();
            QVERIFY(rig.wroteTheMix());
            const std::vector<int> now = played();
            for (size_t i = 0; i < now.size(); ++i)
                QVERIFY2(std::abs(now[i] - single[b][i]) <= 5,
                         qPrintable(QString("%1: %2, not %3").arg(i).arg(now[i]).arg(single[b][i])));
            rig.card.writes.clear();
        }
    }

    void otherRoleForSpeakerBAfterTheFirstVisit()
    {
        Rig rig;
        monitored(rig);
        Engine &e = *rig.engine;
        e.set({ Kind::SpeakerB }, 1, 0);
        rig.settle();
        rig.card.setSpeed(Speed::Double);
        rig.settle();
        // The pair is shown as what it is, so this is a decision about Speaker B.
        QCOMPARE(e.mixer().roles().speakerB, 1);
        rig.card.writes.clear();
        e.setRole(1, Role::Phones1);
        rig.settle();
        QVERIFY(rig.wroteTheMix());
        QCOMPARE(rig.card.gain(kPlayback + 1, 1), kUnity); // Main plays at once
        QCOMPARE(rig.card.gain(kPlayback + 1, 3), 0);
        rig.card.writes.clear();
        rig.card.setSpeed(Speed::Single);
        rig.settle();
        QVERIFY(rig.wroteTheMix());
        QCOMPARE(rig.card.gain(kPlayback + 1, 1), kUnity);
        QCOMPARE(rig.card.gain(kPlayback + 1, 3), 0);
        QVERIFY(e.mixer().roles() == (Roles{ 0, -1, { 1, -1, -1, -1 }, -1 }));
    }

    void dimPressedAfterTheFirstVisit()
    {
        Rig rig;
        monitored(rig);
        Engine &e = *rig.engine;
        e.set({ Kind::Dim }, 1, 0);
        rig.settle();
        for (Speed speed : { Speed::Double, Speed::Single, Speed::Double }) {
            rig.card.writes.clear();
            rig.card.setSpeed(speed);
            rig.settle();
            QVERIFY(rig.wroteTheMix());
            QCOMPARE(rig.card.gain(kPlayback + 1, 1), 3277);
        }
        // It comes up here, where the user asks for it, and not at the change.
        e.set({ Kind::Dim }, 0, 0);
        rig.settle();
        QVERIFY(std::abs(rig.card.gain(kPlayback + 1, 1) - kUnity) <= 5);
        rig.card.writes.clear();
        rig.card.setSpeed(Speed::Single);
        rig.settle();
        QVERIFY(rig.wroteTheMix());
        QCOMPARE(rig.card.gain(kPlayback + 1, 1), kUnity);
    }

    // The role that adoption took away stays away, and does not cost the dim.
    void firstVisitWithoutTheSpeakerBRole()
    {
        Rig rig;
        monitored(rig);
        rig.engine->set({ Kind::SpeakerB }, 1, 0);
        rig.settle();
        rig.otherMixer = true;
        Engine &e = rig.start(); // so that B's pair plays its own sends
        QCOMPARE(e.mixer().roles().speakerB, -1);
        rig.setOtherMixer(false);
        e.set({ Kind::Dim }, 1, 0);
        rig.settle();
        rig.card.writes.clear();
        rig.card.setSpeed(Speed::Double);
        rig.settle();
        QCOMPARE(rig.card.writes.size(), size_t(0));
        QVERIFY(rig.showsTheCard());
        QCOMPARE(e.mixer().roles().speakerB, -1);
        QCOMPARE(e.mixer().get({ Kind::Dim }), std::optional(1.0));
    }

    // The gains are taken over later then. What the user has done until then is
    // not in them.
    void firstVisitThatCannotBeRead_data()
    {
        QTest::addColumn<QString>("meanwhile");
        for (const char *what : { "nothing", "talk", "dim off and on", "dim level", "output level", "output link",
                                  "old mixer", "lost" })
            QTest::newRow(what) << QString(what);
    }
    void firstVisitThatCannotBeRead()
    {
        QFETCH(QString, meanwhile);
        Rig rig;
        monitored(rig);
        Engine &e = *rig.engine;
        e.set({ Kind::Dim }, 1, 0);
        e.set({ Kind::OutputLevel, Row::Output, 1 }, 0.5, 0);
        rig.settle();
        rig.card.writes.clear();
        rig.card.failReads = true;
        rig.card.setSpeed(Speed::Double);
        rig.settle();
        if (meanwhile == "dim off and on") {
            e.set({ Kind::Dim }, 0, 0);
            e.set({ Kind::Dim }, 1, 0);
        } else if (meanwhile == "talk") {
            e.set({ Kind::Talkback }, 1, 0);
        } else if (meanwhile == "dim level") {
            e.set({ Kind::DimLevel }, 0.5, 0);
        } else if (meanwhile == "output level") {
            e.set({ Kind::OutputLevel, Row::Output, 0 }, 0.1, 0);
        } else if (meanwhile == "output link") { // moves the right side to 1
            e.set({ Kind::Link, Row::Output, 0 }, 1, 0);
        } else if (meanwhile == "old mixer") {
            rig.otherMixer = true;
        } else if (meanwhile == "lost") {
            rig.card.setPresent(false);
            rig.card.setPresent(true);
        }
        rig.card.failReads = false;
        QSignalSpy reset(&e, &Engine::reset);
        QTRY_COMPARE_WITH_TIMEOUT(reset.count(), 1, 3000);
        rig.settle();
        QCOMPARE(rig.card.writes.size(), size_t(0));
        QVERIFY(rig.showsTheCard());
        QCOMPARE(e.mixer().get({ Kind::Dim }), std::optional(meanwhile == "nothing" || meanwhile == "talk" ? 1.0 : 0.0));
    }

    // Else the microphone would stay in the phones when nothing runs any more.
    // Also where nothing else may be written: an open microphone that nobody can close is
    // worse than one write beside the old mixer, and this one only makes it quieter.
    void talkbackEndsWithTheProgram_data()
    {
        QTest::addColumn<QString>("why");
        QTest::newRow("in sync") << "";
        QTest::newRow("a write fails") << "write";
        QTest::newRow("old mixer has just started") << "old mixer";
        QTest::newRow("card is gone") << "lost";
    }
    void talkbackEndsWithTheProgram()
    {
        QFETCH(QString, why);
        Rig rig;
        monitored(rig);
        rig.engine->setRole(12, Role::Phones1);
        rig.engine->setTalkInput(25);
        rig.settle();
        const std::vector<int> quiet = rig.allGains();
        rig.engine->set({ Kind::Talkback }, 1, 0);
        rig.settle();
        const std::vector<int> talking = rig.allGains();
        QVERIFY(rig.engine->savePending()); // that is not the end
        QCOMPARE(rig.allGains(), talking);
        rig.otherMixer = why == "old mixer";
        if (why == "lost")
            rig.card.setPresent(false);
        rig.card.attempts = 0;
        rig.card.writes.clear();
        if (why == "write") // all of the first round
            rig.card.failNext = int(std::inner_product(quiet.begin(), quiet.end(), talking.begin(), 0,
                                                       std::plus<>(), std::not_equal_to<>()));
        rig.stop();
        if (why.isEmpty()) {
            QCOMPARE(rig.allGains(), quiet);
        } else if (why == "lost") {
            QCOMPARE(rig.card.attempts, 0);
        } else { // the dimmed Main stays: that would get louder
            QCOMPARE(rig.card.writes.size(), size_t(2));
            for (const GainWrite &w : rig.card.writes)
                QVERIFY(w.src == 25 && (w.dst == 24 || w.dst == 25) && w.value == 0);
        }
    }

    // The mix of the old mixer is not saved until the user works on it.
    void onlyTheSharedPartIsSaved()
    {
        Rig rig;
        monitored(rig);
        rig.engine->set(level(0), 0.5, 0);
        rig.engine->set({ Kind::Dim }, 1, 0);
        rig.stop();
        const QJsonObject speeds = rig.json()["speeds"].toObject();
        rig.card.poke(0, 0, 77);
        rig.otherMixer = true;
        Engine &e = rig.start();
        e.set({ Kind::DimLevel }, 0.5, 0);
        e.set({ Kind::FaderGroup, {}, 0 }, 0, 0);
        e.setRole(12, Role::Phones1);
        e.setTalkInput(25);
        e.setName(Row::Input, 0, "Vox", 0);
        QVERIFY(e.savePending());
        QCOMPARE(rig.json()["speeds"].toObject(), speeds);
        QCOMPARE(rig.json()["monitor"].toObject().size(), 2);
        QCOMPARE(rig.json()["roles"].toObject().size(), 4);
        QCOMPARE(rig.json()["names"].toObject().size(), 1);
        rig.stop();
        QCOMPARE(rig.json()["speeds"].toObject(), speeds);

        rig.start().set(level(1), 0.5, 0);
        rig.stop();
        QCOMPARE(rig.saved("single")["/input/1/send/1/level"].toDouble(), 77.0 / kUnity);
        QVERIFY(QFile::exists(rig.file() + ".prev"));
    }

    void talkbackCarriesOver()
    {
        Rig rig;
        monitored(rig);
        Engine &e = *rig.engine;
        rig.card.setSpeed(Speed::Double);
        rig.settle();
        rig.card.setSpeed(Speed::Single);
        e.set({ Kind::Talkback }, 1, 0);
        e.set({ Kind::DimLevel }, 0.2, 0);
        e.set({ Kind::FaderGroup, {}, 1 }, 0, 0);
        rig.settle();
        rig.card.setSpeed(Speed::Double);
        rig.settle();
        QCOMPARE(e.mixer().get({ Kind::Talkback }), std::optional(1.0));
        rig.card.setNoLayout(true);
        rig.card.setNoLayout(false);
        rig.settle();
        QCOMPARE(e.mixer().get({ Kind::DimLevel }), std::optional(0.2));
        QCOMPARE(e.mixer().get({ Kind::FaderGroup, {}, 1 }), std::optional(0.0));
        QVERIFY(rig.showsTheCard());
    }

    // Else talking would put a mix in the file that was deliberately not saved.
    void talkbackSavesNothing()
    {
        Rig rig;
        monitored(rig);
        rig.stop();
        const QByteArray saved = Rig::read(rig.file());
        rig.card.poke(5, 0, 77);
        rig.otherMixer = true;
        Engine &e = rig.start();
        e.set({ Kind::Talkback }, 1, 0);
        e.set({ Kind::Talkback }, 0, 0);
        rig.stop();
        QCOMPARE(Rig::read(rig.file()), saved);
    }

    // The gains of talkback are no mix, so they must be gone before a rate takes
    // over what the card plays.
    void talkbackEndsBeforeAdoption_data()
    {
        QTest::addColumn<QString>("what");
        QTest::newRow("first visit") << "visit";
        QTest::newRow("by way of a rate without a layout") << "no layout";
        QTest::newRow("in the same pass") << "same pass";
    }
    void talkbackEndsBeforeAdoption()
    {
        QFETCH(QString, what);
        Rig rig;
        monitored(rig);
        Engine &e = *rig.engine;
        e.setRole(12, Role::Phones1);
        e.setTalkInput(25); // exists at both rates, as source 25
        rig.settle();
        const Mixer single = e.mixer();
        const std::vector<int> quiet = rig.allGains();
        e.set({ Kind::Talkback }, 1, 0);
        if (what != "same pass") {
            rig.settle();
            QCOMPARE(rig.card.gain(25, 24), kUnity);
            QCOMPARE(rig.card.gain(kPlayback + 1, 1), 3277);
        }
        rig.card.writes.clear();
        if (what == "no layout") {
            rig.card.setNoLayout(true);
            const QSignalBlocker quiet(rig.card); // straight to the other rate
            rig.card.noLayout = false;
        }
        rig.card.setSpeed(Speed::Double);
        rig.settle();
        QCOMPARE(e.mixer().get({ Kind::Talkback }), std::optional(0.0));
        QCOMPARE(rig.allGains(), quiet);
        QVERIFY(rig.showsTheCard());
        // Only what talkback had changed, and that as it was
        for (const GainWrite &w : rig.card.writes) {
            QVERIFY(w.dst <= 1 || (w.src == 25 && (w.dst == 24 || w.dst == 25)));
            QCOMPARE(w.value, quiet[size_t(w.src * 26 + w.dst)]);
        }
        QCOMPARE(rig.card.writes.empty(), what == "same pass");
        e.set({ Kind::Talkback }, 0, 0); // the button is released
        rig.settle();
        QCOMPARE(rig.allGains(), quiet);

        rig.card.setSpeed(Speed::Single);
        rig.settle();
        QVERIFY(sameState(e.mixer(), single));
        QCOMPARE(rig.allGains(), quiet);
        rig.card.setSpeed(Speed::Double);
        rig.settle();
        QVERIFY(rig.showsTheCard());
        for (const GainWrite &g : e.mixer().gains())
            QCOMPARE(g.value, quiet[size_t(g.src * 26 + g.dst)]);
    }

    void lastEditIsAdopted()
    {
        Rig rig;
        monitored(rig);
        Engine &e = *rig.engine;
        rig.card.writes.clear();
        e.set(level(1, 5), 0.5, 0); // source 1, strip 1 at the other rate
        e.set({ Kind::Dim }, 1, 0);
        rig.card.setSpeed(Speed::Double);
        rig.settle();
        QCOMPARE(rig.card.gain(1, 11), kUnity / 2);
        QCOMPARE(rig.card.gain(kPlayback, 0), 3277);
        QCOMPARE(rig.card.writes.size(), size_t(5)); // four of them for dim
        QVERIFY(rig.showsTheCard());
        QCOMPARE(e.mixer().get({ Kind::Dim }), std::optional(1.0));
        QCOMPARE(e.mixer().get(level(0, 3)), std::optional(0.5)); // hardware output 11 is on pair 4 there
    }

    // The card may hold something else than we know, so nothing is sent first. Only the
    // microphone is closed, always: left open, it would be taken over as a send, and saved,
    // and letting go of Talk would no longer end it.
    void adoptionWritesNothingUnlessInSync_data()
    {
        QTest::addColumn<QString>("why");
        for (const char *why : { "old mixer runs", "old mixer has just started",
                                 "old mixer has just ended", "old mixer changed levels",
                                 "writes fail" })
            QTest::newRow(why) << QString(why);
    }
    void adoptionWritesNothingUnlessInSync()
    {
        QFETCH(QString, why);
        Rig rig;
        monitored(rig);
        Engine &e = *rig.engine;
        e.setRole(12, Role::Phones1);
        e.setTalkInput(25);
        rig.settle();
        const std::vector<int> quiet = rig.allGains();
        e.set({ Kind::Talkback }, 1, 0);
        rig.settle();
        QCOMPARE(rig.card.gain(25, 24), kUnity);
        if (why == "old mixer runs" || why == "old mixer has just ended"
            || why == "old mixer changed levels")
            rig.setOtherMixer(true);
        if (why == "old mixer has just started")
            rig.otherMixer = true;
        if (why == "old mixer has just ended")
            rig.otherMixer = false;
        if (why == "old mixer changed levels") {
            rig.card.poke(kPlayback, 0, 100);
            rig.setOtherMixer(false);
            QCOMPARE(e.warnings(), QStringList(kChanged));
        }
        rig.card.failWrites(why == "writes fail");
        std::vector<int> wanted = rig.allGains(); // Main stays dimmed, too
        for (int dst : { 24, 25 })
            wanted[size_t(25 * 26 + dst)] = quiet[size_t(25 * 26 + dst)];
        e.set(level(1, 5), 0.5, 0);
        rig.card.writes.clear();
        rig.card.setSpeed(Speed::Double);
        rig.card.failWrites(false);
        QTest::qWait(why == "writes fail" ? 1200 : 100); // longer than any retry
        QCOMPARE(rig.card.writes.size(), size_t(2));
        QCOMPARE(rig.allGains(), wanted);
        QVERIFY(rig.showsTheCard());
        QCOMPARE(e.mixer().get({ Kind::Talkback }), std::optional(0.0));

        rig.stop();
        rig.otherMixer = false;
        rig.start();
        QCOMPARE(rig.card.gain(25, 24), 0);
        QCOMPARE(rig.engine->mixer().get(level(11, 6)), std::optional(0.0)); // the same input there
    }

    // However it ends, and whatever the rate has controls for
    void talkbackIsClosedAtTheCard_data()
    {
        QTest::addColumn<QString>("how");
        for (const char *how : { "rate without a layout, writes fail", "rate without a layout, old mixer",
                                 "rate without the phones", "gains cannot be read",
                                 "other talk input, writes fail" })
            QTest::newRow(how) << QString(how);
    }
    void talkbackIsClosedAtTheCard()
    {
        QFETCH(QString, how);
        Rig rig;
        monitored(rig);
        Engine &e = *rig.engine;
        const int phones = how == "rate without the phones" ? 6 : 12;
        const int left = 2 * phones, input = 25;
        if (how == "rate without the phones") { // but with a mix, so that Talk goes on
            rig.card.setSpeed(Speed::Double);
            rig.settle();
            e.set(level(0), 0.5, 0);
            rig.settle();
            rig.card.setSpeed(Speed::Single);
            rig.settle();
        }
        e.setRole(phones, Role::Phones1);
        e.setTalkInput(input);
        e.set(level(input, phones), 0.5, 0); // what the strip itself sends
        e.set(pan(input, phones), 0, 0);
        rig.settle();
        e.set({ Kind::Talkback }, 1, 0);
        rig.settle();
        QCOMPARE(rig.card.gain(input, left), kUnity);
        QCOMPARE(rig.card.gain(input, left + 1), kUnity);

        if (how.endsWith("old mixer"))
            rig.setOtherMixer(true);
        rig.card.failWrites(how.endsWith("writes fail"));
        if (how == "rate without the phones") {
            rig.otherMixer = true; // else all that the layout lacks is silenced
            rig.card.setSpeed(Speed::Double);
            QCOMPARE(e.mixer().get({ Kind::Talkback }), std::optional(1.0));
        } else if (how == "gains cannot be read") {
            rig.card.failSource = 3;
            rig.card.setSpeed(Speed::Double);
        } else if (how == "other talk input, writes fail") {
            e.setTalkInput(24);
            rig.settle();
            e.set({ Kind::Talkback }, 0, 0);
        } else {
            rig.card.setNoLayout(true);
        }
        rig.settle();
        rig.card.failWrites(false);
        QTRY_COMPARE_WITH_TIMEOUT(rig.card.gain(input, left + 1), 0, 3000);
        QCOMPARE(rig.card.gain(input, left), kUnity / 2);
        QCOMPARE(rig.card.gain(24, left), 0);
    }

    // Whoever has turned the microphone down meanwhile does not get it back.
    void closingTalkbackIsNeverLouder()
    {
        Rig rig;
        monitored(rig);
        Engine &e = *rig.engine;
        e.setRole(12, Role::Phones1);
        e.setTalkInput(25);
        e.set(level(25, 12), 1, 0); // to the left only
        e.set(pan(25, 12), 0, 0);
        e.set({ Kind::Talkback }, 1, 0);
        rig.settle();
        rig.setOtherMixer(true);
        rig.card.poke(25, 24, 100);
        rig.card.poke(25, 25, 0);
        rig.card.setSpeed(Speed::Double);
        rig.settle();
        QCOMPARE(rig.card.gain(25, 24), 100);
        QCOMPARE(rig.card.gain(25, 25), 0);
    }

    void lostAndFoundWhileDimmed_data()
    {
        QTest::addColumn<bool>("otherSpeed");
        QTest::newRow("same rate") << false;
        QTest::newRow("another rate") << true;
    }
    void lostAndFoundWhileDimmed()
    {
        QFETCH(bool, otherSpeed);
        Rig rig;
        monitored(rig);
        Engine &e = *rig.engine;
        rig.card.setSpeed(Speed::Double); // so that both rates have a mix
        rig.settle();
        rig.card.setSpeed(Speed::Single);
        e.set({ Kind::Dim }, 1, 0);
        rig.settle();
        rig.card.setPresent(false);
        if (otherSpeed) {
            const QSignalBlocker quiet(rig.card);
            rig.card.setSpeed(Speed::Double);
        }
        rig.card.writes.clear();
        rig.card.setPresent(true);
        rig.settle();
        QCOMPARE(e.mixer().get({ Kind::Dim }), std::optional(1.0));
        int toMain = 0;
        for (const GainWrite &w : rig.card.writes) {
            toMain += w.dst <= 1;
            QVERIFY(w.dst > 1 || w.value <= 3277);
        }
        QVERIFY(toMain > 0);
        QVERIFY(rig.showsTheCard());
    }

    // The mix in memory is what counts then.
    void dimSurvivesAFailedSave()
    {
        Rig rig;
        monitored(rig);
        Engine &e = *rig.engine;
        QVERIFY(e.savePending());
        QVERIFY(QFile::remove(rig.file()));
        QVERIFY(QDir().mkdir(rig.file()));
        e.set({ Kind::Dim }, 1, 0);
        rig.settle();
        const Mixer single = e.mixer();
        rig.card.setSpeed(Speed::Double);
        rig.settle();
        QCOMPARE(e.mixer().get({ Kind::Dim }), std::optional(1.0));
        rig.card.setSpeed(Speed::Single);
        rig.settle();
        QVERIFY(sameState(e.mixer(), single));
        QCOMPARE(rig.card.gain(kPlayback, 0), 3277);
        QVERIFY(QDir().rmdir(rig.file()));
        QVERIFY(e.savePending());
        QCOMPARE(rig.saved("single")["/master/dim"].toDouble(), 1.0);
    }

    // --- Losing the card

    void foundCardGetsTheFullState()
    {
        Rig rig;
        Engine &e = rig.start();
        e.set(level(0), 0.5, 0);
        rig.settle();
        rig.card.writes.clear();
        rig.card.attempts = 0;

        QSignalSpy status(&e, &Engine::statusChanged);
        rig.card.setPresent(false);
        QVERIFY(!e.cardPresent());
        QCOMPARE(status.count(), 1);
        e.set(level(1), 1.0, 0);
        QCOMPARE(e.mixer().get(level(0)), std::optional(0.5));
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(rig.file()), 3000);
        QCOMPARE(rig.saved("single")["/input/2/send/1/level"].toDouble(), 1.0);
        QCOMPARE(rig.card.attempts, 0);

        rig.card.setPresent(true); // all gains are 0 now
        rig.settle();
        QVERIFY(e.cardPresent());
        QCOMPARE(rig.card.writes.size(), size_t(28)); // 26 playbacks and two inputs
        for (const GainWrite &g : e.mixer().gains())
            QCOMPARE(rig.card.gain(g.src, g.dst), g.value);
    }

    void foundAtAnotherSpeed()
    {
        Rig rig;
        Engine &e = rig.start();
        rig.card.setSpeed(Speed::Double);
        e.set(level(0), 0.75, 0);
        rig.card.setSpeed(Speed::Single);
        rig.settle();
        rig.card.setPresent(false);
        {
            const QSignalBlocker quiet(rig.card); // as AlsaCard does it
            rig.card.setSpeed(Speed::Double);
        }
        QSignalSpy reset(&e, &Engine::reset);
        rig.card.setPresent(true);
        rig.settle();
        QCOMPARE(reset.count(), 1);
        QCOMPARE(e.mixer().layout().inputs.size(), size_t(14));
        QCOMPARE(e.mixer().get(level(0)), std::optional(0.75));
        for (const GainWrite &g : e.mixer().gains())
            QCOMPARE(rig.card.gain(g.src, g.dst), g.value);
    }

    // --- Reads that fail

    void failedReadIsNotAdoptedAsSilence()
    {
        Rig rig;
        rig.card.failSource = 51; // almost everything could be read
        Engine &e = rig.start();
        QCOMPARE(e.warnings().size(), 1);
        e.set(level(0), 0.5, 0);
        e.setName(Row::Input, 0, "Vox", 0);
        rig.settle();
        QCOMPARE(rig.card.attempts, 0);
        QVERIFY(e.canUndo());
        // The mix is not known, so it must not be restored next time.
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(rig.file()), 3000);
        QVERIFY(!rig.json()["speeds"].toObject().contains("single"));

        rig.card.failSource = -1;
        QSignalSpy reset(&e, &Engine::reset);
        QTRY_COMPARE_WITH_TIMEOUT(reset.count(), 1, 3000);
        rig.settle();
        QCOMPARE(e.warnings(), QStringList());
        QCOMPARE(e.mixer().get(level(0, 0, Row::Playback)), std::optional(1.0));
        QCOMPARE(e.mixer().get(level(0)), std::optional(0.0));
        QVERIFY(!e.canUndo()); // it was an edit of what we did not have yet
        QCOMPARE(rig.card.attempts, 0);
    }

    void failedReadDelaysRestoring()
    {
        Rig rig;
        rig.start().set(level(0), 0.5, 0);
        rig.settle();
        rig.stop();
        rig.card.poke(0, 0, 77);
        rig.card.failReads = true;
        Engine &e = rig.start();
        QCOMPARE(e.warnings().size(), 1);
        e.set(level(1), 1.0, 0);
        rig.settle();
        QCOMPARE(rig.card.writes.size(), size_t(0));
        QCOMPARE(e.mixer().get(level(0)), std::optional(0.5));

        rig.card.failReads = false;
        QTRY_COMPARE_WITH_TIMEOUT(rig.card.writes.size(), size_t(2), 3000);
        QCOMPARE(rig.card.gain(0, 0), kUnity / 2);
        QCOMPARE(e.warnings(), QStringList());
    }

    void failedReadKeepsTheSavedMixInTheFile()
    {
        Rig rig;
        rig.start().set(level(0), 0.5, 0);
        rig.stop();
        const QJsonObject before = rig.saved("single");
        rig.otherMixer = true;
        rig.card.failReads = true;
        rig.start().setName(Row::Input, 0, "Vox", 0);
        rig.stop();
        QCOMPARE(rig.saved("single"), before);
        QCOMPARE(rig.json()["names"].toObject().size(), 1);
    }

    // --- Names

    void names()
    {
        Rig rig;
        Engine &e = rig.start();
        std::vector<std::pair<QString, int>> seen;
        connect(&e, &Engine::nameChanged, this,
                [&](Row row, int ch, const QString &name, int origin) {
                    QVERIFY(row == Row::Input && ch == 2);
                    seen.push_back({ name, origin });
                });
        const auto set = [&](const QString &name) {
            e.setName(Row::Input, 2, name, 5);
            return e.name(Row::Input, 2);
        };
        QCOMPARE(e.name(Row::Input, 2), QStringLiteral("ADAT1 3"));
        QCOMPARE(set("  Vo\r\nx\n"), QStringLiteral("Vox"));
        QCOMPARE(seen.size(), size_t(1));
        QCOMPARE(seen[0].first, QStringLiteral("Vox"));
        QCOMPARE(seen[0].second, 5);
        QCOMPARE(set("Vox"), QStringLiteral("Vox"));
        QCOMPARE(seen.size(), size_t(1)); // no change
        QCOMPARE(e.name(Row::Playback, 2), QStringLiteral("ADAT1 3"));

        QCOMPARE(set(QString(65, 'x')), QString(64, 'x'));
        const QString guitar = QStringLiteral("🎸");
        QCOMPARE(set(guitar.repeated(70)), guitar.repeated(64));
        QCOMPARE(set(QString(63, 'x') + guitar + 'y'), QString(63, 'x') + guitar);
        QCOMPARE(set(QString(63, 'x') + " y"), QString(63, 'x'));
        QCOMPARE(set(QStringLiteral("Gesang Ä 声")), QStringLiteral("Gesang Ä 声"));
        QCOMPARE(set(" \n "), QStringLiteral("ADAT1 3"));
        QCOMPARE(seen.back().first, QStringLiteral("ADAT1 3"));

        const size_t count = seen.size();
        e.setName(Row::Input, 26, "x", 0);
        e.setName(Row::Input, -1, "x", 0);
        QCOMPARE(e.name(Row::Input, 26), QString());
        QCOMPARE(e.name(Row::Input, -1), QString());
        QCOMPARE(seen.size(), count);
        QCOMPARE(rig.card.attempts, 0);
    }

    void namesSurviveSpeedAndRestart()
    {
        Rig rig;
        Engine &e = rig.start();
        e.setName(Row::Input, 2, QStringLiteral("声"), 0);       // adat1.3
        e.setName(Row::Input, 6, "Only at 48k", 0);              // adat1.7
        e.setName(Row::Output, 8, "Main L", 0);                  // adat2.1
        rig.card.setSpeed(Speed::Double);
        QCOMPARE(e.name(Row::Input, 2), QStringLiteral("声"));
        QCOMPARE(e.name(Row::Output, 4), QStringLiteral("Main L"));
        QCOMPARE(e.name(Row::Input, 6), QStringLiteral("ADAT2 3"));
        Engine &again = rig.start();
        QCOMPARE(rig.json()["names"].toObject(),
                 (QJsonObject{ { "input/adat1.3", QStringLiteral("声") },
                               { "input/adat1.7", "Only at 48k" },
                               { "output/adat2.1", "Main L" } }));
        QCOMPARE(again.name(Row::Input, 2), QStringLiteral("声"));
        again.setName(Row::Input, 2, "", 0);
        again.setName(Row::Input, 3, "", 0); // it had none
        rig.card.setSpeed(Speed::Single);
        QCOMPARE(again.name(Row::Input, 6), QStringLiteral("Only at 48k"));
        rig.stop();
        QCOMPARE(rig.json()["names"].toObject().size(), 2);
    }

    // --- Undo

    void undoAndRedo()
    {
        Rig rig;
        Engine &e = rig.start();
        QVERIFY(!e.canUndo() && !e.canRedo());
        std::vector<int> origins;
        connect(&e, &Engine::changed, this,
                [&](const std::vector<Change> &, int origin) { origins.push_back(origin); });
        QSignalSpy history(&e, &Engine::historyChanged);
        e.undo();
        e.redo();
        e.set({ Kind::Dim }, 1, 1); // not a mix control
        e.set(level(0), 0.0, 1);    // what it is already
        QVERIFY(!e.canUndo());
        QCOMPARE(history.count(), 0);
        origins.clear();

        e.set(level(0), 0.3, 1, 1);
        QCOMPARE(history.count(), 1);
        e.set(level(0), 0.7, 1, 1); // the same gesture
        e.set(level(1), 0.1, 2, 1);
        QCOMPARE(history.count(), 1); // there is still something to undo
        e.undo();
        QCOMPARE(e.mixer().get(level(1)), std::optional(0.0));
        QCOMPARE(e.mixer().get(level(0)), std::optional(0.7));
        QVERIFY(e.canUndo() && e.canRedo());
        e.undo();
        QCOMPARE(e.mixer().get(level(0)), std::optional(0.0));
        QVERIFY(!e.canUndo());
        QCOMPARE(e.mixer().get({ Kind::Dim }), std::optional(1.0));
        e.redo();
        QCOMPARE(e.mixer().get(level(0)), std::optional(0.7));
        QCOMPARE(origins, (std::vector<int>{ 1, 1, 2, 0, 0, 0 }));
        rig.settle();
        QCOMPARE(rig.card.gain(0, 0), int(std::lround(0.7 * kUnity)));
        e.set(level(0), 0.2, 1, 2);
        QVERIFY(!e.canRedo());
        rig.stop();
        QCOMPARE(rig.saved("single")["/input/1/send/1/level"].toDouble(), 0.2);
    }

    void undoOfCellsSendsAndLinks()
    {
        Rig rig;
        Engine &e = rig.start();
        e.set(level(0), 0.3, 1);
        e.set(level(1), 0.8, 1);
        const Mixer start = e.mixer();
        const SendState before = *start.send(Row::Input, 0, 0);
        e.setCell(Row::Input, 0, 1, 0.5, 1, 1);
        e.setCell(Row::Input, 0, 1, 0.6, 1, 1);
        e.undo();
        QVERIFY(sameState(e.mixer(), start));
        e.redo();
        e.restoreSend(Row::Input, 0, 0, before, 1, 1);
        QVERIFY(sameState(e.mixer(), start));
        e.undo(); // of the restoring, because redo ends a step
        QCOMPARE(e.mixer().cell(Row::Input, 0, 1), 0.6);
        e.undo();

        e.set({ Kind::Link, Row::Input, 0 }, 1, 1);
        QCOMPARE(e.mixer().get(level(1)), std::optional(0.3));
        std::set<ParamId> told;
        connect(&e, &Engine::changed, this, [&](const std::vector<Change> &changes, int) {
            for (const Change &change : changes)
                told.insert(change.id);
        });
        e.undo();
        QVERIFY(sameState(e.mixer(), start));
        QCOMPARE(told, (std::set<ParamId>{ { Kind::Link, Row::Input, 0 }, { Kind::Link, Row::Input, 1 }, level(1) }));
    }

    void whatClearsTheHistory()
    {
        Rig rig;
        Engine &e = rig.start();
        e.set(level(0), 0.5, 1);
        e.set(level(1), 0.5, 1);
        e.undo();
        rig.card.setPresent(false); // it comes back with the mix we have
        rig.card.setPresent(true);
        QVERIFY(e.canUndo() && e.canRedo());
        rig.card.setSpeed(Speed::Double);
        QVERIFY(!e.canUndo() && !e.canRedo());
        const Mixer before = e.mixer();
        QSignalSpy history(&e, &Engine::historyChanged);
        e.undo();
        QVERIFY(sameState(e.mixer(), before));
        e.set(level(0), 0.6, 1);
        QCOMPARE(history.count(), 1);
    }

    // --- Groups

    void groupDragThroughOffAndBack()
    {
        Rig rig;
        Engine &e = rig.start();
        const std::map<ParamId, double> levels{ { level(0), 1.0 }, { level(4), 0.25 },
                                                { level(5, 0, Row::Playback), 0.1 } };
        for (const auto &[id, value] : levels) {
            e.set(id, value, 1);
            e.setGroupMember(GroupKind::Fader, 1, id.row, id.ch, true);
        }
        const Mixer start = e.mixer();
        std::vector<std::vector<Change>> seen;
        connect(&e, &Engine::changed, this, [&](const std::vector<Change> &changes, int origin) {
            QCOMPARE(origin, 7);
            seen.push_back(changes);
        });
        e.set(level(0), 0.5, 7, 9);
        QCOMPARE(seen.size(), size_t(1)); // the followers in the same signal, the user's first
        QCOMPARE(seen[0].size(), size_t(3));
        QCOMPARE(seen[0][0].id, level(0));
        e.set(level(0), 0.0, 7, 9);
        for (const auto &[id, value] : levels)
            QCOMPARE(e.mixer().get(id), std::optional(0.0));
        e.set(level(0), 0.5, 7, 9);
        QVERIFY(*e.mixer().get(level(4)) > 0.0);
        const Mixer half = e.mixer();
        rig.settle();
        QVERIFY(rig.showsTheCard());
        e.disconnect(this);

        e.undo(); // all at once
        QVERIFY(sameState(e.mixer(), start));
        e.redo();
        QVERIFY(sameState(e.mixer(), half));
        e.set(level(0), 0.0, 7, 10);
        e.set(level(0), 1.0, 7, 10);
        for (const auto &[id, value] : levels)
            QVERIFY(std::abs(*e.mixer().get(id) - value) < 1e-9);
    }

    void groupMembers()
    {
        Rig rig;
        Engine &e = rig.start();
        QSignalSpy spy(&e, &Engine::groupsChanged);
        const auto members = [&](GroupKind kind, int group) { return e.groups().members[size_t(kind)][size_t(group)]; };
        e.setGroupMember(GroupKind::Mute, 3, Row::Input, 2, true);
        QCOMPARE(members(GroupKind::Mute, 3), (std::set<Strip>{ { Row::Input, 2 } }));
        QCOMPARE(spy.count(), 1);
        e.setGroupMember(GroupKind::Mute, 3, Row::Input, 2, true);
        e.setGroupMember(GroupKind::Mute, 3, Row::Input, 5, false);
        e.setGroupMember(GroupKind::Mute, 4, Row::Input, 2, true);
        e.setGroupMember(GroupKind::Mute, -1, Row::Input, 2, true);
        e.setGroupMember(GroupKind::Fader, 0, Row::Input, 26, true);
        e.setGroupMember(GroupKind::Fader, 0, Row::Input, -1, true);
        e.setGroupMember(GroupKind::Solo, 0, Row::Output, 0, true); // has no solo
        QCOMPARE(spy.count(), 1);

        e.set({ Kind::Link, Row::Input, 2 }, 1, 0);
        e.setGroupMember(GroupKind::Mute, 3, Row::Input, 3, true);
        QCOMPARE(members(GroupKind::Mute, 3), (std::set<Strip>{ { Row::Input, 2 }, { Row::Input, 3 } }));
        e.setGroupMember(GroupKind::Mute, 3, Row::Input, 3, false);
        QVERIFY(members(GroupKind::Mute, 3).empty());
        QCOMPARE(spy.count(), 3);
        e.setGroupMember(GroupKind::Fader, 0, Row::Output, 4, true);
        QCOMPARE(members(GroupKind::Fader, 0), (std::set<Strip>{ { Row::Output, 4 } }));
        QVERIFY(rig.card.writes.empty());
    }

    void onlyAChangeOfTheControlItselfMovesTheGroup()
    {
        Rig rig;
        Engine &e = rig.start();
        const ParamId second{ Kind::Solo, Row::Input, 1 };
        e.set(second, 1, 1);
        e.set(level(0), 0.5, 1);
        e.set(level(1), 0.5, 1);
        for (int ch : { 0, 1 })
            for (GroupKind kind : { GroupKind::Fader, GroupKind::Solo })
                e.setGroupMember(kind, 0, Row::Input, ch, true);
        const Mixer before = e.mixer();
        e.set({ Kind::Solo }, 0, 1); // as it is: nothing may open
        e.set(level(0), 0.5, 1);
        e.set(level(0), std::numeric_limits<double>::quiet_NaN(), 1);
        QVERIFY(sameState(e.mixer(), before));

        const SendState send = *e.mixer().send(Row::Input, 0, 0);
        e.setCell(Row::Input, 0, 0, 0.1, 1);
        QCOMPARE(e.mixer().get(level(1)), std::optional(0.5));
        e.restoreSend(Row::Input, 0, 0, send, 1);
        QCOMPARE(e.mixer().get(level(1)), std::optional(0.5));
        e.set({ Kind::Solo }, 1, 1);
        e.set({ Kind::Solo }, 0, 1);
        QCOMPARE(e.mixer().get(second), std::optional(0.0));
    }

    void aMuteGroupMutesItsChannels()
    {
        Rig rig;
        Engine &e = rig.start();
        const ParamId group{ Kind::MuteGroup, {}, 0 };
        for (int ch = 0; ch < 3; ++ch)
            e.set(level(ch), 0.5, 0);
        e.setGroupMember(GroupKind::Mute, 0, Row::Input, 0, true);
        e.setGroupMember(GroupKind::Mute, 0, Row::Input, 1, true);
        rig.settle();
        const auto plays = [&] {
            QString all;
            for (int ch = 0; ch < 3; ++ch)
                all += rig.card.gain(ch, ch % 2) > 0 ? '1' : '0';
            return all;
        };
        QCOMPARE(plays(), "111");
        // One of them alone
        e.set({ Kind::Mute, Row::Input, 1 }, 1, 0);
        rig.settle();
        QCOMPARE(plays(), "101");
        e.set(group, 1, 0);
        rig.settle();
        QCOMPARE(plays(), "001");
        QCOMPARE(e.mixer().get({ Kind::Mute, Row::Input, 0 }), std::optional(0.0));
        // In and out of it while it is on
        e.setGroupMember(GroupKind::Mute, 0, Row::Input, 2, true);
        rig.settle();
        QCOMPARE(plays(), "000");
        e.setGroupMember(GroupKind::Mute, 0, Row::Input, 2, false);
        rig.settle();
        QCOMPARE(plays(), "001");
        // After a restart the card stays as it is.
        Engine &again = rig.start();
        QCOMPARE(again.mixer().get(group), std::optional(1.0));
        QCOMPARE(plays(), "001");
        again.set(group, 0, 0);
        rig.settle();
        QCOMPARE(plays(), "101");
    }

    // At a rate without a mix the card's gains are adopted, and that ends the mute there.
    // Nothing may open when the rate goes back.
    void aMuteGroupStaysOnAfterAnotherRate()
    {
        Rig rig;
        Engine &e = rig.start();
        const ParamId group{ Kind::MuteGroup, {}, 0 };
        for (int ch : { 0, 1 })
            e.set(level(ch), 0.5, 0);
        e.setGroupMember(GroupKind::Mute, 0, Row::Input, 0, true);
        e.set(group, 1, 0);
        rig.settle();
        QCOMPARE(rig.card.gain(0, 0), 0);
        const std::vector<int> before = rig.allGains();
        rig.card.setSpeed(Speed::Double);
        rig.settle();
        QCOMPARE(rig.allGains(), before);
        QCOMPARE(e.mixer().get(group), std::optional(0.0));
        rig.card.setSpeed(Speed::Single);
        rig.settle();
        QCOMPARE(e.mixer().get(group), std::optional(1.0));
        QCOMPARE(rig.allGains(), before);
        // What the user sets counts for both.
        e.set(group, 0, 0);
        rig.card.setSpeed(Speed::Double);
        e.set(group, 1, 0);
        rig.card.setSpeed(Speed::Single);
        QCOMPARE(e.mixer().get(group), std::optional(1.0));
        rig.settle();
        QCOMPARE(rig.card.gain(0, 0), 0);
    }

    // Before 0.1.2 a mute group's switch was 1 for one that worked, and only 0 was saved.
    void theOldSwitchOfAMuteGroupMutesNothing()
    {
        Rig rig;
        rig.start().set(level(0), 0.5, 0);
        rig.engine->setGroupMember(GroupKind::Mute, 0, Row::Input, 0, true);
        rig.stop();
        QJsonObject state = rig.json();
        state["monitor"] = QJsonObject{ { "/group/mute/1", 1 }, { "/group/mute/2", 0 }, { "/group/fader/1", 0 } };
        QVERIFY(rig.store.save(rig.card.identity(), state));
        const Mixer &m = rig.start().mixer();
        for (int n : { 0, 1 })
            QCOMPARE(m.get({ Kind::MuteGroup, {}, n }), std::optional(0.0));
        QCOMPARE(m.get({ Kind::FaderGroup }), std::optional(0.0));
        QVERIFY(rig.card.gain(0, 0) > 0);
    }

    // The way from where that puts the fader back to the hand is not the hand's: the
    // others are not to make it.
    void movedDuringAGroupDrag_data()
    {
        QTest::addColumn<QString>("by");
        QTest::addColumn<bool>("pressedOnly");
        for (const char *by : { "recall", "undo", "redo", "other fader", "other cell", "other member", "first visit" }) {
            QTest::newRow(by) << QString(by) << false;
            QTest::addRow("%s after the press", by) << QString(by) << true;
        }
    }
    void movedDuringAGroupDrag()
    {
        QFETCH(QString, by);
        QFETCH(bool, pressedOnly);
        Rig rig;
        Engine &e = rig.start();
        const ParamId held = level(0), other = level(1), linked = level(2);
        e.set({ Kind::Link, Row::Input, 2 }, 1, 1);
        for (int ch : { 0, 1, 2 })
            e.setGroupMember(GroupKind::Fader, 0, Row::Input, ch, true);
        // Snapshot, first and last step: the held one is far down, the others not.
        e.set({ Kind::FaderGroup }, 0, 1);
        e.set(other, 0.1, 1);
        e.set(linked, 0.2, 1);
        e.storeSnapshot(0);
        e.set(held, 1.0, 1);
        if (by == "redo") {
            e.set(held, 0.001, 1, 1);
            e.undo();
        }
        e.set({ Kind::FaderGroup }, 1, 1);

        const auto travel = [&](const ParamId &id) { return levelToPos(*e.mixer().get(id)); };
        double hand = levelToPos(1.0);
        const auto drag = [&](double by) {
            hand += by;
            e.set(held, posToLevel(hand), 1, 5);
        };
        if (by == "redo" || pressedOnly) {
            const Mixer before = e.mixer();
            QSignalSpy changed(&e, &Engine::changed);
            e.hold(held, 1.0, 1, 5); // that it does not move leaves redo as it is
            QCOMPARE(changed.count(), 0);
            QVERIFY(sameState(e.mixer(), before));
        } else {
            drag(-0.01);
            drag(-0.01);
        }
        if (by == "recall") {
            e.recallSnapshot(0);
        } else if (by == "undo") {
            e.undo();
            e.undo(); // the held one's first level as well
        } else if (by == "redo") {
            e.redo();
        } else if (by == "other fader") {
            e.set(held, 0.5, 2, 5);
        } else if (by == "other cell") {
            e.setCell(Row::Input, 0, 0, 0.0, 2);
        } else if (by == "other member") {
            e.set(other, 0.0, 2, 5);
        } else {
            rig.card.setSpeed(Speed::Double); // the held one is another source there
        }
        QVERIFY(std::abs(travel(held) - hand) > 0.05);

        for (double step : { -0.01, -0.01, 0.02, 0.005, -0.03 }) {
            std::map<ParamId, double> before;
            for (const ParamId &id : { other, linked, level(3) })
                before[id] = travel(id);
            drag(step);
            QVERIFY(std::abs(travel(held) - hand) < 1e-9);
            for (const auto &[id, position] : before)
                QVERIFY2(std::abs(travel(id) - position) <= std::abs(step) + 1e-9,
                         qPrintable(QString("strip %1 from %2 to %3").arg(id.ch + 1).arg(position).arg(travel(id))));
        }
        // They take part again, unless they were at off.
        const double first = travel(other), second = travel(linked);
        drag(0.05);
        QVERIFY(std::abs(std::max(travel(other) - first, travel(linked) - second) - 0.05) < 1e-9);
    }

    // Another edit of the same client does not make it forget the drag.
    void otherEditDuringAGroupDrag()
    {
        Rig rig;
        Engine &e = rig.start();
        e.set(level(1), 0.01, 1);
        e.storeSnapshot(0); // the held one is off
        e.set(level(0), 1.0, 1);
        for (int ch : { 0, 1 })
            e.setGroupMember(GroupKind::Fader, 0, Row::Input, ch, true);
        double hand = levelToPos(1.0) - 0.01;
        e.set(level(0), posToLevel(hand), 1, 5);
        e.recallSnapshot(0);
        e.set(level(7), 0.5, 1, 6);
        for (double step : { 0.01, -0.01, 0.02 }) {
            const double before = levelToPos(*e.mixer().get(level(1)));
            hand += step;
            e.set(level(0), posToLevel(hand), 1, 5);
            QVERIFY(std::abs(levelToPos(*e.mixer().get(level(1))) - before) <= std::abs(step) + 1e-9);
        }
    }

    // However many short gestures another client makes: they push out only its own,
    // the oldest first.
    void manyGesturesBesideAGroupDrag()
    {
        Rig rig;
        Engine &e = rig.start();
        for (int ch : { 1, 3 })
            e.set(level(ch), 0.5, 1);
        for (int ch : { 0, 1 })
            e.setGroupMember(GroupKind::Fader, 0, Row::Input, ch, true);
        for (int ch : { 2, 3 })
            e.setGroupMember(GroupKind::Fader, 1, Row::Input, ch, true);
        // Both hands are where the faders are no longer.
        e.hold(level(0), 1.0, 1, 5);
        for (int edit = 1; edit <= 200; ++edit)
            e.hold(level(2), 1.0, 2, edit);
        e.set(level(0), 0.9, 1, 5);
        QCOMPARE(e.mixer().get(level(0)), std::optional(0.9));
        QCOMPARE(e.mixer().get(level(1)), std::optional(0.5));
        e.set(level(2), 0.9, 2, 200);
        QCOMPARE(e.mixer().get(level(2)), std::optional(0.9));
        QCOMPARE(e.mixer().get(level(3)), std::optional(0.5));
    }

    void twoGroupDragsOfOneClient()
    {
        Rig rig;
        Engine &e = rig.start();
        for (int ch : { 0, 1, 2 }) {
            e.set(level(ch), 0.5, 1);
            e.setGroupMember(GroupKind::Fader, 0, Row::Input, ch, true);
        }
        double hands[] = { levelToPos(0.5), levelToPos(0.5) };
        for (int ch : { 0, 1 }) // pressed, but not moved yet
            e.hold(level(ch), 0.5, 1, 5 + ch);
        // Away from each other, by 0.01 a message
        for (int i = 0; i < 40; ++i) {
            const int ch = i % 2;
            const double before = levelToPos(*e.mixer().get(level(2)));
            hands[ch] += ch == 0 ? 0.01 : -0.01;
            e.set(level(ch), posToLevel(hands[ch]), 1, 5 + ch);
            const double moved = std::abs(levelToPos(*e.mixer().get(level(2))) - before);
            QVERIFY2(moved <= 0.01 + 1e-9, qPrintable(QString("message %1: %2").arg(i).arg(moved)));
        }
    }

    // --- Snapshots

    void recallGivesExactlyWhatWasStored()
    {
        Rig rig;
        Engine &e = rig.start();
        e.set({ Kind::Link, Row::Input, 0 }, 1, 1);
        e.set(level(0), 1.0 / 3, 1);
        e.set(pan(0), 0.3, 1);
        e.set({ Kind::Solo, Row::Input, 0 }, 1, 1);
        e.set({ Kind::Solo, Row::Input, 5 }, 1, 1);
        e.set({ Kind::Mute, Row::Playback, 4 }, 1, 1);
        e.set({ Kind::Link, Row::Output, 2 }, 1, 1);
        e.set({ Kind::OutputLevel, Row::Output, 2 }, 0.4, 1);
        e.set({ Kind::SoloMaster }, 0, 1);
        e.storeSnapshot(2);
        const Mixer stored = e.mixer();

        for (int ch : { 0, 1, 6 }) // must not act on the recall
            for (GroupKind kind : { GroupKind::Fader, GroupKind::Solo })
                e.setGroupMember(kind, 0, Row::Input, ch, true);
        e.set({ Kind::Link, Row::Input, 0 }, 0, 1, 1);
        e.set(level(1), 0.9, 1, 2);
        e.set(pan(1), 0.1, 1, 3);
        e.set({ Kind::Solo, Row::Input, 1 }, 0, 1, 4);
        e.set({ Kind::Link, Row::Input, 6 }, 1, 1, 5);
        e.set(level(6, 3), 0.9, 1, 6);
        e.set({ Kind::OutputLevel, Row::Output, 3 }, 0.8, 1, 7);
        const Mixer edited = e.mixer();
        rig.settle();
        const std::vector<int> before = rig.allGains();
        rig.card.writes.clear();
        QSignalSpy spy(&e, &Engine::changed);
        e.recallSnapshot(2);
        QVERIFY(sameState(e.mixer(), stored));
        QCOMPARE(spy.count(), 1);
        QCOMPARE(spy[0][1].toInt(), 0);
        rig.settle();
        QVERIFY(rig.showsTheCard());
        QVERIFY(!rig.card.writes.empty());
        for (const GainWrite &g : rig.card.writes)
            QVERIFY(before[size_t(g.src * 26 + g.dst)] != g.value);

        e.undo();
        QVERIFY(sameState(e.mixer(), edited));
        e.undo(); // the edit before it
        QCOMPARE(e.mixer().get({ Kind::OutputLevel, Row::Output, 3 }), std::optional(0.4));
        e.redo();
        e.redo();
        QVERIFY(sameState(e.mixer(), stored));
        spy.clear();
        e.recallSnapshot(2);
        QCOMPARE(spy.count(), 0); // nothing to change
        e.undo();
        QVERIFY(sameState(e.mixer(), edited)); // nor to undo
    }

    void eachRecallIsAStepOfItsOwn()
    {
        Rig rig;
        Engine &e = rig.start();
        for (int slot : { 0, 1, 2 }) {
            e.set(level(0), 0.1 * (slot + 1), 0);
            e.storeSnapshot(slot);
        }
        e.recallSnapshot(0);
        e.recallSnapshot(1);
        e.undo();
        QCOMPARE(e.mixer().get(level(0)), std::optional(0.1));
        e.undo();
        QCOMPARE(e.mixer().get(level(0)), std::optional(0.1 * 3));
    }

    void recallLeavesTheRestAlone()
    {
        Rig rig;
        monitored(rig);
        Engine &e = *rig.engine;
        e.storeSnapshot(0);
        e.set({ Kind::Dim }, 1, 0);
        e.set({ Kind::Mono }, 1, 0);
        e.set({ Kind::DimLevel }, 0.2, 0);
        e.set({ Kind::MuteGroup, {}, 1 }, 1, 0);
        e.setName(Row::Input, 0, "Vox", 0);
        e.setRole(4, Role::Phones1);
        e.setGroupMember(GroupKind::Fader, 0, Row::Input, 0, true);
        rig.settle();
        const std::vector<int> dimmed = rig.allGains();
        const Roles roles = e.mixer().roles();
        e.set(level(3, 0, Row::Playback), 0.5, 0);
        e.recallSnapshot(0);
        rig.settle();
        QCOMPARE(rig.allGains(), dimmed);
        QCOMPARE(e.mixer().get({ Kind::Dim }), std::optional(1.0));
        QCOMPARE(e.mixer().get({ Kind::Mono }), std::optional(1.0));
        QCOMPARE(e.mixer().get({ Kind::DimLevel }), std::optional(0.2));
        QCOMPARE(e.mixer().get({ Kind::MuteGroup, {}, 1 }), std::optional(1.0));
        QVERIFY(e.mixer().roles() == roles);
        QCOMPARE(e.name(Row::Input, 0), QStringLiteral("Vox"));
        QCOMPARE(e.groups().members[0][0].size(), size_t(1));
        // Nor does it hold them.
        e.storeSnapshot(1);
        rig.stop();
        const QJsonObject mix = rig.json()["snapshots"][1]["speeds"]["single"].toObject();
        QVERIFY(!mix.isEmpty());
        for (const QString &path : mix.keys())
            QVERIFY2(isMixControl(fromPath(path.toStdString()).value().kind), qPrintable(path));
    }

    void snapshotSlots()
    {
        Rig rig;
        Engine &e = rig.start();
        QSignalSpy spy(&e, &Engine::snapshotsChanged);
        QCOMPARE(e.activeSnapshot(), -1);
        QVERIFY(!e.snapshotModified());
        QCOMPARE(e.snapshots()[7], (SnapshotEntry{ "Snapshot 8", false }));
        for (int slot : { -1, 8 }) {
            QVERIFY(!e.storeSnapshot(slot));
            QVERIFY(!e.recallSnapshot(slot));
            e.renameSnapshot(slot, "x");
            e.clearSnapshot(slot);
        }
        QVERIFY(!e.recallSnapshot(0)); // empty
        e.clearSnapshot(0);
        e.renameSnapshot(0, "Snapshot 1");
        e.set(level(0), 0.5, 0);
        QCOMPARE(spy.count(), 0);
        QVERIFY(!e.snapshotModified()); // there is none

        e.renameSnapshot(0, " Tra\ncking ");
        QCOMPARE(e.snapshots()[0], (SnapshotEntry{ "Tracking", false }));
        QVERIFY(e.storeSnapshot(0));
        QCOMPARE(e.snapshots()[0], (SnapshotEntry{ "Tracking", true }));
        QCOMPARE(e.activeSnapshot(), 0);
        QCOMPARE(spy.count(), 2);
        e.set({ Kind::Dim }, 1, 0);
        e.set({ Kind::FaderGroup }, 0, 0);
        QVERIFY(!e.snapshotModified());
        e.set(level(0), 0.6, 0);
        QVERIFY(e.snapshotModified());
        e.set(level(0), 0.7, 0);
        QCOMPARE(spy.count(), 3); // once is enough
        QVERIFY(e.recallSnapshot(0));
        QVERIFY(e.recallSnapshot(0)); // nothing to change
        QVERIFY(!e.snapshotModified());
        e.undo();
        QVERIFY(e.snapshotModified());
        e.storeSnapshot(1);
        QCOMPARE(e.activeSnapshot(), 1);
        QVERIFY(!e.snapshotModified());
        e.renameSnapshot(1, "");
        QCOMPARE(e.snapshots()[1].name, QStringLiteral("Snapshot 2"));

        e.clearSnapshot(0);
        QCOMPARE(e.snapshots()[0], (SnapshotEntry{ "Snapshot 1", false }));
        QCOMPARE(e.activeSnapshot(), 1);
        e.clearSnapshot(1);
        QCOMPARE(e.activeSnapshot(), -1);
        QVERIFY(!e.snapshotModified());
    }

    void groupsAndSnapshotsInTheFile()
    {
        Rig rig;
        Engine &e = rig.start();
        e.set(level(0), 0.5, 0);
        QVERIFY(e.savePending());
        QVERIFY(!rig.json().contains("groups"));
        QVERIFY(!rig.json().contains("snapshots"));
        e.storeSnapshot(1);
        e.renameSnapshot(1, "Tracking");
        e.setGroupMember(GroupKind::Fader, 0, Row::Input, 0, true);
        e.setGroupMember(GroupKind::Fader, 0, Row::Input, 6, true); // not at the other rate
        e.setGroupMember(GroupKind::Solo, 3, Row::Playback, 8, true);
        const Mixer stored = e.mixer();
        Engine &again = rig.start();
        const QJsonArray none, snapshots = rig.json()["snapshots"].toArray();
        QCOMPARE(rig.json()["groups"].toObject(),
                 (QJsonObject{ { "fader", QJsonArray{ QJsonArray{ "input/adat1.1", "input/adat1.7" }, none, none, none } },
                               { "mute", QJsonArray{ none, none, none, none } },
                               { "solo", QJsonArray{ none, none, none, QJsonArray{ "playback/adat2.1" } } } }));
        QCOMPARE(snapshots.size(), 8);
        QCOMPARE(snapshots[0].toObject(), QJsonObject());
        QCOMPARE(snapshots[1]["name"].toString(), QStringLiteral("Tracking"));
        QCOMPARE(snapshots[1]["speeds"].toObject().keys(), QStringList("single"));
        QCOMPARE(snapshots[1]["speeds"]["single"]["/input/1/send/1/level"].toDouble(), 0.5);

        QCOMPARE(again.activeSnapshot(), -1);
        rig.card.setSpeed(Speed::Double);
        QCOMPARE(again.groups().members[0][0], (std::set<Strip>{ { Row::Input, 0 } }));
        QCOMPARE(again.groups().members[2][3], (std::set<Strip>{ { Row::Playback, 4 } }));
        again.setGroupMember(GroupKind::Fader, 0, Row::Input, 1, true);
        QCOMPARE(again.snapshots()[1], (SnapshotEntry{ "Tracking", false }));
        const Mixer before = again.mixer();
        again.recallSnapshot(1);
        QVERIFY(sameState(again.mixer(), before));
        again.set(level(0), 0.9, 0);
        again.storeSnapshot(1);
        QCOMPARE(again.activeSnapshot(), 1);
        rig.card.setSpeed(Speed::Single);
        QCOMPARE(again.activeSnapshot(), -1);
        QCOMPARE(again.groups().members[0][0], (std::set<Strip>{ { Row::Input, 0 }, { Row::Input, 1 }, { Row::Input, 6 } }));
        again.set(level(0), 0.1, 0);
        again.recallSnapshot(1);
        QVERIFY(sameState(again.mixer(), stored));
        rig.stop();
        QCOMPARE(rig.json()["snapshots"][1]["speeds"].toObject().keys(), (QStringList{ "double", "single" }));
    }

    // Groups, names and snapshots go to the file, but not the mix that is not to.
    void savedWithoutTheMix()
    {
        Rig rig;
        rig.start().set(level(0), 0.5, 0);
        rig.stop();
        const QJsonObject speeds = rig.json()["speeds"].toObject();
        rig.card.poke(0, 0, 77);
        rig.otherMixer = true;
        Engine &e = rig.start();
        e.setGroupMember(GroupKind::Fader, 0, Row::Input, 0, true);
        e.renameSnapshot(1, "x");
        e.storeSnapshot(0);
        rig.stop();
        QCOMPARE(rig.json()["speeds"].toObject(), speeds);
        QCOMPARE(rig.json()["snapshots"][0]["speeds"]["single"]["/input/1/send/1/level"].toDouble(), 77.0 / kUnity);
        QVERIFY(rig.json().contains("groups"));

        rig.start().set(level(1), 0.5, 0);
        rig.engine->recallSnapshot(0); // an edit like any other
        rig.stop();
        QCOMPARE(rig.saved("single")["/input/1/send/1/level"].toDouble(), 77.0 / kUnity);

        Rig silent;
        silent.reboot();
        silent.start().storeSnapshot(0);
        QVERIFY(silent.engine->snapshots()[0].filled);
        silent.stop();
        QCOMPARE(silent.json()["speeds"].toObject(), QJsonObject());
        QVERIFY(silent.start().snapshots()[0].filled);
    }

    void noSnapshotsWithoutAMix()
    {
        Rig rig;
        rig.write(quoted("{'version':1,'snapshots':[{'speeds':{'single':{'/input/1/send/1/level':1}}}]}"));
        rig.card.failReads = true;
        Engine &e = rig.start();
        QVERIFY(!e.storeSnapshot(1));
        QVERIFY(!e.recallSnapshot(0));
        QVERIFY(!e.snapshots()[1].filled);
        QCOMPARE(e.mixer().get(level(0)), std::optional(0.0));
        rig.card.failReads = false;
        QSignalSpy reset(&e, &Engine::reset);
        QTRY_COMPARE_WITH_TIMEOUT(reset.count(), 1, 3000);
        e.recallSnapshot(0);
        QCOMPARE(e.mixer().get(level(0)), std::optional(1.0));
    }

    // Talk is as loud as the phones' own fader lets it.
    void talkIsNotLouderAfterTheFirstVisit_data()
    {
        QTest::addColumn<QString>("how");
        QTest::addColumn<double>("left");
        QTest::addColumn<double>("right");
        for (const char *how : { "running", "talking", "dimmed", "without Main", "restarted", "old mixer",
                                 "no layout between", "cannot be read" })
            for (const auto &[left, right] : { std::pair(0.05, 0.05), std::pair(0.4, 0.05), std::pair(0.0, 0.0),
                                               std::pair(0.00001, 0.0005), std::pair(0.0, 0.3) })
                QTest::addRow("%s, %g and %g", how, left, right) << QString(how) << left << right;
    }
    void talkIsNotLouderAfterTheFirstVisit()
    {
        QFETCH(QString, how);
        QFETCH(double, left);
        QFETCH(double, right);
        Rig rig;
        monitored(rig);
        rig.engine->setRole(12, Role::Phones1);
        rig.engine->setTalkInput(25);
        rig.engine->set(level(24, 12, Row::Playback), 0.8, 0);
        rig.engine->set(pan(24, 12, Row::Playback), 0.4, 0);
        rig.engine->set(level(25, 12, Row::Playback), 0.7, 0);
        rig.engine->set({ Kind::Mute, Row::Playback, 25 }, 1, 0);
        setOutput(*rig.engine, 12, left, right);
        if (how == "without Main")
            rig.engine->setRole(0, Role::None);
        if (how == "dimmed")
            rig.engine->set({ Kind::Dim }, 1, 0);
        const std::map<int, int> before = talkGains(rig);
        QCOMPARE(before.at(24), int(std::lround(kUnity * left)));
        QCOMPARE(before.at(25), int(std::lround(kUnity * right)));
        const std::vector<int> gains = rig.allGains();

        if (how == "talking")
            rig.engine->set({ Kind::Talkback }, 1, 0);
        if (how == "restarted")
            rig.stop();
        if (how == "old mixer")
            rig.setOtherMixer(true);
        if (how == "no layout between")
            rig.card.setNoLayout(true);
        if (how == "cannot be read")
            rig.card.failReads = true;
        rig.settle();
        rig.card.noLayout = false;
        rig.card.setSpeed(Speed::Double);
        if (how == "restarted")
            rig.start();
        if (how == "cannot be read") {
            rig.card.failReads = false;
            QTRY_VERIFY_WITH_TIMEOUT(rig.engine->warnings().empty(), 3000);
        }
        rig.settle();
        QCOMPARE(rig.allGains(), gains);
        QVERIFY(rig.showsTheCard());
        const Engine &e = *rig.engine;
        QCOMPARE(e.mixer().get({ Kind::OutputLevel, Row::Output, 12 }), std::optional(left));
        QCOMPARE(e.mixer().get({ Kind::OutputLevel, Row::Output, 13 }), std::optional(right));
        const std::map<int, int> after = talkGains(rig);
        QCOMPARE(after, before);
        QCOMPARE(rig.allGains(), gains);

        // The sends are as they were, also behind a fader that was down.
        if (how != "restarted" && how != "no layout between") {
            setOutput(*rig.engine, 6, 1, 1);
            rig.settle();
            const double tolerance = left == 0.4 || left == 0.05 ? 30 : 1;
            QVERIFY(std::abs(rig.card.gain(kPlayback + 24, 24) - kUnity * 0.8 * 0.6) <= tolerance);
            QVERIFY(std::abs(rig.card.gain(kPlayback + 24, 25) - kUnity * 0.8 * 0.4) <= tolerance);
            QCOMPARE(rig.card.gain(kPlayback + 25, 24), 0); // was muted
        }

        // Neither do later visits change it.
        const Mixer twice = rig.engine->mixer();
        for (Speed speed : { Speed::Single, Speed::Double }) {
            rig.card.setSpeed(speed);
            rig.settle();
        }
        QVERIFY(how == "old mixer" || sameState(rig.engine->mixer(), twice));
    }

    // The phones do not exist at the speed in between.
    void talkIsNotLouderAfterASpeedWithoutThePhones()
    {
        Rig rig;
        rig.card.kind = CardType::H9632;
        Engine &e = rig.start();
        e.setRole(1, Role::Phones1);
        e.setTalkInput(8); // SPDIF
        setOutput(e, 1, 0.05, 0.1);
        const std::map<int, int> before = talkGains(rig);
        QCOMPARE(before, (std::map<int, int>{ { 2, 1638 }, { 3, 3277 } }));
        rig.card.setNoLayout(true); // quad speed
        rig.settle();
        QCOMPARE(e.mixer().layout().pairs.size(), size_t(2));
        QCOMPARE(e.mixer().roles().phones[0], -1);
        const std::vector<int> gains = rig.allGains();
        {
            const QSignalBlocker quiet(rig.card);
            rig.card.noLayout = false;
        }
        rig.card.setSpeed(Speed::Double);
        rig.settle();
        QCOMPARE(e.mixer().roles().phones[0], 1);
        QCOMPARE(rig.allGains(), gains);
        QCOMPARE(talkGains(rig), before);
    }

    // The first layout has no controls for these gains, so the phones' fader is not
    // in them. No send could make them with it.
    void talkIsNotLouderBesideGainsOfNobody()
    {
        Rig rig;
        rig.card.setSpeed(Speed::Double);
        rig.card.poke(kPlayback, 24, kUnity); // a source that only single speed has
        Engine &e = rig.start();
        e.setRole(6, Role::Phones1);
        e.setTalkInput(13);
        setOutput(e, 6, 0.05, 0.05);
        const std::map<int, int> before = talkGains(rig);
        const std::vector<int> gains = rig.allGains();
        rig.card.setSpeed(Speed::Single);
        rig.settle();
        QCOMPARE(rig.allGains(), gains);
        QCOMPARE(e.mixer().get(level(0, 12, Row::Playback)), std::optional(kMaxLevel));
        QCOMPARE(talkGains(rig), before);
        QCOMPARE(rig.allGains(), gains);
        e.set(level(0, 12, Row::Playback), 1.0, 0); // now it is what the faders say
        rig.settle();
        QCOMPARE(rig.card.gain(kPlayback, 24), 1638);
    }

    // A saved mix with the phones turned down is put back whatever the card plays by then.
    // The rate before had no strip for what plays there, and the phones are off as far as
    // the mixer knows. Whoever wears them needs a way to end it.
    void stripSilencesWhatPlaysBehindPhonesThatAreOff_data()
    {
        QTest::addColumn<QString>("how");
        for (const char *how : { "mute", "solo elsewhere", "send off" })
            QTest::newRow(how) << QString(how);
    }
    void stripSilencesWhatPlaysBehindPhonesThatAreOff()
    {
        QFETCH(QString, how);
        Rig rig;
        rig.card.setSpeed(Speed::Double);
        Engine &e = rig.start();
        e.setRole(4, Role::Phones1);
        setOutput(e, 4, 0, 0);
        rig.settle();
        const int left = e.mixer().layout().outputs[8].hw;
        rig.card.poke(kPlayback + 6, left, kUnity);
        rig.card.poke(kPlayback + 6, left + 1, 1000);
        rig.card.writes.clear();
        rig.card.setSpeed(Speed::Single);
        rig.settle();
        const int phones = e.mixer().roles().phones[0];
        QCOMPARE(e.mixer().get({ Kind::OutputLevel, Row::Output, 2 * phones }), std::optional(0.0));
        e.set(level(3), 0.5, 0); // something else leaves it alone
        rig.settle();
        QCOMPARE(rig.card.gain(kPlayback + 6, left), kUnity);

        if (how == "mute")
            e.set({ Kind::Mute, Row::Playback, 6 }, 1, 0);
        else if (how == "send off")
            e.set(level(6, phones, Row::Playback), 0, 0);
        else
            e.set({ Kind::Solo, Row::Input, 3 }, 1, 0);
        rig.settle();
        QCOMPARE(rig.card.gain(kPlayback + 6, left), 0);
        QCOMPARE(rig.card.gain(kPlayback + 6, left + 1), 0);
    }

    void restoredPhonesAreWritten_data()
    {
        QTest::addColumn<bool>("restarted"); // or a visit to another rate
        QTest::addColumn<double>("output");
        QTest::addColumn<double>("send");
        for (bool restarted : { true, false })
            for (const auto &[output, send] : { std::pair(0.0, 1.0), std::pair(0.05, 1.0), std::pair(0.05, 2.0), std::pair(1.0, 1.0) })
                QTest::addRow("%s, output %g, send %g", restarted ? "restarted" : "rate", output, send)
                    << restarted << output << send;
    }
    void restoredPhonesAreWritten()
    {
        QFETCH(bool, restarted);
        QFETCH(double, output);
        QFETCH(double, send);
        Rig rig;
        rig.start();
        if (!restarted) { // both have a mix
            rig.card.setSpeed(Speed::Double);
            rig.settle();
            rig.card.setSpeed(Speed::Single);
            rig.settle();
        }
        rig.engine->setRole(12, Role::Phones1);
        rig.engine->set(level(24, 12, Row::Playback), send, 0);
        rig.engine->set(pan(24, 12, Row::Playback), 0, 0);
        setOutput(*rig.engine, 12, output, output);
        rig.settle();
        const int wanted = rig.card.gain(kPlayback + 24, 24);
        QCOMPARE(wanted, int(std::lround(std::min(kUnity * output * send, 65535.0))));

        if (restarted)
            rig.stop();
        else
            rig.card.setSpeed(Speed::Double);
        rig.settle();
        const int other = 32768; // from somebody else, or the other rate's mix
        rig.card.SimCard::writeGain(kPlayback + 24, 24, other);
        if (restarted)
            rig.start();
        else
            rig.card.setSpeed(Speed::Single);
        rig.settle();
        QTRY_VERIFY(std::abs(rig.card.gain(kPlayback + 24, 24) - wanted) <= 1);
        QVERIFY(rig.engine->warnings().empty());
        rig.engine->set({ Kind::Mute, Row::Playback, 24 }, 1, 0);
        rig.settle();
        QCOMPARE(rig.card.gain(kPlayback + 24, 24), 0);
    }
    void randomFirstVisits()
    {
        std::mt19937 random(20261223);
        const auto below = [&](int n) { return int(random() % unsigned(n)); };
        const auto anyLevel = [&] {
            constexpr double kSpecial[] = { 0.0, 0.0, 1e-6, 0.0004, 0.002, 0.05, 1.0 };
            const int i = below(12);
            return i < 7 ? kSpecial[i] : below(1001) / 1000.0;
        };
        int talked = 0;
        for (int run = 0; run < 150; ++run) {
            Rig rig;
            const bool startsDouble = below(3) == 0;
            if (startsDouble)
                rig.card.setSpeed(Speed::Double);
            Engine &e = rig.start();
            const Layout layout = e.mixer().layout();
            const int inputs = int(layout.inputs.size()), pairs = int(layout.pairs.size());
            e.setTalkInput(inputs - 1 - below(2)); // SPDIF has the same number at both speeds
            for (Role role : { Role::Main, Role::SpeakerB, Role::Phones1, Role::Phones2, Role::Phones3 })
                if (below(4) != 0)
                    e.setRole(below(pairs), role);
            for (int i = 0; i < 80; ++i) {
                const int ch = below(inputs), pair = below(pairs);
                const Row row = below(2) ? Row::Input : Row::Playback;
                switch (below(6)) {
                case 0: e.set(level(ch, pair, row), below(201) / 100.0, 0); break;
                case 1: e.set(pan(ch, pair, row), below(101) / 100.0, 0); break;
                case 2:
                case 3: e.set({ Kind::OutputLevel, Row::Output, below(2 * pairs) }, anyLevel(), 0); break;
                case 4: e.set({ below(4) ? Kind::Mute : Kind::Solo, row, ch }, below(2), 0); break;
                case 5: e.set({ Kind::Link, below(2) ? Row::Output : row, ch }, below(2), 0); break;
                }
            }
            for (Kind kind : { Kind::Dim, Kind::Mono, Kind::SpeakerB })
                e.set({ kind }, below(3) == 0, 0);
            e.set({ Kind::TalkbackLevel }, anyLevel(), 0);
            const std::map<int, int> before = talkGains(rig);
            const std::vector<int> gains = rig.allGains();

            const int how = below(4);
            if (how == 0)
                e.set({ Kind::Talkback }, 1, 0);
            if (how == 1)
                rig.stop();
            rig.card.setSpeed(startsDouble ? Speed::Single : Speed::Double);
            if (how == 1)
                rig.start();
            rig.settle();
            const QByteArray where = "run " + QByteArray::number(run);
            QVERIFY2(rig.allGains() == gains, where);
            for (const Change &c : rig.engine->mixer().all())
                QVERIFY2(std::isfinite(c.value) && c.value >= 0.0 && c.value <= kMaxLevel, where);
            for (const auto &[dst, gain] : talkGains(rig)) {
                const auto was = before.find(dst);
                if (was == before.end())
                    continue; // these phones did not exist
                ++talked;
                QVERIFY2(gain <= was->second + 1, where + ": " + QByteArray::number(was->second) + " to "
                                                      + QByteArray::number(gain));
            }
        }
        QVERIFY(talked > 100);
    }

    // An output that is no longer Main or Speaker B is not dimmed any more, so its
    // own level takes over what dim did.
    void dimmedOutputLosesItsRole_data()
    {
        QTest::addColumn<QString>("what");
        QTest::addColumn<bool>("linked");
        QTest::addColumn<bool>("talking");
        for (const char *what : { "Main away", "Main elsewhere", "Main to phones", "B takes Main", "B away", "B elsewhere" })
            for (bool linked : { false, true })
                for (bool talking : { false, true })
                    QTest::addRow("%s%s%s", what, linked ? ", linked" : "", talking ? ", talking" : "")
                        << QString(what) << linked << talking;
    }
    void dimmedOutputLosesItsRole()
    {
        QFETCH(QString, what);
        QFETCH(bool, linked);
        QFETCH(bool, talking);
        const bool ofB = what == "B away" || what == "B elsewhere";
        const int pair = ofB ? 1 : 0;
        Rig rig;
        monitored(rig);
        Engine &e = *rig.engine;
        const std::vector<double> levels{ 0.5, linked ? 0.5 : 0.8 };
        // Speaker B's own sends are the same as Main's.
        for (int ch : { 2, 3 }) {
            e.set(level(ch, 0, Row::Playback), 0.0, 0);
            e.set(level(ch, 1, Row::Playback), 0.0, 0);
        }
        for (int ch : { 0, 1 })
            e.set(level(ch, 1, Row::Playback), 1.0, 0);
        setOutput(e, pair, levels[0], levels[1]);
        if (linked)
            e.set({ Kind::Link, Row::Output, 2 * pair }, 1, 0);
        e.set({ Kind::SpeakerB }, ofB, 0);
        e.set({ talking ? Kind::Talkback : Kind::Dim }, 1, 0);
        rig.settle();
        const auto played = [&] {
            return std::vector{ rig.card.gain(kPlayback, 2 * pair), rig.card.gain(kPlayback + 1, 2 * pair + 1) };
        };
        const std::vector<int> before = played();
        QCOMPARE(before[0], int(std::lround(kUnity * 0.05)));
        rig.card.writes.clear();
        QSignalSpy changed(&e, &Engine::changed);

        if (what == "Main away")
            e.setRole(0, Role::None);
        else if (what == "Main elsewhere")
            e.setRole(5, Role::Main);
        else if (what == "Main to phones")
            e.setRole(0, Role::Phones1);
        else if (what == "B takes Main")
            e.setRole(1, Role::Main);
        else if (what == "B away")
            e.setRole(1, Role::None);
        else
            e.setRole(5, Role::SpeakerB);
        rig.settle();
        QCOMPARE(played(), before);
        QCOMPARE(changed.count(), 1);
        for (int side : { 0, 1 })
            QCOMPARE(e.mixer().get({ Kind::OutputLevel, Row::Output, 2 * pair + side }), std::optional(levels[size_t(side)] * 0.1));
        QVERIFY(!e.canUndo()); // it would bring the old level back
        e.set({ talking ? Kind::Talkback : Kind::Dim }, 0, 0);
        rig.settle();
        QCOMPARE(played(), before);
        QVERIFY(rig.showsTheCard());
        rig.stop();
        rig.start();
        QCOMPARE(played(), before);
    }

    // Switching to it must not be louder than Main was.
    void speakerBStartsAtMainsLevel_data()
    {
        QTest::addColumn<QString>("order");
        QTest::addColumn<bool>("linked");
        QTest::addColumn<bool>("switchedOn");
        for (const char *order : { "Main first", "B first", "B elsewhere" })
            for (bool linked : { false, true })
                for (bool switchedOn : { false, true })
                    QTest::addRow("%s%s%s", order, linked ? ", linked" : "", switchedOn ? ", on" : "")
                        << QString(order) << linked << switchedOn;
    }
    void speakerBStartsAtMainsLevel()
    {
        QFETCH(QString, order);
        QFETCH(bool, linked);
        QFETCH(bool, switchedOn);
        Rig rig;
        Engine &e = rig.start();
        const int b = order == "B elsewhere" ? 5 : 1;
        for (int ch : { 0, 1 })
            e.set(level(ch, 0, Row::Playback), 1.0, 0);
        setOutput(e, 0, 0.02, linked ? 0.02 : 0.03);
        e.set({ Kind::Link, Row::Output, 2 * b }, linked, 0);
        // The other rate has another level for Main, and a mix of its own.
        rig.settle();
        rig.card.setSpeed(Speed::Double);
        rig.settle();
        setOutput(e, 0, 0.01, 0.01);
        rig.settle();
        rig.card.setSpeed(Speed::Single);
        rig.settle();
        e.set({ Kind::SpeakerB }, switchedOn, 0);
        if (order == "B first")
            e.setRole(b, Role::SpeakerB);
        e.setRole(0, Role::Main);
        if (order == "B elsewhere")
            e.setRole(1, Role::SpeakerB);
        rig.card.writes.clear();
        if (order != "B first")
            e.setRole(b, Role::SpeakerB);
        rig.settle();
        const auto output = [&](int pair, int side) {
            return *e.mixer().get({ Kind::OutputLevel, Row::Output, 2 * pair + side });
        };
        for (int side : { 0, 1 })
            QCOMPARE(output(b, side), output(0, side));
        QVERIFY(!e.canUndo());
        e.set({ Kind::SpeakerB }, 1, 0);
        rig.settle();
        QCOMPARE(rig.card.gain(kPlayback, 2 * b), int(std::lround(kUnity * 0.02)));

        // From now on it is its own.
        setOutput(e, b, 0.01, 0.01);
        e.set({ Kind::OutputLevel, Row::Output, 0 }, 0.5, 0);
        QCOMPARE(output(b, 0), 0.01);
        e.setRole(4, Role::Main);
        QCOMPARE(output(b, 0), 0.01);

        // The other rate has the same outputs there.
        rig.card.setSpeed(Speed::Double);
        rig.settle();
        const Roles roles = e.mixer().roles();
        QVERIFY(roles.speakerB >= 0);
        QVERIFY(output(roles.speakerB, 0) <= 0.0101);
        QVERIFY(rig.showsTheCard());
    }

    // The role goes at every speed, so the mixes of the others need it as well.
    void dimmedMainLosesItsRoleAtTheOtherRate()
    {
        for (bool dim : { false, true }) {
            Rig rig;
            monitored(rig);
            Engine &e = *rig.engine;
            setOutput(e, 0, 0.5, 1);
            e.set({ Kind::Dim }, dim, 0);
            rig.settle();
            const int before = rig.card.gain(kPlayback + 1, 1);
            for (Speed speed : { Speed::Double, Speed::Single })
                rig.card.setSpeed(speed);
            e.setRole(0, Role::None);
            for (Speed speed : { Speed::Double, Speed::Single }) {
                rig.card.setSpeed(speed);
                rig.settle();
                QCOMPARE(rig.card.gain(kPlayback + 1, 1), before);
                QVERIFY(std::abs(*e.mixer().get({ Kind::OutputLevel, Row::Output, 0 }) - (dim ? 0.05 : 0.5)) < 1e-9);
            }
        }
    }

    // While Speaker B plays, Main is silent. It must not play all at once, and at its full
    // level, only because it is no longer Main.
    void silentMainLosesItsRole_data()
    {
        QTest::addColumn<QString>("what");
        QTest::addColumn<bool>("dim");
        QTest::addColumn<bool>("otherRate");
        for (const char *what : { "away", "elsewhere", "phones", "B takes it" })
            for (bool dim : { false, true })
                for (bool otherRate : { false, true })
                    QTest::addRow("%s%s%s", what, dim ? ", dimmed" : "", otherRate ? ", other rate" : "")
                        << QString(what) << dim << otherRate;
    }
    void silentMainLosesItsRole()
    {
        QFETCH(QString, what);
        QFETCH(bool, dim);
        QFETCH(bool, otherRate);
        Rig rig;
        monitored(rig);
        Engine &e = *rig.engine;
        for (int ch : { 0, 1 })
            e.set(level(ch, 0, Row::Playback), 1.0, 0);
        const auto played = [&] { return rig.card.gain(kPlayback, 0); };
        QVERIFY(played() > 0);
        e.set({ Kind::Dim }, dim, 0);
        e.set({ Kind::SpeakerB }, 1, 0);
        rig.settle();
        QCOMPARE(played(), 0);
        if (otherRate) {
            rig.card.setSpeed(Speed::Double);
            rig.settle();
        }

        if (what == "away")
            e.setRole(0, Role::None);
        else if (what == "elsewhere")
            e.setRole(5, Role::Main);
        else if (what == "phones")
            e.setRole(0, Role::Phones1);
        else
            e.setRole(1, Role::Main);
        if (otherRate)
            rig.card.setSpeed(Speed::Single);
        rig.settle();
        QCOMPARE(played(), 0);
        for (int out : { 0, 1 })
            QCOMPARE(e.mixer().get({ Kind::OutputLevel, Row::Output, out }), std::optional(0.0));
        QVERIFY(!e.canUndo()); // it would bring the old level back
        QVERIFY(rig.showsTheCard());
        e.set({ Kind::OutputLevel, Row::Output, 0 }, 0.5, 0);
        rig.settle();
        QVERIFY(played() > 0); // an output like any other
    }

    // A snapshot can be older than the choice of Speaker B, whose outputs then had
    // another use and another level.
    void recallLeavesSpeakerBsLevelAlone_data()
    {
        QTest::addColumn<bool>("linked");
        QTest::newRow("not linked") << false;
        QTest::newRow("linked in the snapshot") << true;
    }
    void recallLeavesSpeakerBsLevelAlone()
    {
        QFETCH(bool, linked);
        Rig rig;
        Engine &e = rig.start();
        const auto output = [&](int out) { return *e.mixer().get({ Kind::OutputLevel, Row::Output, out }); };
        const ParamId link{ Kind::Link, Row::Output, 2 };
        for (int ch : { 0, 1 })
            e.set(level(ch, 0, Row::Playback), 1.0, 0);
        setOutput(e, 0, 0.03, 0.03);
        setOutput(e, 1, 1.0, 1.0);
        e.set(link, linked, 0);
        e.setRole(0, Role::Main);
        QVERIFY(e.storeSnapshot(0));
        e.set(link, 0, 0);
        e.setRole(1, Role::SpeakerB);
        QCOMPARE(output(2), 0.03);
        e.set({ Kind::OutputLevel, Row::Output, 3 }, 0.02, 0);
        e.set({ Kind::OutputLevel, Row::Output, 0 }, 0.01, 0);

        QVERIFY(e.recallSnapshot(0));
        QCOMPARE(output(0), 0.03);
        QCOMPARE(output(2), linked ? 0.02 : 0.03); // linked outputs have one level: the lower
        QCOMPARE(output(3), 0.02);
        e.set({ Kind::SpeakerB }, 1, 0);
        rig.settle();
        QCOMPARE(rig.card.gain(kPlayback, 2), int(std::lround(kUnity * output(2))));
        QVERIFY(rig.showsTheCard());

        // Without the role it is an output like any other.
        e.set({ Kind::SpeakerB }, 0, 0);
        e.setRole(1, Role::None);
        QVERIFY(e.recallSnapshot(0));
        QCOMPARE(output(2), 1.0);
    }

    void otherRoleChangesKeepTheLevels()
    {
        Rig rig;
        monitored(rig);
        Engine &e = *rig.engine;
        e.setRole(0, Role::None); // not dimmed
        e.setRole(0, Role::Main);
        e.set({ Kind::Dim }, 1, 0);
        e.setRole(5, Role::Phones1);
        e.setRole(5, Role::Phones2);
        e.setRole(5, Role::None);
        e.setTalkInput(3);
        for (int out = 0; out < 26; ++out)
            QCOMPARE(e.mixer().get({ Kind::OutputLevel, Row::Output, out }), std::optional(1.0));
        QVERIFY(e.canUndo());
    }
};

// "--part 2/4" runs every fourth function from the second on. They mostly wait, so that
// ctest can run the parts at the same time.
int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    TestEngine test;
    QStringList arguments = app.arguments();
    const qsizetype at = arguments.indexOf(QStringLiteral("--part"));
    if (at < 0)
        return QTest::qExec(&test, arguments);
    const QStringList part = arguments.value(at + 1).split(QLatin1Char('/'));
    const int first = part.value(0).toInt(), parts = part.value(1).toInt();
    if (first < 1 || first > parts)
        qFatal("--part wants a number such as 2/4");
    arguments.remove(at, 2);
    int count = 0;
    const QMetaObject *functions = test.metaObject();
    for (int i = functions->methodOffset(); i < functions->methodCount(); ++i) {
        const QByteArray name = functions->method(i).name();
        if (functions->method(i).methodType() == QMetaMethod::Slot && !name.endsWith("_data") && count++ % parts == first - 1)
            arguments.append(QString::fromLatin1(name));
    }
    return QTest::qExec(&test, arguments);
}

#include "tst_engine.moc"
