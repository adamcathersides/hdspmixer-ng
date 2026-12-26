// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/service_launcher.h"

#include "client/mixer_client.h"
#include "ipc/messages.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QStandardPaths>

#include <unistd.h>

#include <algorithm>
#include <utility>

namespace hdsp {
namespace {

constexpr int kPollMs = 50;
constexpr int kCommandMs = 3000;
constexpr int kInUseMs = 500;
constexpr int kExitInUse = 3; // see service/main.cpp
constexpr QLatin1String kProgram("hdspmixerd");

QString stateDir()
{
    // The specification says to ignore a relative path.
    const QString dir = qEnvironmentVariable("XDG_STATE_HOME");
    return (QDir::isAbsolutePath(dir) ? dir : QDir::homePath() + QLatin1String("/.local/state"))
        + QLatin1String("/hdspmixer-ng");
}

bool isProgram(const QString &path)
{
    const QFileInfo file(path);
    return file.isFile() && file.isExecutable();
}

// For a shell, if it needs that.
QString quoted(const QString &path)
{
    static const QRegularExpression plain(QStringLiteral("^[\\w@%+=:,./-]+$"));
    if (plain.match(path).hasMatch())
        return path;
    return u'\'' + QString(path).replace(u'\'', QLatin1String("'\\''")) + u'\'';
}

QString lastLine(const QString &text)
{
    QString line = text.trimmed().section(u'\n', -1).trimmed();
    const QString prefix = kProgram + QLatin1String(": ");
    if (line.startsWith(prefix))
        line.remove(0, prefix.size());
    return line;
}

} // namespace

ServicePlaces servicePlaces(bool simulated)
{
    const QString suffix = simulated ? QStringLiteral("-sim") : QString();
    return { defaultSocketPath(simulated),
             QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
                 + QLatin1String("/hdspmixer-ng") + suffix,
             stateDir() + u'/' + kProgram + suffix + QLatin1String(".log") };
}

AppImage ownAppImage(const QString &appDir, const QString &contents, const QString &file)
{
    const QString inside = QDir(appDir).canonicalPath();
    const QString outside = contents.isEmpty() ? QString() : QDir(contents).canonicalPath();
    if (outside.isEmpty() || !inside.startsWith(outside + u'/') || !QDir::isAbsolutePath(file) || !isProgram(file))
        return {};
    // This name is given by the AppImage's own runtime.
    return { file, QFileInfo(outside).fileName().startsWith(QLatin1String("appimage_extracted_")) };
}

LaunchPlan launchPlan(bool simulated, const QString &appDir, const QString &socket, const AppImage &appImage)
{
    const ServicePlaces places = servicePlaces(simulated);
    const bool usualSocket = socket.isEmpty() || socket == places.socket;
    const QString beside = appDir + u'/' + kProgram;
    const QString installed = QStandardPaths::findExecutable(kProgram);
    LaunchPlan plan;
    const bool inAppImage = !appImage.file.isEmpty();
    if (inAppImage)
        plan.stopCommand = quoted(appImage.file)
            + (appImage.unpacked ? QLatin1String(" --appimage-extract-and-run") : QLatin1String())
            + QLatin1String(" --service");
    else
        plan.stopCommand = isProgram(beside) && beside != installed ? quoted(beside) : QString(kProgram);
    plan.stopCommand += QLatin1String(" --stop");
    if (!usualSocket)
        plan.stopCommand += QLatin1String(" --socket ") + quoted(socket);
    else if (simulated)
        plan.stopCommand += QLatin1String(" --sim");
    if (!simulated && !usualSocket)
        return plan;
    const bool inBuildDir = isProgram(beside) && QFile::exists(appDir + QLatin1String("/CMakeCache.txt"));
    // The unit runs the service for the real card.
    if (!simulated && !inBuildDir && !inAppImage)
        plan.unit = kProgram + QLatin1String(".service");
    if (inAppImage) {
        plan.programs = { appImage.file };
        // Its runtime always unpacks to the same directory, and may remove that when the
        // first process ends. So the service gets another place for it.
        if (appImage.unpacked)
            plan.environment = { QStringLiteral("APPIMAGE_EXTRACT_AND_RUN=1"),
                                 QLatin1String("TMPDIR=")
                                     + QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation)
                                     + QLatin1String("/hdspmixer-ng") };
    } else {
        plan.programs = { beside };
        if (!installed.isEmpty())
            plan.programs.append(installed);
    }
    plan.arguments = { QStringLiteral("--card"), simulated ? QStringLiteral("sim") : QStringLiteral("alsa"),
                       QStringLiteral("--socket"), usualSocket ? places.socket : socket,
                       QStringLiteral("--config"), places.configDir };
    if (inAppImage)
        plan.arguments.prepend(QStringLiteral("--service"));
    plan.logFile = places.logFile;
    return plan;
}

