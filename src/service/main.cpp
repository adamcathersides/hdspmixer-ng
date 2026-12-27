// SPDX-License-Identifier: GPL-2.0-or-later
// hdspmixerd: owns the card's mixer and serves it to clients.
#include "card/alsa_card.h"
#include "card/sim_card.h"
#include "cardtest/command.h"
#include "ipc/messages.h"
#include "midi/alsa_ports.h"
#include "service/log_file.h"
#include "service/server.h"
#include "service/service.h"
#include "service/stop.h"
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
#include <optional>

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
    const QCommandLineOption simOption(
        QStringLiteral("sim"), QStringLiteral("The same as --card sim."));
    const QCommandLineOption socketOption(
        QStringLiteral("socket"),
        QStringLiteral("Socket for clients. The simulated card has another one."),
        QStringLiteral("path"));
    const QCommandLineOption configOption(
        QStringLiteral("config"),
        QStringLiteral("Directory for saved mixes. The simulated card has another one."),
        QStringLiteral("dir"));
    const QCommandLineOption stopOption(
        QStringLiteral("stop"),
        QStringLiteral("Stop the service that is running: the one for the real card, or that of "
                       "--sim or --socket."));
    const QCommandLineOption logOption(
        QStringLiteral("log"), QStringLiteral("File for messages, instead of standard error."),
        QStringLiteral("file"));
    const QCommandLineOption midiOption(
        QStringLiteral("midi"),
        QStringLiteral("MIDI devices of this system (alsa) or none (off). None is the default for "
                       "the simulated card."),
        QStringLiteral("alsa|off"));
    const QCommandLineOption testOption(
        QStringLiteral("test-card"),
        QStringLiteral("Test the card and write a report. Changes the levels for a moment and "
                       "plays quiet tones. Asks first."));
    const QCommandLineOption rateOption(
        QStringLiteral("current-rate"),
        QStringLiteral("With --test-card: test only the sample rate that the card has now."));
    parser.addOptions({ cardOption, simOption, socketOption, configOption, logOption, midiOption,
                        stopOption, testOption, rateOption });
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
    if (parser.isSet(simOption) && parser.isSet(cardOption) && cardKind != QLatin1String("sim"))
        return fail(QStringLiteral("Either --sim or --card %1.").arg(cardKind));
    const bool simulated = parser.isSet(simOption) || cardKind == QLatin1String("sim");
    const QString midiKind = parser.isSet(midiOption) ? parser.value(midiOption)
        : simulated ? QStringLiteral("off") : QStringLiteral("alsa");
    if (midiKind != QLatin1String("alsa") && midiKind != QLatin1String("off"))
        return fail(QStringLiteral("Unknown MIDI \"%1\". Use alsa or off.").arg(midiKind));
    const QString socketPath = parser.isSet(socketOption)
        ? QFileInfo(parser.value(socketOption)).absoluteFilePath()
        : defaultSocketPath(simulated);
    QString error;
    if (parser.isSet(stopOption)) {
        const bool stopped = stopService(socketPath, &error);
        log(error);
        return stopped ? 0 : kExitFailed;
    }

    // Before the card: two services must never write to it.
    SocketClaim claim;
    switch (claim.claim(socketPath, &error)) {
    case SocketClaim::Ok: break;
    case SocketClaim::InUse:
        log(QStringLiteral("Another service is running on %1.").arg(socketPath));
        if (parser.isSet(testOption))
            log(QStringLiteral("Close the mixer window and stop it with --stop, then test the card."));
        return kExitInUse;
    case SocketClaim::Failed: return fail(error);
    }

    if (parser.isSet(testOption)) {
        if (!simulated && stockMixerRunning())
            return fail(QStringLiteral("The old hdspmixer is running. Close it first."));
        // A closed terminal must not end it halfway.
        std::signal(SIGHUP, SIG_IGN);
        std::signal(SIGPIPE, SIG_IGN);
        return runCardTest(simulated, !parser.isSet(rateOption), signalFd, QCoreApplication::applicationVersion());
    }

    // After the claim, because only one service may replace the file.
    std::optional<LogFile> logFile;
    if (const QString path = parser.value(logOption); !path.isEmpty()) {
        logFile.emplace(path);
        if (!logFile->open())
            log(QStringLiteral("Cannot write the log %1.").arg(path));
    }

    const QString configDir =
        parser.isSet(configOption) ? parser.value(configOption) : Store::defaultDir(simulated);
    std::unique_ptr<MidiPorts> midi;
    if (midiKind == QLatin1String("alsa"))
        midi = std::make_unique<AlsaPorts>(QStringLiteral("hdspmixer-ng"));
    Service service(
        [simulated](QString *reason) -> std::unique_ptr<CardBackend> {
            if (simulated)
                return std::make_unique<SimCard>();
            return AlsaCard::openFirst(reason, AlsaCard::Access::ReadWrite);
        },
        configDir,
        // Another mixer has nothing to do with a card that does not exist.
        simulated ? [] { return false; } : [] { return stockMixerRunning(); },
        2000, std::move(midi));
    if (!service.listen(socketPath, &error))
        return fail(error);

    QSocketNotifier stop(signalFd, QSocketNotifier::Read);
    QObject::connect(&stop, &QSocketNotifier::activated, &app, &QCoreApplication::quit);
    QObject::connect(&service, &Service::cardOpened, &app,
                     [](const QString &name) { log(QStringLiteral("using %1").arg(name)); });
    QObject::connect(&service, &Service::noCard, &app, [](const QString &reason) {
        log(QStringLiteral("waiting for a card: %1").arg(reason));
    });

    log(QStringLiteral("started on %1").arg(socketPath));
    service.start();
    const int result = app.exec();
    if (!service.savePending())
        log(QStringLiteral("The mix could not be saved in %1.").arg(configDir));
    log(QStringLiteral("stopped"));
    return result;
}
