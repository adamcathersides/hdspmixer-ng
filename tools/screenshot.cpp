// SPDX-License-Identifier: GPL-2.0-or-later
// Pictures and frame times of the user interface, on a simulated card in this
// process. It never touches a real one, and opens no window unless told to with
// QT_QPA_PLATFORM. It draws with the graphics card, through OpenGL.
#include "../tests/ui_rig.h"

#include <QCommandLineParser>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QImage>
#include <QMouseEvent>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTimer>

#include <algorithm>
#include <cstdio>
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
        for (const auto &[pair, factor] : { std::pair(1, 1.0), std::pair(3, .7) }) {
            const QString to = QStringLiteral("send/%1/").arg(pair);
            client.set(path(send.row, send.ch, to + "level"), send.level * factor);
            client.set(path(send.row, send.ch, to + "pan"), send.pan);
        }
    }
    client.set(QStringLiteral("/input/8/mute"), 1);
}

// Every meter gets a signal that never rests.
void driveMeters(MeterStore &store, double seconds)
{
    std::vector<float> peak(78), rms(78);
    for (int i = 0; i < 78; ++i) {
        peak[i] = float(0.05 + 0.4 * (1 + std::sin(seconds * (5 + i * 0.13) + i)));
        rms[i] = 0.6f * peak[i];
    }
    store.acceptFrame(encodeMeters(peak, rms, std::vector<uint8_t>(78)));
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
            driveMeters(*client.meters(), double(clock.nsecsElapsed()) * 1e-9);
            add(gui, t);
        });
        meters.start(16);

        const QPointF at = fader->mapToScene({ fader->width() / 2, fader->height() / 2 });
        const auto mouse = [&](QEvent::Type type, double dy, Qt::MouseButtons buttons) {
            QMouseEvent event(type, at + QPointF(0, dy), at + QPointF(0, dy),
                              type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton, buttons,
                              Qt::NoModifier);
            QCoreApplication::sendEvent(&window, &event);
        };
        QTimer moves; // like a mouse with 1000 reports per second
        moves.setTimerType(Qt::PreciseTimer);
        QObject::connect(&moves, &QTimer::timeout, [&] {
            QElapsedTimer t;
            t.start();
            mouse(QEvent::MouseMove, 40 * std::sin(double(clock.elapsed()) / 200), Qt::LeftButton);
            add(drag, t);
        });
        if (dragging) {
            mouse(QEvent::MouseButtonPress, 0, Qt::LeftButton);
            moves.start(1);
        }
        wait(seconds * 1000);
        if (dragging)
            mouse(QEvent::MouseButtonRelease, 0, Qt::NoButton);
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
    parser.addOption({ "bench", "Measure frame times instead.", "seconds" });
    parser.addPositionalArgument("file", "Picture to write.");
    parser.process(app);

    UiRig rig;
    rig.start();
    if (parser.isSet("double"))
        rig.setDoubleSpeed(true);
    MixerClient &client = rig.client();
    QQmlApplicationEngine engine;
    engine.loadFromModule("Hdspmixer", "Main");
    if (engine.rootObjects().isEmpty())
        return 1;
    auto &window = *qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    const QStringList size = parser.value("size").split('x');
    window.resize(size.value(0).toInt(), size.value(1).toInt());
    while (!client.connected())
        wait(20);
    setScene(client);
    client.setSelectedPair(parser.value("mix").toInt() - 1);
    if (parser.isSet("solo"))
        client.set(QStringLiteral("/input/1/solo"), 1);
    if (parser.isSet("link"))
        for (const char *link : { "/output/1/link", "/input/3/link", "/playback/3/link" })
            client.set(QString::fromLatin1(link), 1);
    wait(1500);

    const QSGRendererInterface::GraphicsApi api = window.rendererInterface()->graphicsApi();
    std::printf("%d x %d, graphics API %d, device pixel ratio %g\n", window.width(), window.height(),
                int(api), window.effectiveDevicePixelRatio());
    if (parser.isSet("bench"))
        bench(window, client, parser.value("bench").toInt());
    for (const QString &file : parser.positionalArguments())
        if (!window.grabWindow().save(file))
            return 1;
    return 0;
}
