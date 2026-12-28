// SPDX-License-Identifier: GPL-2.0-or-later
#include "client/card_model.h"

#include <utility>

namespace hdsp {
namespace {

constexpr int kSync = 2; // of a "Lock Status"; 1 is a lock on another clock

} // namespace

void CardModel::set(const CardSettingsEvent &event)
{
    event_ = event;
    QVariantMap choices, values;
    for (const CardControl &control : event.controls) {
        const QString key = control.index == 0 ? control.name
                                               : QStringLiteral("%1 %2").arg(control.name).arg(control.index);
        choices[key] = control.items;
        values[key] = control.value;
    }
    values_ = values;
    if (std::exchange(choices_, choices) != choices)
        emit choicesChanged();
    emit changed();
}

void CardModel::set(const QString &name, int value)
{
    emit wanted(SetCardControl{ name, value });
}

void CardModel::forget()
{
    emit wanted(ForgetCardSettings{});
}

QString CardModel::textOf(const QString &name) const
{
    const CardControl *const control = findControl(event_.controls, name);
    return control ? control->items.value(control->value) : QString();
}

int CardModel::rate() const
{
    const CardControl *const control = findControl(event_.controls, QStringLiteral("System Sample Rate"));
    return control ? control->value : 0;
}

bool CardModel::external() const
{
    return textOf(QStringLiteral("Sample Clock Source")) == QLatin1String("AutoSync");
}

QString CardModel::reference() const
{
    return textOf(QStringLiteral("AutoSync Reference"));
}

bool CardModel::synced() const
{
    if (!external())
        return true;
    // The driver calls the card master as long as it does not follow.
    const QString from = reference();
    if (from.isEmpty() || from == QLatin1String("None")
        || textOf(QStringLiteral("System Clock Mode")) == QLatin1String("Master"))
        return false;
    const CardControl *lock = nullptr;
    if (from == QLatin1String("Word"))
        lock = findControl(event_.controls, QStringLiteral("Word Clock Lock Status"));
    else if (from == QLatin1String("IEC958"))
        lock = findControl(event_.controls, QStringLiteral("SPDIF Lock Status"));
    else if (from == QLatin1String("ADAT Sync"))
        lock = findControl(event_.controls, QStringLiteral("ADAT Sync Lock Status"));
    else if (from.startsWith(QLatin1String("ADAT"))) {
        const QString name = QStringLiteral("ADAT Lock Status");
        lock = findControl(event_.controls, name, from.mid(4).toInt());
        if (!lock) // the only one has no number
            lock = findControl(event_.controls, name);
    }
    return !lock || lock->value == kSync;
}

} // namespace hdsp
