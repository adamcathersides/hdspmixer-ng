// SPDX-License-Identifier: GPL-2.0-or-later
// Runs tests/qml/tst_*.qml. There, Rig is the UiRig.
#include "ui_rig.h"

#include <QQmlEngine>
#include <QtQuickTest>

// Also when it is not started by ctest: no windows on somebody's desktop.
[[maybe_unused]] static const bool offscreen =
    qEnvironmentVariableIsSet("QT_QPA_PLATFORM") || qputenv("QT_QPA_PLATFORM", "offscreen");

class Setup : public QObject {
    Q_OBJECT
public slots:
    void applicationAvailable() { rig_ = std::make_unique<hdsp::UiRig>(); }
    void qmlEngineAvailable(QQmlEngine *)
    {
        qmlRegisterSingletonInstance("Rig", 1, 0, "Rig", rig_.get());
    }
    void cleanupTestCase() { rig_.reset(); }

private:
    std::unique_ptr<hdsp::UiRig> rig_; // needs the application
};

QUICK_TEST_MAIN_WITH_SETUP(qml, Setup)
#include "tst_qml.moc"
