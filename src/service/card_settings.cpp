// SPDX-License-Identifier: GPL-2.0-or-later
#include "service/card_settings.h"

#include <QSignalBlocker>

#include <algorithm>
#include <optional>
#include <utility>

namespace hdsp {
namespace {

constexpr int kVersion = 1;

bool isGood(const QJsonObject &json)
{
    if (!json["settings"].isObject())
        return false;
    const QJsonObject settings = json["settings"].toObject();
    return std::all_of(settings.begin(), settings.end(),
                       [](const QJsonValue &value) { return value.isString() || value.isBool(); });
}

// By the text, not the place: another driver's list may have another order.
QJsonValue toKept(const CardControl &control)
{
    return control.items.isEmpty() ? QJsonValue(control.value != 0) : QJsonValue(control.items[control.value]);
}

std::optional<int> fromKept(const CardControl &control, const QJsonValue &kept)
{
    if (control.items.isEmpty())
        return kept.isBool() ? std::optional(int(kept.toBool())) : std::nullopt;
    const auto at = control.items.indexOf(kept.toString());
    return kept.isString() && at >= 0 ? std::optional(int(at)) : std::nullopt;
}

} // namespace

CardSettings::CardSettings(CardBackend &card, const QString &path, int pollMs)
    : card_(card), file_(path, kVersion, isGood)
{
    if (const auto json = file_.load(&fileProblem_))
        kept_ = (*json)["settings"].toObject();
    timer_.setInterval(pollMs);
    connect(&timer_, &QTimer::timeout, this, &CardSettings::look);
    connect(&card_, &CardBackend::lost, this, &CardSettings::look);
    connect(&card_, &CardBackend::found, this, &CardSettings::restore);
    look();
}

void CardSettings::restore()
{
    QStringList refused;
    // One can depend on another, as the clock does on its source, so in the usual order.
    for (const KnownControl &known : knownControls()) {
        const QString name = QLatin1String(known.name);
        const auto kept = kept_.constFind(name);
        if (!known.setting || kept == kept_.constEnd())
            continue;
        const std::vector<CardControl> controls = card_.controls();
        const CardControl *const control = findControl(controls, name);
        const std::optional<int> value = control ? fromKept(*control, *kept) : std::nullopt;
        QString why;
        if (!value || (*value != control->value && !card_.setControl(name, *value, &why)))
            refused.append(name);
    }
    cardProblem_ = refused.isEmpty() ? QString()
                                     : QStringLiteral("Not restored: %1.").arg(refused.join(QStringLiteral(", ")));
    {
        // Whoever has to know of the speed asks for it after this.
        const QSignalBlocker blocker(card_);
        card_.refreshSpeed();
    }
    look();
}

bool CardSettings::set(const QString &name, int value, QString *error)
{
    const std::vector<CardControl> before = card_.controls();
    const CardControl *const control = isCardSetting(name) ? findControl(before, name) : nullptr;
    const int count = control && !control->items.isEmpty() ? int(control->items.size()) : 2;
    if (!control || !control->writable || value < 0 || value >= count) {
        *error = QStringLiteral("The card has no such setting: %1.").arg(name);
        return false;
    }
    QString why;
    bool good = card_.setControl(name, value, &why);
    const std::vector<CardControl> after = card_.controls();
    const CardControl *const now = findControl(after, name);
    good = good && now && now->value == value;
    if (good) {
        kept_[name] = toKept(*now);
        save();
    } else {
        *error = why.isEmpty() ? QStringLiteral("The card did not accept the setting: %1.").arg(name)
                               : QStringLiteral("The card did not accept the setting: %1. %2").arg(name, why);
    }
    card_.refreshSpeed();
    look();
    return good;
}

void CardSettings::forget()
{
    kept_ = {};
    cardProblem_.clear();
    save();
    look();
}

void CardSettings::save()
{
    fileProblem_ = file_.save({ { "settings", kept_ } })
        ? QString() : QStringLiteral("The card settings could not be saved.");
}

void CardSettings::watch(bool on)
{
    if (on == timer_.isActive())
        return;
    if (!on) {
        timer_.stop();
        return;
    }
    timer_.start();
    look();
}

void CardSettings::look()
{
    CardSettingsEvent now{ card_.controls(), kept_.keys(), fileProblem_.isEmpty() ? cardProblem_ : fileProblem_ };
    if (std::exchange(event_, now) != now)
        emit changed();
}

} // namespace hdsp
