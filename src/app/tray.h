// SPDX-License-Identifier: GPL-2.0-or-later
// The icon in the system tray, and whether the desktop has one.
//
// Speaks StatusNotifierItem and com.canonical.dbusmenu itself. Qt's own tray icons need
// Qt Widgets: with KDE's plugin they end a program that has none.
#pragma once

#include <QDBusConnection>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include <memory>

namespace hdsp {

class TrayItem;
class TrayMenu;

class Tray : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by the program.")
    Q_PROPERTY(bool available READ available NOTIFY availableChanged)
    Q_PROPERTY(bool shown READ shown WRITE setShown NOTIFY changed)
    Q_PROPERTY(QString title READ title WRITE setTitle NOTIFY changed)
    // Of the menu, each { name, text } and maybe enabled, checked. {} is a line.
    Q_PROPERTY(QVariantList entries READ entries WRITE setEntries NOTIFY changed)
public:
    // A tray that is gone may be back in a moment, as when the panel is restarted.
    explicit Tray(const QDBusConnection &bus, int patienceMs = 10000);
    ~Tray() override;

    bool available() const { return available_; }
    bool shown() const { return shown_; }
    QString title() const { return title_; }
    QVariantList entries() const { return entries_; }
    void setShown(bool);
    void setTitle(const QString &);
    void setEntries(const QVariantList &);

signals:
    void availableChanged();
    void changed();
    void activated(); // clicked
    void chosen(const QString &name); // in the menu

private slots:
    void ask();

private:
    void answer(bool available);
    void announce();

    QDBusConnection bus_;
    const QString name_; // on the bus
    std::unique_ptr<TrayItem> item_;
    std::unique_ptr<TrayMenu> menu_;
    QTimer patience_;
    int asked_ = 0; // only the last answer counts
    bool available_ = false, shown_ = false;
    QString title_;
    QVariantList entries_;
};

} // namespace hdsp