ServiceLauncher::ServiceLauncher(MixerClient &client, LaunchPlan plan)
    : ServiceLauncher(client, std::move(plan), Timing())
{
}

ServiceLauncher::ServiceLauncher(MixerClient &client, LaunchPlan plan, Timing timing)
    : client_(client), plan_(std::move(plan)), graceMs_(timing.graceMs)
{
    graceTimer_.setSingleShot(true);
    connect(&graceTimer_, &QTimer::timeout, this, &ServiceLauncher::launch);
    answerTimer_.setSingleShot(true);
    answerTimer_.setInterval(timing.answerMs);
    connect(&answerTimer_, &QTimer::timeout, this, &ServiceLauncher::onNoAnswer);
    pollTimer_.setInterval(kPollMs);
    connect(&pollTimer_, &QTimer::timeout, this, [this] {
        if (!client_.reached())
            client_.tryNow();
    });
    connect(&client_, &MixerClient::connectedChanged, this, &ServiceLauncher::onClientChanged);
    connect(&client_, &MixerClient::lastErrorChanged, this, &ServiceLauncher::onClientChanged);
}

void ServiceLauncher::start()
{
    if (starting_ || !canStart() || client_.connected())
        return;
    starting_ = true;
    usedUnit_ = false;
    logStart_ = 0;
    ++attempt_;
    problem_.clear();
    graceTimer_.start(graceMs_);
    pollTimer_.start();
    answerTimer_.start();
    emit changed();
    client_.tryNow(); // what it reached last may have gone since
}

void ServiceLauncher::launch()
{
    if (client_.reached())
        return; // there is one, and it only needs time
    if (plan_.unit.isEmpty())
        launchProgram();
    else
        launchUnit();
}

void ServiceLauncher::launchUnit()
{
    const QString user = QStringLiteral("--user");
    run(plan_.systemctl,
        { user, QStringLiteral("show"), QStringLiteral("--property=LoadState"),
          QStringLiteral("--value"), plan_.unit },
        [this, user](bool ok, const QString &state, const QString &) {
            // Also without systemd, or if the user has masked the unit
            if (!ok || state != QLatin1String("loaded")) {
                launchProgram();
                return;
            }
            usedUnit_ = true;
            run(plan_.systemctl, { user, QStringLiteral("start"), plan_.unit },
                [this](bool started, const QString &, const QString &error) {
                    if (!started)
                        finish(withLastWords(tr("systemd was unable to start the service."), lastLine(error)));
                });
        });
}

void ServiceLauncher::launchProgram()
{
    const auto program = std::find_if(plan_.programs.begin(), plan_.programs.end(), isProgram);
    if (program == plan_.programs.end()) {
        if (plan_.arguments.value(0) == QLatin1String("--service")) {
            finish(tr("%1 was not found. It is needed to start the service. Put the AppImage back, or "
                      "close this window and open the AppImage in its new place.").arg(plan_.programs.value(0)));
            return;
        }
        finish(tr("The program hdspmixerd was not found. It is part of hdspmixer-ng and "
                  "must be in the same directory. Reinstall hdspmixer-ng, or build all targets."));
        return;
    }

    // Not a child of this and never deleted while it runs, because that would end
    // the service. It is to outlive the window.
    auto *const service = new QProcess;
    connect(service, &QProcess::finished, service, &QObject::deleteLater);
    connect(service, &QProcess::finished, this,
            [this, attempt = attempt_](int exitCode, QProcess::ExitStatus status) {
                if (attempt == attempt_)
                    onProgramEnded(exitCode, status);
            });
    connect(service, &QProcess::errorOccurred, this,
            [this, service, attempt = attempt_](QProcess::ProcessError error) {
                if (error != QProcess::FailedToStart)
                    return;
                if (attempt == attempt_)
                    finish(tr("%1 cannot be run: %2").arg(service->program(), service->errorString()));
                service->deleteLater();
            });

    QStringList arguments = plan_.arguments;
    QDir().mkpath(QFileInfo(plan_.logFile).path());
    constexpr QFile::Permissions onlyUs = QFile::ReadOwner | QFile::WriteOwner;
    if (QFile log(plan_.logFile); log.open(QIODevice::WriteOnly | QIODevice::Append, onlyUs)) {
        log.setPermissions(onlyUs); // it may be there already
        logStart_ = log.size();
        // From the first moment on. After that, the service sees to its size.
        service->setStandardOutputFile(plan_.logFile, QIODevice::Append);
        service->setStandardErrorFile(plan_.logFile, QIODevice::Append);
        arguments << QStringLiteral("--log") << plan_.logFile;
    } else {
        service->setStandardOutputFile(QProcess::nullDevice());
        service->setStandardErrorFile(QProcess::nullDevice());
    }
    service->setStandardInputFile(QProcess::nullDevice());
    if (!plan_.environment.isEmpty()) {
        QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
        for (const QString &entry : plan_.environment) {
            const QString name = entry.section(u'=', 0, 0), value = entry.section(u'=', 1);
            environment.insert(name, value);
            if (name == QLatin1String("TMPDIR"))
                QDir().mkpath(value);
        }
        service->setProcessEnvironment(environment);
    }
    service->setWorkingDirectory(QStringLiteral("/"));
    // Nothing that ends the terminal or this program may reach it.
    service->setUnixProcessParameters(QProcess::UnixProcessFlag::ResetSignalHandlers
                                      | QProcess::UnixProcessFlag::CloseFileDescriptors);
    service->setChildProcessModifier([] { ::setsid(); });
    service->start(*program, arguments);
}

