// SPDX-License-Identifier: GPL-2.0-or-later
// Runs tests/qml/tst_*.qml. There, Rig is the UiRig.
#include "own_address.h"
#include "ui_rig.h"

#include <QQmlEngine>
#include <QtQuickTest>

// Also when it is not started by ctest: no windows on somebody's desktop.
[[maybe_unused]] static const bool offscreen =
    qEnvironmentVariableIsSet("QT_QPA_PLATFORM") || qputenv("QT_QPA_PLATFORM", "offscreen");

// The offscreen platform says these whenever a window changes its smallest size or is raised.
static QtMessageHandler testlib = nullptr;
static void withoutSizeHints(QtMsgType type, const QMessageLogContext &context, const QString &text)
{
    if (testlib && !text.startsWith(QLatin1String("This plugin does not support propagateSizeHints"))
        && !text.startsWith(QLatin1String("This plugin does not support raise")))
        testlib(type, context, text);
}

class Platform : public QObject {
    Q_OBJECT
public:
    // To be called in a test, because testlib's handler comes just before the first.
    Q_INVOKABLE void ignoreSizeHints()
    {
        if (const QtMessageHandler before = qInstallMessageHandler(withoutSizeHints); before != withoutSizeHints)
            testlib = before;
    }
};

class Setup : public QObject {
    Q_OBJECT
public slots:
    void applicationAvailable() { rig_ = std::make_unique<hdsp::UiRig>(hdsp::ownAddress()); }
    void qmlEngineAvailable(QQmlEngine *)
    {
        qmlRegisterSingletonInstance("Rig", 1, 0, "Rig", rig_.get());
        qmlRegisterSingletonInstance("Rig", 1, 0, "Platform", &platform_);
    }
    void cleanupTestCase() { rig_.reset(); }

private:
    Platform platform_;
    std::unique_ptr<hdsp::UiRig> rig_; // needs the application
};

QUICK_TEST_MAIN_WITH_SETUP(qml, Setup)
#include "tst_qml.moc"
