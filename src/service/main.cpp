// SPDX-License-Identifier: GPL-2.0-or-later
// hdspmixerd: owns the card's mixer and serves it to clients.
#include "card/alsa_card.h"
#include "card/sim_card.h"
#include "ipc/messages.h"
#include "service/engine.h"
#include "service/server.h"
#include "service/store.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QFileInfo>
#include <QSocketNotifier>

#include <sys/signalfd.h>
#include <unistd.h>

#include <csignal>
#include <cstdio>
#include <memory>

using namespace hdsp;

namespace {

constexpr int kExitFailed = 1;
constexpr int kExitInUse = 3; // the systemd unit knows this number

// Not qInfo: that may bypass stderr, depending on how Qt was built.
void log(const QString &text)
{
    std::fprintf(stderr, "hdspmixerd: %s\n", qPrintable(text));
}

// Turns SIGTERM and SIGINT into something to read. Returns -1 on failure.
int openSignals()
{
    sigset_t stopSignals;
    sigemptyset(&stopSignals);
    sigaddset(&stopSignals, SIGTERM);
    sigaddset(&stopSignals, SIGINT);
    if (sigprocmask(SIG_BLOCK, &stopSignals, nullptr) != 0)
        return -1;
    return signalfd(-1, &stopSignals, SFD_CLOEXEC | SFD_NONBLOCK);
}

} // namespace

int main(int argc, char *argv[])
{
    const int signalFd = openSignals(); // before anything can start a thread
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("hdspmixerd"));
    QCoreApplication::setApplicationVersion(QStringLiteral(HDSPMIXER_VERSION));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Mixer service for RME HDSP sound cards."));
    parser.addHelpOption();
    parser.addVersionOption();
    const QCommandLineOption cardOption(
        QStringLiteral("card"), QStringLiteral("The real card (alsa) or a simulated one (sim)."),
        QStringLiteral("alsa|sim"), QStringLiteral("alsa"));
    const QCommandLineOption socketOption(
        QStringLiteral("socket"), QStringLiteral("Socket for clients."), QStringLiteral("path"),
        defaultSocketPath());
    const QCommandLineOption configOption(
        QStringLiteral("config"), QStringLiteral("Directory for saved mixes."),
        QStringLiteral("dir"), Store::defaultDir());
    parser.addOptions({ cardOption, socketOption, configOption });
    parser.process(app);

    const auto fail = [](const QString &reason) {
        log(reason);
        return kExitFailed;
    };
    if (signalFd < 0)
        return fail(QStringLiteral("Cannot receive signals."));
    if (!parser.positionalArguments().isEmpty())
        return fail(QStringLiteral("Unexpected argument: ") + parser.positionalArguments().first());
    const QString cardKind = parser.value(cardOption);
    if (cardKind != QLatin1String("alsa") && cardKind != QLatin1String("sim"))
        return fail(QStringLiteral("Unknown card \"%1\". Use alsa or sim.").arg(cardKind));

    // Before the card: two services must never write to it.
    const QString socketPath = QFileInfo(parser.value(socketOption)).absoluteFilePath();
    QString error;
    SocketClaim claim;
    switch (claim.claim(socketPath, &error)) {
    case SocketClaim::Ok: break;
    case SocketClaim::InUse:
        log(QStringLiteral("Another service is running on %1.").arg(socketPath));
        return kExitInUse;
    case SocketClaim::Failed: return fail(error);
    }

    std::unique_ptr<CardBackend> card;
    if (cardKind == QLatin1String("sim"))
        card = std::make_unique<SimCard>();
    else
        card = AlsaCard::openFirst(&error, AlsaCard::Access::ReadWrite);
    if (!card)
        return fail(error);

    Store store(parser.value(configOption));
    Engine engine(*card, store); // saves when it goes out of scope
    Server server(engine, *card);
    if (!server.listen(socketPath, &error))
        return fail(error);
    engine.start();

    QSocketNotifier stop(signalFd, QSocketNotifier::Read);
    QObject::connect(&stop, &QSocketNotifier::activated, &app, &QCoreApplication::quit);

    log(QStringLiteral("started, %1 on %2").arg(card->displayName(), socketPath));
    const int result = app.exec();
    log(QStringLiteral("stopped"));
    return result;
}
