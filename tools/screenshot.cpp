// SPDX-License-Identifier: GPL-2.0-or-later
// Pictures and frame times of the user interface, on a simulated card in this
// process. It never touches a real one, and opens no window unless told to with
// QT_QPA_PLATFORM. It draws with the graphics card, through OpenGL.
#include "../tests/ui_rig.h"
#include "film.h"

#include "app/look.h"
#include "app/matrix_item.h"

#include <QCommandLineParser>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QImage>
#include <QMouseEvent>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickItemGrabResult>
#include <QQuickWindow>
#include <QTimer>

#include <algorithm>
#include <cstdio>
#include <functional>
#include <mutex>

using namespace hdsp;

namespace {

void wait(int ms)
{
    QEventLoop loop;
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    loop.exec();
}

QString path(const char *row, int ch, const QString &control)
{
    return QStringLiteral("/%1/%2/%3").arg(QLatin1String(row)).arg(ch).arg(control);
}

// A mix like the one in the mockup.
void setScene(MixerClient &client)
{
    const QStringList inputs{ "Vox", "Talkback", "Gtr L", "Gtr R", "Bass", "Kick",
                              "Snare", "Hat", "OH L", "OH R", "Synth L", "Synth R" };
    const QStringList playbacks{ "DAW L", "DAW R", "Drums L", "Drums R", "Bass",
                                 "Bass FX", "Keys L", "Keys R", "Click", "Cue" };
    const QStringList outputs{ "Main L", "Main R", "Speakers B L", "Speakers B R",
                               "Phones 1 L", "Phones 1 R", "Phones 2 L", "Phones 2 R" };
    int row = 0;
    for (const QStringList &names : { inputs, playbacks, outputs }) {
        for (int ch = 0; ch < names.size(); ++ch)
            client.rename(row, ch, names[ch]);
        ++row;
    }
    struct Send {
        const char *row;
        int ch;
        double level, pan;
    };
    for (const Send &send : std::initializer_list<Send>{
             { "input", 1, .9, .5 },    { "input", 3, .5, 0 },     { "input", 4, .5, 1 },
             { "input", 5, .7, .5 },    { "input", 6, .8, .5 },    { "input", 7, .6, .55 },
             { "input", 8, .3, .35 },   { "input", 9, .4, 0 },     { "input", 10, .4, 1 },
             { "input", 11, .45, 0 },   { "input", 12, .45, 1 },   { "playback", 3, .8, 0 },
             { "playback", 4, .8, 1 },  { "playback", 5, .7, .5 }, { "playback", 7, .5, 0 },
             { "playback", 8, .5, 1 } }) {
        for (const auto &[pair, factor] : { std::pair(1, 1.0), std::pair(3, .7), std::pair(4, .35) }) {
            if (pair == 4 && send.row[0] == 'p')
                continue; // the second headphones have the instruments only
            const QString to = QStringLiteral("send/%1/").arg(pair);
            client.set(path(send.row, send.ch, to + "level"), send.level * factor);
            client.set(path(send.row, send.ch, to + "pan"), send.pan);
        }
    }
    client.set(QStringLiteral("/input/8/mute"), 1);
}

// The middle of a cell, in the window
QPointF cellAt(const MatrixItem &matrix, int row, int column)
{
    return matrix.mapToScene({ matrix.columnX(column) + matrix.cellSize().width() / 2,
                               matrix.rowY(row) + matrix.cellSize().height() / 2 });
}

void mouse(QQuickWindow &window, QEvent::Type type, QPointF at, Qt::MouseButtons buttons = Qt::NoButton)
{
    QMouseEvent event(type, at, at, type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                      buttons, Qt::NoModifier);
    QCoreApplication::sendEvent(&window, &event);
}

// Every meter gets a signal that never rests. In a film each has a highest peak of its own,
// because the number above the fader keeps that.
void driveMeters(MixerClient &client, double seconds, bool film = false)
{
    const size_t count = size_t(client.inputs()->rowCount() + client.playbacks()->rowCount()
                                + client.outputs()->rowCount());
    std::vector<float> peak(count), rms(count);
    for (size_t i = 0; i < count; ++i) {
        peak[i] = float(0.05 + 0.4 * (1 + std::sin(seconds * (5 + double(i) * 0.13) + double(i))));
        if (film)
            peak[i] *= float(0.3 + 0.7 * std::fmod(double(i) * 0.618, 1.0));
        rms[i] = 0.6f * peak[i];
    }
    client.meters()->acceptFrame(encodeMeters(peak, rms, std::vector<uint8_t>(count)));
}

double percentile(std::vector<double> values, double part)
{
    if (values.empty())
        return 0;
    std::sort(values.begin(), values.end());
    return values[size_t(part * double(values.size() - 1))];
}

void report(const char *what, const std::vector<double> &ms)
{
    std::printf("%-28s median %6.3f  p99 %6.3f  max %6.3f ms  (%zu)\n", what,
                percentile(ms, .5), percentile(ms, .99), percentile(ms, 1), ms.size());
}

// By objectName, among the visual children: list delegates are no QObject children.
QQuickItem *findItem(QQuickItem *in, const QString &name)
{
    if (in->objectName() == name)
        return in;
    for (QQuickItem *child : in->childItems())
        if (QQuickItem *found = findItem(child, name))
            return found;
    return nullptr;
}

// Measures what the window does for some seconds, while act is called every few ms.
void measure(QQuickWindow &window, int seconds, const char *what, const char *actName, int every,
             const std::function<void(double seconds)> &act)
{
    std::mutex mutex; // the drawing has its own thread
    std::vector<double> total, render, acts;
    QElapsedTimer renderTimer, frameTimer, clock;
    const auto add = [&](std::vector<double> &to, const QElapsedTimer &timer) {
        const std::scoped_lock lock(mutex);
        if (timer.isValid())
            to.push_back(double(timer.nsecsElapsed()) * 1e-6);
    };
    QObject context;
    using W = QQuickWindow;
    QObject::connect(&window, &W::beforeFrameBegin, &context, [&] { renderTimer.start(); }, Qt::DirectConnection);
    QObject::connect(&window, &W::afterFrameEnd, &context, [&] { add(render, renderTimer); }, Qt::DirectConnection);
    QObject::connect(&window, &W::frameSwapped, &context, [&] {
        add(total, frameTimer);
        frameTimer.start();
    }, Qt::DirectConnection);
    clock.start();
    QTimer timer;
    timer.setTimerType(Qt::PreciseTimer);
    QObject::connect(&timer, &QTimer::timeout, [&] {
        QElapsedTimer t;
        t.start();
        act(double(clock.nsecsElapsed()) * 1e-9);
        add(acts, t);
    });
    timer.start(every);
    wait(seconds * 1000);
    timer.stop();
    wait(50);
    std::printf("%s\n", what);
    report("  between frames", total);
    report("  drawing, sync included", render);
    report(actName, acts);
}

// The matrix with a level in every cell.
void benchMatrix(QQuickWindow &window, MixerClient &client, int seconds)
{
    auto *const view = findItem(window.contentItem(), QStringLiteral("matrix"));
    auto *const matrix = view ? view->findChild<MatrixItem *>() : nullptr;
    if (!matrix)
        qFatal("There is no matrix.");
    // Everything changes at once when a snapshot is recalled.
    const int sources = matrix->rows(), outs = matrix->columns(), inputs = matrix->inputRows();
    for (const int slot : { 0, 1 }) {
        for (int source = 0; source < sources; ++source)
            for (int out = 0; out < outs; ++out)
                client.setCell(source < inputs ? 0 : 1, source < inputs ? source : source - inputs, out,
                               (6000.0 * (slot + 1) + 40 * source + 7 * out) / 32768);
        client.storeSnapshot(slot);
    }
    while (!client.snapshots()->data(client.snapshots()->index(1), SnapshotModel::FilledRole).toBool())
        wait(20);
    wait(300);
    const int before = matrix->writtenCells();
    int fills = 0;
    // What the matrix does on the main thread before a frame; here at once, to time it.
    std::vector<double> polish;
    const auto timing = QObject::connect(&client, &MixerClient::cellsChanged, matrix, [&] {
        QElapsedTimer t;
        t.start();
        matrix->ensurePolished();
        polish.push_back(double(t.nsecsElapsed()) * 1e-6);
    });
    std::printf("%d x %d cells\n", sources, outs);
    measure(window, seconds, "Matrix, all levels new every 100 ms:", "  asking for them", 100,
            [&](double) { client.recallSnapshot(fills++ % 2); });
    QObject::disconnect(timing);
    report("  preparing the cells", polish);
    std::printf("  cells written in %d updates: %d\n", fills, matrix->writtenCells() - before);
    measure(window, seconds, "Matrix, scrolled up and down, full of levels:", "  one scroll step", 4,
            [&](double t) { view->setProperty("scrollY", view->property("maxScrollY").toDouble() * (0.5 + 0.5 * std::sin(4 * t))); });
    view->setProperty("scrollY", 0);
    wait(50);
    const QPointF at = cellAt(*matrix, 5, 5);
    mouse(window, QEvent::MouseButtonPress, at, Qt::LeftButton);
    measure(window, seconds, "Matrix, a cell dragged, full of levels:", "  one mouse move", 1, [&](double t) {
        mouse(window, QEvent::MouseMove, at + QPointF(0, 40 * std::sin(5 * t)), Qt::LeftButton);
    });
    mouse(window, QEvent::MouseButtonRelease, at);
}

// Renders for some seconds with all meters moving, and with a fader dragged too.
void bench(QQuickWindow &window, MixerClient &client, int seconds)
{
    client.setMetersWanted(false); // ours instead
    QQuickItem *const fader = findItem(window.contentItem(), QStringLiteral("fader"));
    if (!fader)
        qFatal("There is no fader.");
    for (const bool dragging : { false, true }) {
        std::mutex mutex; // the drawing has its own thread
        std::vector<double> gui, sync, render, total, drag;
        QElapsedTimer guiTimer, syncTimer, renderTimer, frameTimer;
        const auto add = [&](std::vector<double> &to, const QElapsedTimer &timer) {
            const std::scoped_lock lock(mutex);
            if (timer.isValid())
                to.push_back(double(timer.nsecsElapsed()) * 1e-6);
        };
        QObject context;
        using W = QQuickWindow;
        // From just before the meters move to the last command for the graphics card.
        QObject::connect(&window, &W::beforeFrameBegin, &context, [&] { renderTimer.start(); },
                         Qt::DirectConnection);
        QObject::connect(&window, &W::beforeSynchronizing, &context, [&] { syncTimer.start(); },
                         Qt::DirectConnection);
        QObject::connect(&window, &W::afterSynchronizing, &context, [&] { add(sync, syncTimer); },
                         Qt::DirectConnection);
        QObject::connect(&window, &W::afterFrameEnd, &context, [&] {
            add(render, renderTimer);
        }, Qt::DirectConnection);
        QObject::connect(&window, &W::frameSwapped, &context, [&] {
            add(total, frameTimer);
            frameTimer.start();
        }, Qt::DirectConnection);

        QElapsedTimer clock;
        clock.start();
        QTimer meters;
        meters.setTimerType(Qt::PreciseTimer);
        QObject::connect(&meters, &QTimer::timeout, [&] {
            QElapsedTimer t;
            t.start();
            driveMeters(client, double(clock.nsecsElapsed()) * 1e-9);
            add(gui, t);
        });
        meters.start(16);

        const QPointF at = fader->mapToScene({ fader->width() / 2, fader->height() / 2 });
        QTimer moves; // like a mouse with 1000 reports per second
        moves.setTimerType(Qt::PreciseTimer);
        QObject::connect(&moves, &QTimer::timeout, [&] {
            QElapsedTimer t;
            t.start();
            mouse(window, QEvent::MouseMove, at + QPointF(0, 40 * std::sin(double(clock.elapsed()) / 200)),
                  Qt::LeftButton);
            add(drag, t);
        });
        if (dragging) {
            mouse(window, QEvent::MouseButtonPress, at, Qt::LeftButton);
            moves.start(1);
        }
        wait(seconds * 1000);
        if (dragging)
            mouse(window, QEvent::MouseButtonRelease, at);
        wait(50);

        std::printf("%s\n", dragging ? "All meters moving, a fader dragged:" : "All meters moving:");
        report("  between frames", total);
        report("  drawing, sync included", render);
        report("  sync", sync);
        report("  taking new meter values", gui);
        if (dragging)
            report("  one mouse move", drag);
    }
}

} // namespace

