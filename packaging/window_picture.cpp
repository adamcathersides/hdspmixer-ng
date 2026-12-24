// SPDX-License-Identifier: GPL-2.0-or-later
// For the check of a package, never installed. Preloaded into hdspmixer-ng, it
// waits until the window shows a card, saves a picture of it and ends the program.
#include <QCoreApplication>
#include <QGuiApplication>
#include <QImage>
#include <QQuickWindow>
#include <QTimer>

#include <cstdio>

namespace {

constexpr int kEveryMs = 100;
constexpr int kTries = 200;

void end(const char *problem)
{
    if (problem)
        std::fprintf(stderr, "window_picture: %s\n", problem);
    QCoreApplication::exit(problem ? 1 : 0);
}

void look(int triesLeft)
{
    QQuickWindow *window = nullptr;
    for (QWindow *candidate : QGuiApplication::topLevelWindows())
        if (candidate->property("ready").toBool()) // see Main.qml
            window = qobject_cast<QQuickWindow *>(candidate);
    if (!window) {
        if (triesLeft == 0)
            end("no window with a card");
        else
            QTimer::singleShot(kEveryMs, qApp, [=] { look(triesLeft - 1); });
        return;
    }
    // A moment for what still moves
    QTimer::singleShot(1000, window, [window] {
        const bool saved = window->grabWindow().save(qEnvironmentVariable("WINDOW_PICTURE"));
        end(saved ? nullptr : "the picture could not be saved");
    });
}

void start()
{
    qunsetenv("LD_PRELOAD"); // not for the service, which the window starts
    look(kTries);
}

} // namespace

Q_COREAPP_STARTUP_FUNCTION(start)
