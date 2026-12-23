// SPDX-License-Identifier: GPL-2.0-or-later
#include "card/sim_card.h"
#include "core/gain.h"
#include "service/engine.h"
#include "service/store.h"

#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include <cmath>
#include <limits>
#include <map>
#include <optional>
#include <random>
#include <set>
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
    int attempts = 0; // writes, failed ones included
    std::vector<GainWrite> writes;

    QString identity() const override { return id; }
    QString displayName() const override { return label; }
    CardType type() const override { return kind; }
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
    std::function<void()> onLook; // called when the engine looks for it
    std::unique_ptr<Engine> engine;

    Engine &start()
    {
        stop();
        card.writes.clear();
        engine = std::make_unique<Engine>(card, store, [this] {
            if (onLook)
                std::exchange(onLook, nullptr)();
            return otherMixer;
        }, kLookMs);
        engine->start();
        settle();
        return *engine;
    }
    // Starts or ends the old mixer; returns once the engine must have noticed.
    void setOtherMixer(bool running)
    {
        otherMixer = running;
        QTest::qWait(4 * kLookMs);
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
                         "service to put your mix back.";

} // namespace


struct Db { int v; };
class TestReview : public QObject {
    Q_OBJECT
private slots:
    void speakerBAfterPlainAdoption_data()
    {
        QTest::addColumn<QString>("how");
        for (const char *h : { "control: rate, in sync", "start while old mixer runs", "old mixer changed something, then rate" })
            QTest::newRow(h) << QString(h);
    }
    void speakerBAfterPlainAdoption()
    {
        QFETCH(QString, how);
        Rig rig;
        monitored(rig);
        setOutput(*rig.engine, 1, 0.1, 0.1); // B 20 dB below Main
        const auto playB = [&] {
            rig.engine->set({ Kind::SpeakerB }, 1, 0); rig.settle();
            const int b = rig.card.gain(kPlayback + 1, 3);
            rig.engine->set({ Kind::SpeakerB }, 0, 0); rig.settle();
            return b;
        };
        const int before = playB();
        if (how.startsWith("start")) {
            rig.stop(); rig.otherMixer = true; rig.start();
        } else {
            if (how.startsWith("old")) {
                rig.setOtherMixer(true);
                rig.card.poke(5, 10, 77);
                rig.setOtherMixer(false);
            }
            rig.card.setSpeed(Speed::Double);
        }
        rig.settle();
        QTest::qWait(200);
        const int main = rig.card.gain(kPlayback + 1, 1);
        const int role = rig.engine->mixer().roles().speakerB;
        const int after = playB();
        qInfo() << "B before" << before << "main" << main << "role" << role << "B after" << after;
        QVERIFY(after <= before + 1);
    }

    void muteBehindClosedPhones()
    {
        Rig rig;
        rig.card.setSpeed(Speed::Double);
        rig.start();
        rig.engine->setRole(4, Role::Phones1);
        const auto &out = rig.engine->mixer().layout().outputs;
        const int dst = out[8].hw;
        // find the phones at double, off
        setOutput(*rig.engine, 4, 0, 0);
        rig.settle();
        rig.card.poke(kPlayback + 6, dst, 32768); // playback 7: no strip at double
        rig.card.setSpeed(Speed::Single);
        rig.settle();
        Engine &e = *rig.engine;
        int pair = e.mixer().roles().phones[0];
        qInfo() << "dst" << dst << "pair" << pair << "level" << *e.mixer().get({Kind::OutputLevel, Row::Output, 2*pair})
                << "src hidden before" << "card" << rig.card.gain(kPlayback + 6, dst);
        e.set({ Kind::Mute, Row::Playback, 6 }, 1, 0); rig.settle();
        qInfo() << "after mute" << rig.card.gain(kPlayback + 6, dst);
        e.set({ Kind::SendLevel, Row::Playback, 6, pair }, 0, 0); rig.settle();
        const int off = rig.card.gain(kPlayback + 6, dst);
        qInfo() << "after send off" << off;
        rig.stop(); rig.start();
        qInfo() << "after restart" << rig.card.gain(kPlayback + 6, dst);
        QCOMPARE(off, 0);
    }