int main(int argc, char *argv[])
{
    for (const auto &[name, value] : { std::pair("QT_QPA_PLATFORM", "offscreen"),
                                       std::pair("QT_QUICK_BACKEND", "rhi"),
                                       std::pair("QSG_RHI_BACKEND", "opengl") })
        if (!qEnvironmentVariableIsSet(name))
            qputenv(name, value);
    QGuiApplication app(argc, argv);
    if (QGuiApplication::platformName() != QLatin1String("offscreen"))
        std::printf("This opens a window: platform %s\n", qPrintable(QGuiApplication::platformName()));
    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addOption({ "size", "Window size.", "WxH", "1920x1080" });
    parser.addOption({ "link", "Link the main outputs and some others." });
    parser.addOption({ "mix", "Selected mix, from 1.", "n", "1" });
    parser.addOption({ "double", "Double speed: 14 channels." });
    parser.addOption({ "solo", "Solo a channel." });
    parser.addOption({ "masters-off", "Without the effect of mutes and solos." });
    parser.addOption({ "matrix", "Show the matrix instead of the mixer." });
    parser.addOption({ "madi", "A card with 64 channels of each kind." });
    parser.addOption({ "limited", "Click a cell of the matrix whose pair has not enough room." });
    parser.addOption({ "starting", "While the service is being started." });
    parser.addOption({ "failed", "After it could not be started." });
    parser.addOption({ "warning", "With the warning about the old hdspmixer." });
    parser.addOption({ "roles", "With Main, speaker B, two pairs of phones and a talkback mic." });
    parser.addOption({ "no-phones", "Without the phones of --roles." });
    parser.addOption({ "monitor", "What is on, with --roles: any of dim, mono, speakerB, talk.", "list" });
    parser.addOption({ "folded", "With the control panel folded." });
    parser.addOption({ "menu", "Right-click a strip or a snapshot, e.g. output/3 or snapshot/2.", "strip" });
    parser.addOption({ "output-menu", "Click the output of an odd strip, with --look perStripOutputs=true.", "strip" });
    parser.addOption({ "snapshots", "With some snapshots, one of them edited." });
    parser.addOption({ "ask", "Ask before a snapshot is cleared, with --snapshots.", "slot" });
    parser.addOption({ "groups", "With some groups, the first of them shown." });
    parser.addOption({ "midi", "With MIDI mappings, and: learning, learned, waiting or none.", "what" });
    parser.addOption({ "learn-menu", "Right-click a control by its name, e.g. dim.", "name" });
    parser.addOption({ "software", "As without a graphics driver." });
    parser.addOption({ "look", "Something that Look has, like meterRange=40. May be repeated.", "name=value" });
    parser.addOption({ "settings", "Show the settings page." });
    parser.addOption({ "meters", "Show the view with large meters." });
    parser.addOption({ "mini", "Show the mini window." });
    parser.addOption({ "hide", "Hide these pairs, as input/5,output/9, counting from 1.", "pairs" });
    parser.addOption({ "reveal", "Show the hidden inputs dimmed." });
    parser.addOption({ "card", "Show the card page; with analog, for a card with those levels.", "what" });
    parser.addOption({ "info", "Show the help page." });
    parser.addOption({ "osc", "With OSC: ask, on, or fail, at the end of the settings page.", "what" });
    parser.addOption({ "login", "With the question about starting at login: ask, fail, or on without it.", "what" });
    parser.addOption({ "over", "With over lights." });
    parser.addOption({ "still", "Meters that stand still, for pictures to compare." });
    parser.addOption({ "scale", "Draw the picture so many times larger. QT_SCALE_FACTOR does not work offscreen.", "n", "1" });
    parser.addOption({ "film", "Make a video by a script instead, see film.h.", "script" });
    parser.addOption({ "fold", "Fold a row, from 1. May be repeated.", "n" });
    parser.addOption({ "bench", "Measure frame times instead.", "seconds" });
    parser.addPositionalArgument("file", "Picture to write.");
    parser.process(app);

    UiRig rig;
    const QString login = parser.value("login");
    if (!login.isEmpty())
        rig.putSystemd(login == "on" ? "enabled" : "disabled",
                       login == "fail" ? "[ $2 = enable ] && echo 'Access denied' >&2 && exit 1" : "");
    const bool noService = parser.isSet("starting") || parser.isSet("failed");
    if (noService) {
        rig.putProgram(parser.isSet("failed")
                           ? "echo 'hdspmixerd: Cannot use the socket /run/user/1000/hdspmixer-ng.sock: "
                             "Permission denied' >&2; exit 1"
                           : "exec sleep 1");
        LauncherForeign::instance->start();
    } else {
        rig.setOtherMixer(parser.isSet("warning"));
        parser.isSet("madi") ? rig.startMadi() : parser.value("card") == "analog" ? rig.startAnalog() : rig.start();
    }
    if (parser.isSet("double"))
        rig.setDoubleSpeed(true);
    MixerClient &client = rig.client();
    QQmlApplicationEngine engine;
    engine.loadFromModule("Hdspmixer", "Main");
    if (engine.rootObjects().isEmpty())
        return 1;
    auto &window = *qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    auto *const look = engine.singletonInstance<Look *>("Hdspmixer", "Look");
    for (const QString &setting : parser.values("look")) {
        const QByteArray name = setting.section('=', 0, 0).toLatin1();
        if (!look->setProperty(name, setting.section('=', 1)))
            qFatal("Look has no %s.", name.constData());
    }
    const QStringList size = parser.value("size").split('x');
    window.resize(size.value(0).toInt(), size.value(1).toInt());
    while (!client.connected() && !noService)
        wait(20);
    if (parser.isSet("software"))
        window.setProperty("canDraw", false);
    setScene(client);
    client.setSelectedPair(parser.value("mix").toInt() - 1);
    if (parser.isSet("solo"))
        client.set(QStringLiteral("/input/1/solo"), 1);
    if (parser.isSet("masters-off"))
        for (const char *master : { "/master/mute", "/master/solo" })
            client.set(QString::fromLatin1(master), 0);
    if (parser.isSet("matrix"))
        window.setProperty("matrixShown", true);
    if (parser.isSet("meters"))
        window.setProperty("metersShown", true);
    for (const QString &pair : parser.value("hide").split(u',', Qt::SkipEmptyParts))
        client.setPairHidden(int(QStringList{ "input", "playback", "output" }.indexOf(pair.section(u'/', 0, 0))),
                             pair.section(u'/', 1).toInt() - 1, true);
    if (parser.isSet("reveal"))
        findItem(window.contentItem(), QStringLiteral("inputs"))->setProperty("revealed", true);
    if (parser.isSet("link"))
        for (const char *link : { "/output/1/link", "/input/3/link", "/playback/3/link" })
            client.set(QString::fromLatin1(link), 1);
    if (parser.isSet("over"))
        for (int ch : { 3, 5 })
            client.set(path("playback", ch, QStringLiteral("send/1/level")), 2);
    // The offscreen screen is small, so the panel starts folded in any case.
    findItem(window.contentItem(), QStringLiteral("panel"))->setProperty("expanded", !parser.isSet("folded"));
    if (parser.isSet("roles")) {
        const char *const roles[] = { "main", "speakerB", "phones1", "phones2" };
        for (int pair = 0; pair < (parser.isSet("no-phones") ? 2 : 4); ++pair)
            client.setRole(pair, QString::fromLatin1(roles[pair]));
        client.setTalkInput(1);
        while (client.talkInput() < 0)
            wait(10);
        for (const QString &what : parser.value("monitor").split(u',', Qt::SkipEmptyParts))
            client.set(what == QLatin1String("talk") ? QStringLiteral("/talkback/on") : "/master/" + what, 1);
    }
    if (parser.isSet("groups")) {
        for (int ch : { 5, 6, 7 })
            client.setGroupMember(QStringLiteral("fader"), 0, 0, ch, true);
        client.setGroupMember(QStringLiteral("fader"), 0, 2, 4, true);
        client.setGroupMember(QStringLiteral("fader"), 1, 1, 2, true);
        client.setGroupMember(QStringLiteral("mute"), 0, 0, 2, true);
        client.setGroupMember(QStringLiteral("solo"), 2, 0, 8, true);
        client.set(QStringLiteral("/group/fader/2"), 0);
        client.set(QStringLiteral("/group/mute/1"), 1);
        findItem(window.contentItem(), QStringLiteral("faderGroup1"))->forceActiveFocus(Qt::TabFocusReason);
    }
    if (parser.isSet("snapshots")) {
        const QStringList names{ "Tracking", "Overdubs with click and cue", "Mixdown", "",
                                 "Podcast, two people and a remote guest on the phone" };
        for (int slot = 0; slot < names.size(); ++slot) {
            client.storeSnapshot(slot);
            client.renameSnapshot(slot, names[slot]);
        }
        client.renameSnapshot(6, QStringLiteral("Live stream"));
        client.recallSnapshot(1);
        wait(200);
        client.set(QStringLiteral("/input/6/mute"), 1);
    }
    if (parser.isSet("midi")) {
        const QString what = parser.value("midi");
        const auto learn = [&](const char *path, int number, const QString &type = QStringLiteral("cc"),
                               const QVariantMap &options = {}, const QString &device = QStringLiteral("Knob box: MIDI 1")) {
            wait(100); // for the end of the last one
            client.learn(QString::fromLatin1(path));
            while (rig.learning() != QLatin1String(path))
                wait(10);
            rig.move(number, type, options, device);
        };
        const QString keys = QStringLiteral("Stage keyboard: Port 1");
        learn("/input/26/mute", 12, QStringLiteral("note"), {}, keys);
        learn("/talkback/on", 60, QStringLiteral("note"), {}, keys);
        learn("/snapshot/2/recall", 61, QStringLiteral("note"));
        learn("/master/dim", 7);
        learn("/input/5/send/1/pan", 8, QStringLiteral("cc"), { { "encoder", "offset" } });
        learn("/input/1/send/1/level", 7);
        if (what == QLatin1String("learning"))
            client.learn(QStringLiteral("/input/3/send/1/level"));
        else if (what != QLatin1String("learned"))
            while (client.midi()->learnState() != QLatin1String("learned"))
                wait(10);
        if (what == QLatin1String("waiting") || what == QLatin1String("none"))
            client.midi()->dismiss();
        if (what == QLatin1String("waiting")) {
            auto *const again = new QTimer(&window);
            QObject::connect(again, &QTimer::timeout, [&] { rig.waits(QStringLiteral("/input/1/send/1/level"), 0.4); });
            again->start(100);
        }
    }
    wait(noService ? 400 : parser.isSet("over") ? 5000 : 1500);
    if (parser.isSet("still")) {
        client.setMetersWanted(false);
        wait(200); // for the last ones from the service
        client.meters()->clearHeld();
        driveMeters(client, 1);
        wait(4500); // until all that is held has fallen
    }
    if (parser.isSet("card"))
        QMetaObject::invokeMethod(findItem(window.contentItem(), QStringLiteral("cardPage")), "show");
    // As on most desktops
    findItem(window.contentItem(), QStringLiteral("settingsPage"))->setProperty("trayFound", true);
    if (parser.isSet("settings"))
        QMetaObject::invokeMethod(findItem(window.contentItem(), QStringLiteral("settingsPage")), "show");
    if (parser.isSet("info"))
        QMetaObject::invokeMethod(findItem(window.contentItem(), QStringLiteral("helpPage")), "show");
    if (const QString osc = parser.value("osc"); !osc.isEmpty()) {
        QQuickItem *const part = findItem(window.contentItem(), QStringLiteral("oscSetting"));
        if (osc == "ask") {
            QMetaObject::invokeMethod(part, "choose");
        } else {
            client.osc()->allow(QStringLiteral("192.0.2.7"));
            client.osc()->setFeedbackPort(QStringLiteral("192.0.2.7"), 9000);
            client.osc()->listenOn(osc == "fail" ? QStringLiteral("wlan0") : QStringLiteral("eth0"),
                                   osc == "fail" ? QStringLiteral("192.0.2.0/24") : QStringLiteral("127.0.0.0/8"));
            wait(300);
            if (osc == "on")
                rig.sayOsc(QStringLiteral("127.0.0.9"));
        }
        wait(600);
        QMetaObject::invokeMethod(part, "unfolded");
        wait(300);
    }
    for (const QString &row : parser.values("fold"))
        QMetaObject::invokeMethod(findItem(window.contentItem(), QStringLiteral("mixer")), "toggleRow",
                                  Q_ARG(int, row.toInt() - 1));
    if (login == "fail")
        LoginStart::instance->answer(true);
    if (parser.isSet("settings") && parser.isSet("midi")) {
        wait(300);
        findItem(window.contentItem(), QStringLiteral("midiSettings"))->setProperty("unfolded", 5); // the pan
    }
    if (parser.isSet("mini")) {
        QMetaObject::invokeMethod(&window, "setMini", Q_ARG(bool, true));
        wait(400);
    }
    if (parser.isSet("settings") || parser.isSet("card") || parser.isSet("info") || parser.isSet("fold") || login == "fail")
        wait(400);
    if (parser.isSet("ask")) {
        QMetaObject::invokeMethod(findItem(window.contentItem(), "snapshot" + parser.value("ask")), "ask",
                                  Q_ARG(QString, QStringLiteral("clear")));
        wait(300);
    }
    const bool ofOutputs = parser.isSet("output-menu");
    if (ofOutputs || parser.isSet("menu")) {
        const QStringList at = parser.value(ofOutputs ? "output-menu" : "menu").split(u'/');
        const int channel = at.value(1).toInt() - 1;
        // The strips' buttons are called "outputs", too.
        const std::function<QQuickItem *(QQuickItem *)> findRow = [&](QQuickItem *in) -> QQuickItem * {
            if (in->objectName() == at.value(0) + 's' && in->property("expanded").isValid())
                return in;
            for (QQuickItem *child : in->childItems())
                if (QQuickItem *found = findRow(child))
                    return found;
            return nullptr;
        };
        QQuickItem *const row = findRow(window.contentItem());
        const std::function<QQuickItem *(QQuickItem *)> find = [&](QQuickItem *in) -> QQuickItem * {
            if (in->property("joined").isValid() && in->property("number") == channel / 2)
                return in;
            for (QQuickItem *child : in->childItems())
                if (QQuickItem *found = find(child))
                    return found;
            return nullptr;
        };
        const bool strip = at.value(0) != QLatin1String("snapshot");
        QQuickItem *const target = strip ? row ? find(row) : nullptr
                                         : findItem(window.contentItem(), at.value(0) + at.value(1));
        if (!target)
            qFatal("There is no such strip or snapshot.");
        QQuickItem *const outputs = ofOutputs ? findItem(target, QStringLiteral("outputs")) : nullptr;
        if (ofOutputs && !outputs)
            qFatal("That strip has no choice of output.");
        const QPointF where = outputs ? outputs->mapToScene(QPointF(10, 5))
                                      : target->mapToScene(strip ? QPointF(target->width() * (channel % 2 ? 0.75 : 0.25), 60)
                                                                 : QPointF(60, 10));
        const auto button = ofOutputs ? Qt::LeftButton : Qt::RightButton;
        for (const auto type : { QEvent::MouseButtonPress, QEvent::MouseButtonRelease }) {
            QMouseEvent event(type, where, where, button,
                              type == QEvent::MouseButtonPress ? button : Qt::NoButton, Qt::NoModifier);
            QCoreApplication::sendEvent(&window, &event);
        }
        wait(300);
    }
    if (parser.isSet("learn-menu")) {
        QQuickItem *const target = findItem(window.contentItem(), parser.value("learn-menu"));
        if (!target)
            qFatal("There is no such control.");
        const QPointF where = target->mapToScene(QPointF(10, 10));
        for (const auto type : { QEvent::MouseButtonPress, QEvent::MouseButtonRelease }) {
            QMouseEvent event(type, where, where, Qt::RightButton,
                              type == QEvent::MouseButtonPress ? Qt::RightButton : Qt::NoButton, Qt::NoModifier);
            QCoreApplication::sendEvent(&window, &event);
        }
        wait(300);
    }
    if (parser.isSet("limited")) {
        client.setCell(0, 3, 0, 1.6);
        client.setCell(0, 3, 1, 0);
        const QPointF at = cellAt(*window.findChild<MatrixItem *>(), 3, 1);
        mouse(window, QEvent::MouseMove, at);
        mouse(window, QEvent::MouseButtonPress, at, Qt::LeftButton);
        mouse(window, QEvent::MouseButtonRelease, at);
        wait(400);
    }

    const QSGRendererInterface::GraphicsApi api = window.rendererInterface()->graphicsApi();
    std::printf("%d x %d, graphics API %d, device pixel ratio %g\n", window.width(), window.height(),
                int(api), window.effectiveDevicePixelRatio());
    if (parser.isSet("bench") && parser.isSet("matrix"))
        benchMatrix(window, client, parser.value("bench").toInt());
    else if (parser.isSet("bench"))
        bench(window, client, parser.value("bench").toInt());
    if (parser.isSet("film")) {
        client.setMetersWanted(false); // ours instead
        film::Film(window, [&](double t) { driveMeters(client, t, true); }).run(parser.value("film"), parser.positionalArguments().value(0));
        return 0;
    }
    const double scale = parser.value("scale").toDouble();
    // The mini window is a window of its own.
    QQuickWindow *const mini = parser.isSet("mini") ? window.property("miniWindow").value<QQuickWindow *>() : nullptr;
    QQuickWindow &shown = mini ? *mini : window;
    for (const QString &file : parser.positionalArguments()) {
        QImage image;
        if (scale > 1) {
            const auto grab = shown.contentItem()->grabToImage((QSizeF(shown.size()) * scale).toSize());
            QEventLoop loop;
            QObject::connect(grab.data(), &QQuickItemGrabResult::ready, &loop, &QEventLoop::quit);
            loop.exec();
            image = QImage(shown.size() * scale, QImage::Format_RGB32);
            image.fill(shown.color()); // which is not in the content
            QPainter(&image).drawImage(0, 0, grab->image());
        } else {
            image = shown.grabWindow();
        }
        if (!image.save(file))
            return 1;
    }
    return 0;
}
