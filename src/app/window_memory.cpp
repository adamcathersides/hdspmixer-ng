// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/window_memory.h"

#include "app/save_changed.h"

#include <algorithm>

namespace hdsp {
namespace {

constexpr int kSaveDelayMs = 500; // resizing makes many changes
constexpr int kRows = 3;

} // namespace

WindowMemory::WindowMemory(const QString &file)
    : settings_(file, QSettings::IniFormat)
{
    // Anybody can edit the file, so nothing in it is taken for granted.
    size_ = settings_.value("size").toSize();
    if (size_.isEmpty())
        size_ = {};
    maximized_ = settings_.value("maximized").toBool();
    fullscreen_ = settings_.value("fullscreen").toBool();
    matrix_ = settings_.value("matrix").toBool();
    meters_ = !matrix_ && settings_.value("meters").toBool();
    for (const QString &row : settings_.value("hiddenRows").toString().split(u' ', Qt::SkipEmptyParts)) {
        bool ok = false;
        const int number = row.toInt(&ok);
        if (ok && number >= 1 && number <= kRows && !hiddenRows_.contains(number - 1))
            hiddenRows_.append(number - 1);
    }
    panel_ = settings_.value("panel", true).toBool();
    mix_ = std::max(settings_.value("mix", 1).toInt() - 1, 0);
    stripOutputs_ = settings_.value("stripOutputs").toString().split(u' ', Qt::SkipEmptyParts);
    hiddenStrips_ = settings_.value("hiddenStrips").toString().split(u' ', Qt::SkipEmptyParts);

    saved_ = values();

    saveTimer_.setSingleShot(true);
    saveTimer_.setInterval(kSaveDelayMs);
    connect(&saveTimer_, &QTimer::timeout, this, &WindowMemory::save);
    connect(this, &WindowMemory::changed, &saveTimer_, qOverload<>(&QTimer::start));
}

WindowMemory::~WindowMemory()
{
    if (saveTimer_.isActive())
        save();
}

QVariantMap WindowMemory::values() const
{
    QStringList rows;
    for (int row : std::as_const(hiddenRows_))
        rows.append(QString::number(row + 1));
    return {
        { "size", size_ },
        { "maximized", maximized_ },
        { "fullscreen", fullscreen_ },
        { "matrix", matrix_ },
        { "meters", meters_ },
        { "hiddenRows", rows.join(u' ') },
        { "panel", panel_ },
        { "mix", mix_ + 1 },
        { "stripOutputs", stripOutputs_.join(u' ') },
        { "hiddenStrips", hiddenStrips_.join(u' ') },
    };
}

void WindowMemory::save()
{
    saveChanged(settings_, saved_, values());
}

} // namespace hdsp
