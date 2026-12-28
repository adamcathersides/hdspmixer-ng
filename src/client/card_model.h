// SPDX-License-Identifier: GPL-2.0-or-later
// The card's own settings and its clock. A change is shown once the card has it.
#pragma once

#include "ipc/messages.h"

#include <QObject>
#include <QString>
#include <QVariantMap>

namespace hdsp {

class CardModel : public QObject {
    Q_OBJECT
    // Whether there is anything to show and set. An HDSPe has nothing yet.
    Q_PROPERTY(bool known READ known NOTIFY choicesChanged)
    // By ALSA's name of the control, with a number if there are several: "ADAT Lock Status 1".
    // Apart, because what shows the choices makes its buttons anew when they change.
    Q_PROPERTY(QVariantMap choices READ choices NOTIFY choicesChanged) // each a list, empty for a switch
    Q_PROPERTY(QVariantMap values READ values NOTIFY changed)          // each a number, as in CardControl
    Q_PROPERTY(bool kept READ kept NOTIFY changed) // some are set again when the service starts
    Q_PROPERTY(QString problem READ problem NOTIFY changed)
    // The clock
    Q_PROPERTY(int rate READ rate NOTIFY changed)               // in Hz, 0 if it is not known
    Q_PROPERTY(bool external READ external NOTIFY changed)      // it is to come from outside
    Q_PROPERTY(QString reference READ reference NOTIFY changed) // the driver's name of the input
    Q_PROPERTY(bool synced READ synced NOTIFY changed)          // it does, or need not
public:
    using QObject::QObject;

    bool known() const { return !choices_.isEmpty(); }
    QVariantMap choices() const { return choices_; }
    QVariantMap values() const { return values_; }
    bool kept() const { return !event_.kept.isEmpty(); }
    QString problem() const { return event_.problem; }
    int rate() const;
    bool external() const;
    QString reference() const;
    bool synced() const;

    Q_INVOKABLE void set(const QString &name, int value);
    Q_INVOKABLE void forget();

    void set(const CardSettingsEvent &); // for MixerClient

signals:
    void choicesChanged();
    void changed();
    void wanted(const hdsp::Request &); // to be sent to the service

private:
    QString textOf(const QString &name) const; // of the item, else empty

    CardSettingsEvent event_;
    QVariantMap choices_, values_;
};

} // namespace hdsp