    void talkStaysOpen_data()
    {
        QTest::addColumn<QString>("why");
        for (const char *h : { "control", "old mixer runs", "writes fail" }) QTest::newRow(h) << QString(h);
    }
    void talkStaysOpen()
    {
        QFETCH(QString, why);
        Rig rig;
        monitored(rig);
        Engine &e = *rig.engine;
        e.setRole(12, Role::Phones1);
        e.setTalkInput(25);
        e.set({ Kind::Talkback }, 1, 0);
        rig.settle();
        if (why == "old mixer runs") rig.setOtherMixer(true);
        rig.card.failWrites(why == "writes fail");
        rig.card.setSpeed(Speed::Double);
        rig.card.failWrites(false);
        QTest::qWait(1200);
        e.set({ Kind::Talkback }, 0, 0); // released
        rig.settle();
        const int mic = rig.card.gain(25, 24);
        rig.stop(); rig.otherMixer = false; rig.start();
        qInfo() << "mic" << mic << "after restart" << rig.card.gain(25, 24);
        QCOMPARE(mic, 0);
    }

    // Everything together
    void fuzz_data()
    {
        QTest::addColumn<int>("seed");
        const int n = qEnvironmentVariableIntValue("SEEDS");
        for (int i = 0; i < (n ? n : 200); ++i) QTest::addRow("%d", i) << i;
    }
    void fuzz()
    {
        QFETCH(int, seed);
        std::mt19937 rng{ unsigned(seed) };
        const auto pick = [&](int n) { return int(rng() % unsigned(n)); };
        Rig rig;
        rig.start();
        QStringList log;
        const auto bad = [&](const QString &what) {
            QFAIL(qPrintable(what + "\n" + log.join("\n")));
        };
        const double levels[] = { 0, 0.05, 0.3, 0.7, 1, 1.5, 2 };
        for (int step = 0; step < 60; ++step) {
            Engine &e = *rig.engine;
            const std::vector<int> before = rig.allGains();
            const Mixer mixBefore = e.mixer();
            const int pairs = int(e.mixer().layout().pairs.size());
            const int ins = int(e.mixer().layout().inputs.size());
            const Row row = pick(2) ? Row::Input : Row::Playback;
            bool quieterOnly = false, same = false;
            const bool talking = e.mixer().get({ Kind::Talkback }) == 1.0;
            switch (pick(22)) {
            case 0: case 1: case 2: {
                const int ch = pick(ins), p = pick(4); const double v = levels[pick(7)];
                log << QString("send %1 %2 %3 %4").arg(int(row)).arg(ch).arg(p).arg(v);
                e.set(level(ch, p, row), v, 1); e.set(pan(ch, p, row), pick(5) / 4.0, 1); break; }
            case 3: case 4: {
                const int o = pick(8); const double v = levels[pick(5)];
                log << QString("out %1 %2").arg(o).arg(v);
                e.set({ Kind::OutputLevel, Row::Output, o }, v, 1); break; }
            case 5: { const int c = pick(ins); log << QString("mute %1").arg(c); const double v = pick(2);
                e.set({ Kind::Mute, row, c }, v, 1); break; }
            case 6: { const int c = pick(ins); log << QString("solo %1").arg(c); const double v = pick(2);
                e.set({ Kind::Solo, row, c }, v, 1); break; }
            case 7: { const Row r = Row(pick(3)); const int c = pick(ins); log << QString("link %1 %2").arg(int(r)).arg(c);
                const double v = pick(2); e.set({ Kind::Link, r, c }, v, 1); break; }
            case 8: { const bool was = e.mixer().get({ Kind::Dim }) == 1.0; log << QString("dim %1").arg(!was);
                quieterOnly = !was; e.set({ Kind::Dim }, !was, 1); break; }
            case 9: { log << "mono"; e.set({ Kind::Mono }, pick(2), 1); break; }
            case 10: { log << "speakerB"; e.set({ Kind::SpeakerB }, pick(2), 1); break; }
            case 11: case 12: { const int p = pick(4), r = pick(5); log << QString("role %1 %2").arg(p).arg(r);
                e.setRole(p, Role(r)); break; }
            case 13: { const int c = pick(ins + 1) - 1; log << QString("talkInput %1").arg(c); e.setTalkInput(c); break; }
            case 14: {
                if (talking) { log << "talk off"; e.set({ Kind::Talkback }, 0, 1); break; }
                log << "talk on, off";
                e.set({ Kind::Talkback }, 1, 1); rig.settle();
                e.set({ Kind::Talkback }, 0, 1); same = true; break; }
            case 15: { log << "talk on"; e.set({ Kind::Talkback }, 1, 1); break; }
            case 16: { const int s = pick(3); const int w = pick(3); log << QString("snap %1 %2").arg(s).arg(w);
                if (w) e.recallSnapshot(s); else e.storeSnapshot(s); break; }
            case 17: {
                if (!e.canUndo()) break;
                log << "undo, redo"; e.undo(); rig.settle(); e.redo(); same = true; break; }
            case 18: { log << "undo"; e.undo(); break; }
            case 19: {
                log << "restart";
                rig.stop();
                if (pick(2)) { log << " after a reboot"; rig.reboot(); }
                rig.start();
                same = !talking;
                if (!talking && !sameState(rig.engine->mixer(), mixBefore)) {
                    bool silent = true;
                    for (int g : before) silent &= g == 0;
                    if (!silent) return bad("restart changed the mix");
                }
                break; }
            case 20: {
                log << "rate";
                const bool first = !rig.engine->savePending() ? false
                    : !rig.json()["speeds"].toObject().contains(rig.card.speed() == Speed::Single ? "double" : "single");
                rig.card.setSpeed(rig.card.speed() == Speed::Single ? Speed::Double : Speed::Single);
                if (first && !talking) same = true;
                break; }
            case 21: {
                log << "lost, found"; rig.card.setPresent(false);
                if (pick(3) == 0) { log << " edit meanwhile"; e.set({ Kind::Dim }, 1, 1); }
                else same = true;
                rig.card.setPresent(true); break; }
            }
            rig.settle(); rig.settle();
            if (!rig.showsTheCard()) return bad("not what the card plays");
            const std::vector<int> after = rig.allGains();
            std::set<size_t> shown;
            for (const GainWrite &g : rig.engine->mixer().gains()) shown.insert(size_t(g.src * 26 + g.dst));
            for (size_t i = 0; i < after.size(); ++i) {
                if (!shown.contains(i)) continue;
                if (same && std::abs(after[i] - before[i]) > 1 )
                    return bad(QString("source %1 to %2: %3 -> %4").arg(i / 26).arg(i % 26).arg(before[i]).arg(after[i]));
                if (quieterOnly && after[i] > before[i] + 1) return bad("dim made louder");
            }
            // Nothing of talkback without Talk
            Mixer model = rig.engine->mixer();
            const Roles r = model.roles();
            if (r.main >= 0 && r.speakerB >= 0) {
                const bool b = model.get({ Kind::SpeakerB }) == 1.0;
                const int quiet = b ? r.main : r.speakerB;
                for (int side : { 0, 1 }) for (int src = 0; src < 52; ++src)
                    if (rig.card.gain(src, model.layout().outputs[size_t(2 * quiet + side)].hw) > 0 && shown.contains(size_t(src * 26 + model.layout().outputs[size_t(2 * quiet + side)].hw)))
                        return bad("the other speakers play");
            }
            (void)pairs;
        }
    }
};

QTEST_GUILESS_MAIN(TestReview)
#include "tst_review.moc"
