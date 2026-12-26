// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/login_start.h"

#include "app/service_launcher.h"

#include <QGuiApplication>
#include <QQuickWindow>
#include <QTimer>

#include <utility>

namespace hdsp {
namespace {

const QString kUnit = QStringLiteral("hdspmixerd.service");
const QString kAnswer = QStringLiteral("startAtLogin");

// Linked is a unit file from elsewhere that systemd was told of. What is enabled
// until the next start of the computer only is as good as not.
bool canChange(const QString &state)
{
    static const QStringList states{ "enabled", "enabled-runtime", "linked", "linked-runtime", "disabled" };
    return states.contains(state);
}
bool isOn(const QString &state)
{
    return state == QLatin1String("enabled");
}

} // namespace

QString loginStartProgram(bool simulated, const QString &socket, bool root, bool inAppImage)
{
    const bool usualSocket = socket.isEmpty() || socket == servicePlaces(false).socket;
    return simulated || root || inAppImage || !usualSocket ? QString() : QStringLiteral("systemctl");
}

LoginStart::LoginStart(const QString &program, const QString &file)
    : LoginStart(program, file, Timing())
{
}

LoginStart::LoginStart(const QString &program, const QString &file, Timing timing)
    : program_(program), timing_(timing)
{
    if (!file.isEmpty())
        settings_.emplace(file, QSettings::IniFormat);
}

LoginStart::~LoginStart()
{
    for (QProcess *const process : findChildren<QProcess *>()) {
        process->disconnect(this);
        if (process == process_ && changing_)
            process->waitForFinished(timing_.quitMs);
        if (process->state() != QProcess::NotRunning) {
            process->kill();
            process->waitForFinished(timing_.quitMs);
        }
    }
    if (instance == this)
        instance = nullptr;
}

LoginStart *LoginStart::create(QQmlEngine *, QJSEngine *)
{
    if (!instance)
        return new LoginStart({}, {}); // the engine deletes it
    QJSEngine::setObjectOwnership(instance, QJSEngine::CppOwnership);
    return instance;
}

void LoginStart::refresh()
{
    if (program_.isEmpty() || changing_) // a change reads it afterwards
        return;
    stopReading();
    read([this](const QString &state) {
        state_ = state;
        available_ = canChange(state);
        on_ = isOn(state);
        asking_ = available_ && !on_ && (asking_ || !answered());
        problem_.clear();
        emit changed();
    });
}

void LoginStart::setOn(bool on)
{
    if (!available_)
        return;
    remember(on);
    asking_ = false;
    change(on);
}

void LoginStart::answer(bool yes)
{
    if (!available_ || !asking_)
        return;
    remember(yes);
    asking_ = yes; // until it is done
    change(yes);
}

bool LoginStart::inHand(QObject *window) const
{
    const auto *const quickWindow = qobject_cast<QQuickWindow *>(window);
    return QGuiApplication::mouseButtons() != Qt::NoButton
        || (quickWindow && quickWindow->mouseGrabberItem()); // also for a finger
}

void LoginStart::change(bool on)
{
    on_ = on;
    problem_.clear();
    // To disable a linked unit would remove it altogether.
    const bool nothingToDo = !on && state_.startsWith(QLatin1String("linked"));
    if (changing_ || nothingToDo) { // what is being done looks at on_ afterwards
        emit changed();
        return;
    }
    stopReading();
    changing_ = true;
    emit changed();
    // Without --now: the service that runs is not touched.
    run({ QStringLiteral("--user"), on ? QStringLiteral("enable") : QStringLiteral("disable"), kUnit },
        timing_.changeMs, [this, on](const Result &result) {
            read([this, on, result](const QString &state) { settle(on, result, state); });
        });
}

void LoginStart::settle(bool wanted, const Result &result, const QString &state)
{
    changing_ = false;
    // If systemd has gone, the user still needs to read why it failed.
    if (canChange(state) || result.ok)
        state_ = state;
    available_ = canChange(state_);
    if (available_ && on_ != wanted) { // another change of mind
        change(on_);
        return;
    }
    on_ = isOn(state_);
    if (on_ == wanted || !available_)
        asking_ = false;
    else if (!result.ok)
        problem_ = (wanted ? tr("Unable to enable start at login: %1")
                           : tr("Unable to disable start at login: %1")).arg(result.error);
    else
        problem_ = wanted ? tr("Unable to enable start at login: systemd reports “%1”.").arg(state_)
                          : tr("Start at login is still enabled. It may be enabled for all users of this "
                               "computer, which only an administrator can change.");
    emit changed();
}

void LoginStart::read(std::function<void(const QString &)> done)
{
    const QString user = QStringLiteral("--user");
    // Only a running manager answers this. The other one may just look at files.
    run({ user, QStringLiteral("show"), QStringLiteral("--property=LoadState"), QStringLiteral("--value"), kUnit },
        timing_.readMs, [this, user, done](const Result &unit) {
            if (!unit.ok || unit.output != QLatin1String("loaded")) {
                done({});
                return;
            }
            // Fails for all that is not enabled, too.
            run({ user, QStringLiteral("is-enabled"), kUnit }, timing_.readMs,
                [done](const Result &state) { done(state.output); });
        });
}

void LoginStart::run(const QStringList &arguments, int limitMs, Done done)
{
    auto *const process = new QProcess(this);
    process_ = process;
    connect(process, &QProcess::finished, process, &QObject::deleteLater);
    const auto end = [this, process, done](Result result) {
        if (process_ == process)
            process_ = nullptr;
        done(result);
    };
    connect(process, &QProcess::finished, this, [process, end](int exitCode, QProcess::ExitStatus status) {
        const QString error = QString::fromLocal8Bit(process->readAllStandardError()).trimmed().section(u'\n', -1);
        const bool ended = status == QProcess::NormalExit;
        end({ .ok = ended && exitCode == 0,
              .output = QString::fromLocal8Bit(process->readAllStandardOutput()).section(u'\n', 0, 0).trimmed(),
              .error = !ended ? tr("systemd did not respond.") : error.isEmpty() ? tr("systemctl reported no reason.") : error });
    });
    connect(process, &QProcess::errorOccurred, this, [process, end](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart)
            return;
        process->deleteLater();
        end({ .ok = false, .output = {}, .error = process->errorString() });
    });
    QTimer::singleShot(limitMs, process, &QProcess::kill);
    process->setStandardInputFile(QProcess::nullDevice());
    process->start(program_, arguments, QIODevice::ReadOnly);
}

void LoginStart::stopReading()
{
    if (!process_)
        return;
    process_->disconnect(this);
    process_->kill(); // it deletes itself then
    process_ = nullptr;
}

bool LoginStart::answered()
{
    if (!settings_)
        return false;
    settings_->sync(); // another window may have asked
    const QString answer = settings_->value(kAnswer).toString();
    return answer == QLatin1String("yes") || answer == QLatin1String("no");
}

void LoginStart::remember(bool yes)
{
    if (!settings_)
        return;
    settings_->setValue(kAnswer, yes ? QStringLiteral("yes") : QStringLiteral("no"));
    settings_->sync();
}

} // namespace hdsp
