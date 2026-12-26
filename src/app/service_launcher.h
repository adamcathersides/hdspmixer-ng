// SPDX-License-Identifier: GPL-2.0-or-later
// Starts the mixer service if there is none. Never waits: what happens shows in
// the properties.
#pragma once

#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <QTimer>

#include <functional>

namespace hdsp {

class MixerClient;

// Where the service listens and keeps its things.
struct ServicePlaces {
    QString socket;
    QString configDir;
    QString logFile; // unless systemd runs the service
};
// The simulated card has everything to itself.
ServicePlaces servicePlaces(bool simulated);

// The AppImage that this program runs from, if it does. What is in it is only there
// for as long as the process that it was started with. So the service has to be
// started from the file, which gives it all of that once more for itself.
struct AppImage {
    QString file; // empty if there is none
    bool unpacked = false; // to a temporary directory, on a system that cannot mount it
};
// For an application in appDir, with what APPDIR and APPIMAGE say. An installed
// program may have inherited those from another AppImage, such as a terminal's.
AppImage ownAppImage(const QString &appDir, const QString &contents, const QString &file);

// How to start the service.
struct LaunchPlan {
    QString unit; // of systemd; used if it is installed
    QStringList programs; // otherwise the first of these that there is
    QStringList arguments; // for a program
    QString logFile; // for a program
    QStringList environment; // for a program, in addition: "name=value"
    QString stopCommand; // to type in a terminal; also there in an empty plan
    QString systemctl = QStringLiteral("systemctl");
    QString journalctl = QStringLiteral("journalctl");

    bool isEmpty() const { return unit.isEmpty() && programs.isEmpty(); }
};
// For an application in appDir. In a build directory, the service that was built
// with it goes before any that is installed. Another socket than the usual one is
// for the simulated card only: the real one must not get a second service, so
// then the plan is empty. In an AppImage nothing that is installed is used: that is
// of another version.
LaunchPlan launchPlan(bool simulated, const QString &appDir, const QString &socket = {},
                      const AppImage &appImage = {});

class ServiceLauncher : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool starting READ starting NOTIFY changed)
    // Why the service could not be started, and what to do. Empty if it could.
    Q_PROPERTY(QString problem READ problem NOTIFY changed)
    // Whether start does anything at all.
    Q_PROPERTY(bool canStart READ canStart CONSTANT)
public:
    struct Timing {
        int graceMs = 150; // for a service that is there already
        int answerMs = 6000;
    };

    // The client must outlive this. With an empty plan, it is up to somebody else
    // to start the service.
    ServiceLauncher(MixerClient &, LaunchPlan);
    ServiceLauncher(MixerClient &, LaunchPlan, Timing);

    bool starting() const { return starting_; }
    QString problem() const { return problem_; }
    bool canStart() const { return !plan_.isEmpty(); }

    // If nothing answers within a moment. Two services never come of it: one that
    // finds another on its socket ends.
    Q_INVOKABLE void start();

signals:
    void changed();

private:
    using Done = std::function<void(bool ok, const QString &output, const QString &error)>;

    void launch();
    void launchUnit();
    void launchProgram();
    void onProgramEnded(int exitCode, QProcess::ExitStatus);
    void onNoAnswer();
    void onClientChanged();
    void finish(const QString &problem);
    // Runs a command that ends by itself, and soon.
    void run(const QString &program, const QStringList &arguments, Done);
    QString lastWords() const; // what our service logged last
    QString withLastWords(const QString &problem, const QString &words) const;

    MixerClient &client_;
    const LaunchPlan plan_;
    const int graceMs_;
    QTimer graceTimer_, pollTimer_, answerTimer_;
    bool starting_ = false;
    bool usedUnit_ = false;
    int attempt_ = 0;
    qint64 logStart_ = 0; // where our service's messages begin
    QString problem_;
};

} // namespace hdsp
