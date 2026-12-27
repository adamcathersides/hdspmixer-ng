// SPDX-License-Identifier: GPL-2.0-or-later
#include "cardtest/command.h"

#include "card/alsa_card.h"
#include "cardtest/alsa_tone.h"
#include "cardtest/card_test.h"
#include "cardtest/sim_loop.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QSaveFile>
#include <QSysInfo>

#include <poll.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <memory>

namespace hdsp {
namespace {

void print(const QString &text)
{
    std::printf("%s\n", qPrintable(text));
    std::fflush(stdout);
}

// Waits for a line, or for the signal to end. Only "yes" is a yes.
bool confirmed(int stopFd)
{
    pollfd fds[] = { { STDIN_FILENO, POLLIN, 0 }, { stopFd, POLLIN, 0 } };
    while (::poll(fds, 2, -1) < 0)
        if (errno != EINTR)
            return false;
    if (fds[1].revents)
        return false;
    char answer[16] = {};
    return std::fgets(answer, sizeof answer, stdin)
        && QString::fromLocal8Bit(answer).trimmed().toLower() == QLatin1String("yes");
}

QString write(const QStringList &report)
{
    const QString name = QStringLiteral("hdspmixer-ng-card-test-%1.txt")
                             .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss")));
    for (const QDir &dir : { QDir::current(), QDir::home() }) {
        QSaveFile file(dir.absoluteFilePath(name));
        if (file.open(QIODevice::WriteOnly) && file.write(report.join(u'\n').toUtf8()) >= 0
            && file.commit())
            return file.fileName();
    }
    return {};
}

} // namespace

QStringList driverStatus(const QString &dir)
{
    QStringList lines;
    // The first is of the driver, whose name differs; the others name its channels.
    for (const QString &name : QDir(dir).entryList({ QStringLiteral("hdsp*"), QStringLiteral("ports.*") },
                                                   QDir::Files, QDir::Name)) {
        QFile file(QDir(dir).filePath(name));
        if (!file.open(QIODevice::ReadOnly))
            continue;
        lines << QStringLiteral("Driver's file %1:").arg(name);
        for (const QString &line : QString::fromLocal8Bit(file.readAll()).split(u'\n'))
            if (!line.trimmed().isEmpty() && !line.contains(QLatin1String("serial"), Qt::CaseInsensitive))
                lines << QStringLiteral("  ") + line;
    }
    return lines;
}

int runCardTest(bool simulated, bool otherRates, int stopFd, const QString &version)
{
    std::unique_ptr<CardBackend> card;
    std::unique_ptr<TestTone> alsaTone;
    TestTone *tone = nullptr;
    CardTestOptions options;
    options.otherRates = otherRates;
    QStringList driver;
    if (simulated) {
        auto loop = std::make_unique<SimLoop>();
        tone = loop.get();
        card = std::move(loop);
    } else {
        QString error;
        auto alsa = AlsaCard::openFirst(&error, AlsaCard::Access::ReadWrite);
        if (!alsa) {
            print(error);
            return 1;
        }
        options.rate = alsa->sampleRate();
        driver = driverStatus(QStringLiteral("/proc/asound/card%1").arg(alsa->index()));
        alsaTone = std::make_unique<AlsaTone>(alsa->index());
        tone = alsaTone.get();
        card = std::move(alsa);
    }

    print(QStringLiteral(
        "Card test: %1\n\n"
        "  *** TURN OFF YOUR SPEAKERS AND AMPLIFIERS, AND TAKE OFF YOUR HEADPHONES ***\n\n"
        "The test changes all levels of the card, and plays a tone on every channel.\n%2"
        "Close all programs that play or record.\n\n"
        "Your levels are set back at the end. Ctrl+C ends the test early.\n")
              .arg(card->displayName(), otherRates ? QStringLiteral(
                  "It also changes the sample rate. Converters that cannot follow may make loud\n"
                  "noises. To leave the rate alone, answer no, and add --current-rate.\n") : QString()));
    std::printf("Are they off? Type yes to start: ");
    std::fflush(stdout);
    if (!confirmed(stopFd)) {
        print(QStringLiteral("\nNothing was done."));
        return 1;
    }

    options.wait = [&](int ms) {
        pollfd fd{ stopFd, POLLIN, 0 };
        return ::poll(&fd, 1, simulated ? 0 : ms) == 0;
    };
    options.progress = print;
    const CardTestResult result = testCard(*card, *tone, options);

    const QString verdict = !result.finished ? QStringLiteral("Not finished")
        : result.failed                      ? QStringLiteral("Something is wrong")
                                             : QStringLiteral("All right");
    const QString sum = QStringLiteral("%1: %2 checks passed, %3 failed. Levels set back: %4.")
                            .arg(verdict).arg(result.passed).arg(result.failed)
                            .arg(result.restored ? QStringLiteral("yes") : QStringLiteral("NO"));
    const Expansion boards = card->expansion();
    QStringList report = {
        QStringLiteral("hdspmixer-ng card test"),
        QString(),
        QStringLiteral("Card:    ") + card->displayName(),
        QStringLiteral("Boards:  inputs %1, outputs %2")
            .arg(boards.in ? QStringLiteral("yes") : QStringLiteral("no"),
                 boards.out ? QStringLiteral("yes") : QStringLiteral("no")),
        QStringLiteral("Driver:  ") + (card->driver() == CardDriver::SndHdspe
                                           ? QStringLiteral("snd-hdspe") : QStringLiteral("kernel")),
        QStringLiteral("Version: ") + version,
        QStringLiteral("System:  %1, Linux %2").arg(QSysInfo::prettyProductName(), QSysInfo::kernelVersion()),
        QString(),
        sum,
        QString(),
    };
    report << result.lines << QString()
           << QStringLiteral("Meters that were not silent, as number:dB. The tone has -40 dB, and each output")
           << QStringLiteral("gets it at another level.") << result.measurements << QString()
           << driver << QString();
    const QString file = write(report);
    print(QString());
    print(sum);
    if (file.isEmpty())
        print(QStringLiteral("The report could not be saved. Please copy the text above."));
    else
        print(QStringLiteral("Report: %1\n\nPlease send it, also if all is right:\n"
                             "https://github.com/adamcathersides/hdspmixer-ng/issues/new?template=card-test.yml").arg(file));
    return result.finished && !result.failed && result.restored ? 0 : 1;
}

} // namespace hdsp