void ServiceLauncher::onProgramEnded(int exitCode, QProcess::ExitStatus status)
{
    if (!starting_)
        return;
    // Somebody else has just started one, which will answer. Or one is about to
    // end, and then it is our turn after all.
    if (status == QProcess::NormalExit && exitCode == kExitInUse) {
        graceTimer_.start(kInUseMs);
        return;
    }
    finish(withLastWords(tr("The service stopped immediately."), lastWords()));
}

void ServiceLauncher::onNoAnswer()
{
    if (client_.reached()) {
        finish(tr("A mixer service is running but does not respond. Stop it with “%1” in a "
                  "terminal, then retry.").arg(plan_.stopCommand));
        return;
    }
    const QString problem = tr("The service does not respond.");
    if (!usedUnit_) {
        finish(withLastWords(problem, lastWords()));
        return;
    }
    run(plan_.journalctl,
        { QStringLiteral("--user"), QStringLiteral("--unit=") + plan_.unit,
          QStringLiteral("--identifier=") + kProgram, QStringLiteral("--since=-15s"),
          QStringLiteral("--lines=1"), QStringLiteral("--output=cat"), QStringLiteral("--quiet") },
        [this, problem](bool, const QString &output, const QString &) {
            finish(withLastWords(problem, lastLine(output)));
        });
}

void ServiceLauncher::onClientChanged()
{
    // An error now is from a service that is there but cannot be used.
    if (client_.connected() || (starting_ && !client_.lastError().isEmpty()))
        finish({});
}

void ServiceLauncher::finish(const QString &problem)
{
    if (!starting_ && problem_ == problem)
        return;
    starting_ = false;
    problem_ = problem;
    for (QTimer *timer : { &graceTimer_, &pollTimer_, &answerTimer_ })
        timer->stop();
    emit changed();
}

void ServiceLauncher::run(const QString &program, const QStringList &arguments, Done done)
{
    auto *const process = new QProcess(this);
    const auto end = [this, process, done, attempt = attempt_](bool ok) {
        process->deleteLater();
        if (starting_ && attempt == attempt_)
            done(ok, QString::fromLocal8Bit(process->readAllStandardOutput()).trimmed(),
                 QString::fromLocal8Bit(process->readAllStandardError()).trimmed());
    };
    connect(process, &QProcess::finished, this, [end](int exitCode, QProcess::ExitStatus status) {
        end(status == QProcess::NormalExit && exitCode == 0);
    });
    connect(process, &QProcess::errorOccurred, this, [end](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            end(false);
    });
    QTimer::singleShot(kCommandMs, process, &QProcess::kill);
    process->start(program, arguments, QIODevice::ReadOnly);
}

QString ServiceLauncher::lastWords() const
{
    QFile log(plan_.logFile);
    if (!log.open(QIODevice::ReadOnly))
        return {};
    // If the file is smaller now, it is a new one.
    if (log.size() >= logStart_)
        log.seek(std::max(logStart_, log.size() - 4096));
    return lastLine(QString::fromUtf8(log.readAll()));
}

QString ServiceLauncher::withLastWords(const QString &problem, const QString &words) const
{
    QStringList parts{ problem };
    if (!words.isEmpty())
        parts.append(tr("Last message: “%1”").arg(words));
    parts.append(usedUnit_ ? tr("If the problem persists, run “journalctl --user -u hdspmixerd” in a terminal "
                                "for details.")
                           : tr("If the problem persists, refer to the log: %1").arg(QDir::toNativeSeparators(plan_.logFile)));
    return parts.join(u'\n');
}

} // namespace hdsp
