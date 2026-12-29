// SPDX-License-Identifier: GPL-2.0-or-later
// What the window looked like, for the next time. Kept in a file.
#pragma once

#include <QList>
#include <QObject>
#include <QSettings>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

namespace hdsp {

class WindowMemory : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by the program, which knows the file.")
    Q_PROPERTY(QSize size MEMBER size_ NOTIFY changed) // empty if not known
    Q_PROPERTY(bool maximized MEMBER maximized_ NOTIFY changed)
    Q_PROPERTY(bool fullscreen MEMBER fullscreen_ NOTIFY changed) // then maximized is for afterwards
    Q_PROPERTY(bool matrix MEMBER matrix_ NOTIFY changed) // that view, or
    Q_PROPERTY(bool meters MEMBER meters_ NOTIFY changed) // that; else the mixer
    Q_PROPERTY(QList<int> hiddenRows MEMBER hiddenRows_ NOTIFY changed)
    Q_PROPERTY(bool panel MEMBER panel_ NOTIFY changed) // the control panel, unfolded
    Q_PROPERTY(int mix MEMBER mix_ NOTIFY changed) // the output pair, from 0
    Q_PROPERTY(QStringList stripOutputs MEMBER stripOutputs_ NOTIFY changed) // see MixerClient
    Q_PROPERTY(QStringList hiddenStrips MEMBER hiddenStrips_ NOTIFY changed) // likewise
public:
    explicit WindowMemory(const QString &file);
    ~WindowMemory() override; // saves

signals:
    void changed();

private:
    QVariantMap values() const; // as in the file
    void save();

    QSettings settings_;
    QVariantMap saved_; // the values that this window has read or saved
    QTimer saveTimer_;
    QSize size_;
    bool maximized_ = false, fullscreen_ = false, matrix_ = false, meters_ = false;
    QList<int> hiddenRows_;
    bool panel_ = true;
    int mix_ = 0;
    QStringList stripOutputs_, hiddenStrips_;
};

} // namespace hdsp
