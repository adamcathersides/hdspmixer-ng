// SPDX-License-Identifier: GPL-2.0-or-later
// Whether a key is still down. Sees every key that reaches the window, whatever has
// the focus or uses the key, so that no release is missed.
#pragma once

#include <QObject>
#include <QPointer>
#include <QQuickWindow>
#include <QtQml/qqmlregistration.h>

#include <optional>

namespace hdsp {

class HeldKey : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QQuickWindow *window READ window WRITE setWindow NOTIFY windowChanged)
    Q_PROPERTY(bool held READ held NOTIFY heldChanged)
public:
    using QObject::QObject;

    QQuickWindow *window() const { return window_; }
    void setWindow(QQuickWindow *); // ends a hold
    bool held() const { return held_.has_value(); }

    // To be called while a key press is handled: that key is held from now on, until
    // it is released or letGo is called. Nothing else gets its repetitions meanwhile.
    Q_INVOKABLE void hold();
    Q_INVOKABLE void letGo();

signals:
    void windowChanged();
    void heldChanged();

protected:
    bool eventFilter(QObject *, QEvent *) override;

private:
    struct Key {
        quint32 place; // on the keyboard; 0 if not known
        int key;       // depends on the layout and on Shift
        bool is(const Key &other) const
        {
            return place && other.place ? place == other.place : key == other.key;
        }
    };

    QPointer<QQuickWindow> window_;
    std::optional<Key> last_; // pressed last, if it is still down
    std::optional<Key> held_;
};

} // namespace hdsp
