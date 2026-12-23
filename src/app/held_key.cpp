// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/held_key.h"

#include <QKeyEvent>

#include <utility>

namespace hdsp {

void HeldKey::setWindow(QQuickWindow *window)
{
    if (window == window_)
        return;
    if (window_)
        window_->removeEventFilter(this);
    window_ = window;
    if (window)
        window->installEventFilter(this);
    last_.reset();
    letGo();
    emit windowChanged();
}

void HeldKey::hold()
{
    if (held_ || !last_)
        return;
    held_ = last_;
    emit heldChanged();
}

void HeldKey::letGo()
{
    if (std::exchange(held_, std::nullopt))
        emit heldChanged();
}

bool HeldKey::eventFilter(QObject *, QEvent *event)
{
    const QEvent::Type type = event->type();
    // A key that is a shortcut comes as an override only.
    const bool press = type == QEvent::KeyPress || type == QEvent::ShortcutOverride;
    if (!press && type != QEvent::KeyRelease)
        return false;
    const auto *const e = static_cast<const QKeyEvent *>(event);
    const Key key{ e->nativeScanCode(), e->key() };
    if (e->isAutoRepeat()) {
        // What has the focus by now would take it for a key of its own.
        const bool ours = press && held_ && held_->is(key);
        if (ours)
            event->accept(); // the override, or it would be tried as a shortcut
        return ours;
    }
    if (press) {
        last_ = key;
        return false;
    }
    if (last_ && last_->is(key))
        last_.reset();
    if (held_ && held_->is(key))
        letGo();
    return false;
}

} // namespace hdsp
