// SPDX-License-Identifier: GPL-2.0-or-later
// hdspmixer-ng: the mixer window. The mixer itself runs in hdspmixerd, which this
// starts if it does not run yet.
#include "app/background.h"
#include "app/login_start.h"
#include "app/look.h"
#include "app/qml_types.h"
#include "app/service_launcher.h"
#include "app/tray.h"
#include "app/window_memory.h"
#include "client/mixer_client.h"

#include <QCommandLineParser>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>

#include <unistd.h>

using namespace hdsp;

int main(int argc, char *argv[])
{
    const QByteArray token = qgetenv("XDG_ACTIVATION_TOKEN"); // before Qt uses it up
    QGuiApplication app(argc, argv);
    QGuiApplication::setApplicationName(QStringLiteral("hdspmixer-ng"));
    QGuiApplication::setApplicationVersion(QStringLiteral(HDSPMIXER_VERSION));
    QGuiApplication::setDesktopFileName(QStringLiteral("hdspmixer-ng"));
    // Installed somewhere that icon themes do not know of, such as in an AppImage
    QIcon::setThemeSearchPaths(QIcon::themeSearchPaths()
                               << QCoreApplication::applicationDirPath() + QLatin1String("/../share/icons"));
    // No dash: KDE would cut the name there, and icon themes have one for the old hdspmixer.
    QGuiApplication::setWindowIcon(QIcon::fromTheme(QStringLiteral("hdspmixerng")));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Mixer for RME HDSP sound cards."));
    parser.addHelpOption();
    parser.addVersionOption();
    const QCommandLineOption simOption(
        QStringLiteral("sim"),
        QStringLiteral("Try it with a simulated card. Leaves the real one alone."));
    const QCommandLineOption socketOption(
        QStringLiteral("socket"),
        QStringLiteral("Another socket of the mixer service. Without --sim, that service must "
                       "be running already."),
        QStringLiteral("path"));
    parser.addOptions({ simOption, socketOption });
    parser.process(app);

    const bool simulated = parser.isSet(simOption);
    const ServicePlaces places = servicePlaces(simulated);
    QString socket = parser.value(socketOption);
    if (!socket.isEmpty())
        socket = QFileInfo(socket).absoluteFilePath(); // the service has another directory

    if (socket.isEmpty())
        socket = places.socket;
    // One in the system tray comes back instead of a second.
    const QString windowSocket = socket + QLatin1String(".window");
    if (Background::call(windowSocket, token))
        return 0;

    MixerClient client(socket);
    const QString appDir = QCoreApplication::applicationDirPath();
    const AppImage appImage =
        ownAppImage(appDir, qEnvironmentVariable("APPDIR"), qEnvironmentVariable("APPIMAGE"));
    const LaunchPlan plan = launchPlan(simulated, appDir, socket, appImage);
    client.setStopCommand(plan.stopCommand);
    ServiceLauncher launcher(client, plan);
    WindowMemory memory(places.configDir + QLatin1String("/window.ini"));
    Look look(places.configDir + QLatin1String("/window.ini"));
    Look::instance = &look;
    LoginStart loginStart(loginStartProgram(simulated, socket, ::geteuid() == 0, !appImage.file.isEmpty()),
                          places.configDir + QLatin1String("/window.ini"));
    LoginStart::instance = &loginStart;
    MixerForeign::instance = &client;
    LauncherForeign::instance = &launcher;
    launcher.start();
    Background background(windowSocket);
    Tray tray(QDBusConnection::sessionBus());

    QQmlApplicationEngine engine; // after what it uses, so that it goes first
    engine.setInitialProperties({ { QStringLiteral("memory"), QVariant::fromValue(&memory) },
                                  { QStringLiteral("background"), QVariant::fromValue(&background) },
                                  { QStringLiteral("tray"), QVariant::fromValue(&tray) } });
    engine.loadFromModule("Hdspmixer", "Main");
    return engine.rootObjects().isEmpty() ? 1 : app.exec();
}
