// SPDX-License-Identifier: GPL-2.0-or-later
// The settings for remote control over OSC, and how it goes. A change is shown at once;
// if the service refuses it, it says what holds.
#pragma once

#include "ipc/messages.h"

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>

namespace hdsp {

class OscModel : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool on READ on NOTIFY changed)
    Q_PROPERTY(int port READ port NOTIFY changed)
    Q_PROPERTY(bool anyDevice READ anyDevice WRITE setAnyDevice NOTIFY changed)
    Q_PROPERTY(QString pickup READ pickup WRITE setPickup NOTIFY changed) // untold, always, never
    Q_PROPERTY(QString state READ state NOTIFY changed) // off, listening, waiting, failed
    Q_PROPERTY(QString address READ address NOTIFY changed) // where it listens, else empty
    Q_PROPERTY(QString problem READ problem NOTIFY changed)
    Q_PROPERTY(bool heard READ heard NOTIFY changed) // something has arrived
    // Each has address, interface, network, loopback, and chosen.
    Q_PROPERTY(QVariantList choices READ choices NOTIFY choicesChanged)
    Q_PROPERTY(QVariantList devices READ devices NOTIFY devicesChanged) // address, feedbackPort
    Q_PROPERTY(QStringList strangers READ strangers NOTIFY strangersChanged)
public:
    using QObject::QObject;

    bool on() const { return event_.settings.on; }
    int port() const { return event_.settings.port; }
    bool anyDevice() const { return event_.settings.anyDevice; }
    QString pickup() const;
    QString state() const;
    QString address() const { return event_.at.section(u':', 0, 0); }
    QString problem() const { return event_.problem; }
    bool heard() const { return event_.heard; }
    QVariantList choices() const { return choices_; }
    QVariantList devices() const { return devices_; }
    QStringList strangers() const { return strangers_; }

    Q_INVOKABLE void refresh(); // the choices
    Q_INVOKABLE void listenOn(const QString &interface, const QString &network); // turns it on
    Q_INVOKABLE void turnOff();
    Q_INVOKABLE void setPort(int); // ignored if out of range, 1024 to 65535
    void setAnyDevice(bool);
    void setPickup(const QString &);
    Q_INVOKABLE void allow(const QString &address);
    Q_INVOKABLE void remove(const QString &address);
    Q_INVOKABLE void setFeedbackPort(const QString &address, int port); // 0 for none

    void set(const OscEvent &); // for MixerClient

signals:
    void changed();
    void choicesChanged();
    void devicesChanged();
    void strangersChanged();
    void wanted(const hdsp::Request &); // to be sent to the service

private:
    void change(const OscSettings &);

    OscEvent event_;
    QVariantList choices_, devices_;
    QStringList strangers_;
};

} // namespace hdsp
