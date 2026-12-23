// SPDX-License-Identifier: GPL-2.0-or-later
// hdspmixer-ng: the mixer window. The mixer itself runs in hdspmixerd.
#include "app/qml_types.h"
#include "client/mixer_client.h"

#include <QCommandLineParser>
#include <QGuiApplication>
#include <QQmlApplicationEngine>

using namespace hdsp;

int main(int argc, char *argv[])
{
    QGuiApplication app(argc, argv);
    QGuiApplication::setApplicationName(QStringLiteral("hdspmixer-ng"));
    QGuiApplication::setApplicationVersion(QStringLiteral(HDSPMIXER_VERSION));
    QGuiApplication::setDesktopFileName(QStringLiteral("hdspmixer-ng"));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Mixer for RME HDSP sound cards."));
    parser.addHelpOption();
    parser.addVersionOption();
    const QCommandLineOption socketOption(
        QStringLiteral("socket"), QStringLiteral("Socket of the mixer service."),
        QStringLiteral("path"), defaultSocketPath());
    parser.addOption(socketOption);
    parser.process(app);

    MixerClient client(parser.value(socketOption));
    MixerForeign::instance = &client;
    QQmlApplicationEngine engine; // after the client, so that it goes first
    engine.loadFromModule("Hdspmixer", "Main");
    return engine.rootObjects().isEmpty() ? 1 : app.exec();
}
