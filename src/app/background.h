// SPDX-License-Identifier: GPL-2.0-or-later
// Lets the program go on without a window, and be called back by another start of it.
#pragma once

#include <QByteArray>
#include <QLocalServer>
#include <QObject>
#include <QString>
#include <QtQml/qqmlregistration.h>

namespace hdsp {

class Background : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by the program, which knows the socket.")
    // While on, the program does not end with its last window.
    Q_PROPERTY(bool on READ on WRITE setOn NOTIFY onChanged)
public:
    explicit Background(const QString &socket);
    ~Background() override;

    // Whether there is one that is on. It then shows its window. The token is what the
    // desktop gave this start, so that the window may come to the front.
    static bool call(const QString &socket, const QByteArray &token, int limitMs = 1000);

    bool on() const { return on_; }
    void setOn(bool);

signals:
    void onChanged();
    void called();

private:
    void listen();
    void hear();

    const QString socket_;
    QLocalServer server_;
    bool on_ = false;
};

} // namespace hdsp
