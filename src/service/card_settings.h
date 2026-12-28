// SPDX-License-Identifier: GPL-2.0-or-later
// The card's own settings: tells what they are, sets them, and keeps those that were set
// here, because the card forgets them when the computer is off.
#pragma once

#include "card/backend.h"
#include "ipc/messages.h"
#include "service/json_file.h"

#include <QObject>
#include <QString>
#include <QTimer>

namespace hdsp {

class CardSettings : public QObject {
    Q_OBJECT
public:
    // The card must outlive this. Make it before the engine: when a lost card is back, what
    // was kept has to be set before the engine looks at the card's speed.
    CardSettings(CardBackend &, const QString &path, int pollMs = 1000);

    // Sets what was kept, where the card has something else. Another program's values stay
    // if none was ever chosen here.
    void restore();
    // False with a reason if there is no such setting or value, or if the card refuses.
    bool set(const QString &name, int value, QString *error);
    // Keeps nothing any more. The card stays as it is.
    void forget();
    // Looks regularly, because there are no events for most states.
    void watch(bool);
    const CardSettingsEvent &event() const { return event_; }

signals:
    void changed();

private:
    void look();
    void save();

    CardBackend &card_;
    JsonFile file_;
    QJsonObject kept_; // an item's text, or true or false, by the control's name
    QString fileProblem_, cardProblem_;
    CardSettingsEvent event_;
    QTimer timer_;
};

} // namespace hdsp
