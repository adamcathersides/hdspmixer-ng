// SPDX-License-Identifier: GPL-2.0-or-later
// Where the service can be reached from other devices, for OSC or for browsers. A change
// is shown at once; if the service refuses it, it says what holds.
#pragma once

#include "ipc/messages.h"

#include <QObject>
#include <QString>
#include <QVariantList>

namespace hdsp {

class NetworkModel : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool on READ on NOTIFY changed)
    Q_PROPERTY(int port READ port NOTIFY changed)
    Q_PROPERTY(QString state READ state NOTIFY changed) // off, listening, waiting, failed
    Q_PROPERTY(QString address READ address NOTIFY changed) // where it listens, else empty
    Q_PROPERTY(QString problem READ problem NOTIFY changed)
    // Each has address, interface, network, loopback, and chosen.
    Q_PROPERTY(QVariantList choices READ choices NOTIFY choicesChanged)
public:
    bool on() const { return network().on; }
    int port() const { return network().port; }
    QString state() const;
    QString address() const { return event().at.section(u':', 0, 0); }
    QString problem() const { return event().problem; }
    QVariantList choices() const { return choices_; }

    Q_INVOKABLE virtual void refresh() = 0; // the choices
    Q_INVOKABLE void listenOn(const QString &interface, const QString &network); // turns it on
    Q_INVOKABLE void turnOff();
    Q_INVOKABLE void setPort(int); // ignored if out of range, 1024 to 65535

signals:
    void changed();
    void choicesChanged();
    void wanted(const hdsp::Request &); // to be sent to the service

protected:
    using QObject::QObject;

    virtual const NetworkEvent &event() const = 0;
    virtual const NetworkSettings &network() const = 0;
    virtual void changeNetwork(const NetworkSettings &) = 0;
    // The event is another one.
    void show();
    static bool isPort(int port) { return port >= 1024 && port <= 65535; }

private:
    QVariantList choices_;
};

} // namespace hdsp
