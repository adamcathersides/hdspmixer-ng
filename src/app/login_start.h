// SPDX-License-Identifier: GPL-2.0-or-later
// Whether systemd starts the mixer service when the user logs in. Never waits:
// what happens shows in the properties. It leaves the service that runs alone.
#pragma once

#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QQmlEngine>
#include <QSettings>
#include <QString>
#include <QStringList>
#include <QtQml/qqmlregistration.h>

#include <functional>
#include <optional>

namespace hdsp {

// The systemctl for LoginStart. None if this window is not for the service that
// systemd would start: with the simulated card, or a socket of the user's own.
// None for root either, who has other services than the user, and none in an
// AppImage, which installs no unit: one that is there starts another version.
QString loginStartProgram(bool simulated, const QString &socket, bool root, bool inAppImage = false);

// The singleton LoginStart.
class LoginStart : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // Whether systemd knows the service and can be told. If not, nothing here has
    // any effect.
    Q_PROPERTY(bool available READ available NOTIFY changed)
    // Shows at once what it is set to, and goes back if that fails.
    Q_PROPERTY(bool on READ on WRITE setOn NOTIFY changed)
    // Whether the user is still to be asked. Goes on after a yes until it is done.
    Q_PROPERTY(bool asking READ asking NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed) // changing it
    Q_PROPERTY(QString problem READ problem NOTIFY changed) // why the last change failed
public:
    struct Timing {
        int readMs = 3000;
        int changeMs = 10000; // systemd also reads all its units again
        int quitMs = 1000;
    };

    // Without a program it is never available and runs nothing. The answer is kept
    // in the file, if there is one.
    LoginStart(const QString &program, const QString &file);
    LoginStart(const QString &program, const QString &file, Timing);
    ~LoginStart() override; // lets a change finish, for a moment

    // Set it before loading any QML, and keep it for as long as the engine
    // lives. Else each engine has one of its own, without a program.
    static inline LoginStart *instance = nullptr;
    static LoginStart *create(QQmlEngine *, QJSEngine *);

    bool available() const { return available_; }
    bool on() const { return on_; }
    bool asking() const { return asking_; }
    bool busy() const { return changing_; }
    QString problem() const { return problem_; }

    // Asks systemd again. Until this is first called, nothing is run.
    Q_INVOKABLE void refresh();
    void setOn(bool); // also counts as an answer
    Q_INVOKABLE void answer(bool yes);
    // Whether the user is holding something in the window with the mouse or a finger.
    Q_INVOKABLE bool inHand(QObject *window) const;

signals:
    void changed();

private:
    struct Result {
        bool ok = false;
        QString output, error; // the first and the last line
    };
    using Done = std::function<void(const Result &)>;

    void change(bool on);
    void settle(bool wanted, const Result &, const QString &state);
    // The unit's state as systemctl names it. Empty without an answer, or if there
    // is no such unit to use.
    void read(std::function<void(const QString &state)>);
    void run(const QStringList &arguments, int limitMs, Done);
    void stopReading();
    bool answered();
    void remember(bool yes);

    const QString program_;
    const Timing timing_;
    std::optional<QSettings> settings_;
    QPointer<QProcess> process_; // one at a time
    QString state_;
    bool available_ = false, on_ = false, asking_ = false, changing_ = false;
    QString problem_;
};

} // namespace hdsp
