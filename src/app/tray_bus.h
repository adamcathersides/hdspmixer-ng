// SPDX-License-Identifier: GPL-2.0-or-later
// What Tray shows on the bus. The names are those of the protocols.
#pragma once

#include "app/tray.h"

#include <QByteArray>
#include <QDBusArgument>
#include <QDBusObjectPath>
#include <QDBusVariant>
#include <QList>
#include <QObject>
#include <QStringList>
#include <QVariantMap>

#include <tuple>

namespace hdsp {

struct TrayPixmap { // (iiay): ARGB, the highest byte first
    int width = 0, height = 0;
    QByteArray bytes;
    static auto fields(auto &s) { return std::tie(s.width, s.height, s.bytes); }
};
using TrayPixmaps = QList<TrayPixmap>;
struct TrayToolTip { // (sa(iiay)ss)
    QString icon;
    TrayPixmaps pixmaps;
    QString title, text;
    static auto fields(auto &s) { return std::tie(s.icon, s.pixmaps, s.title, s.text); }
};
struct TrayMenuItem { // (ia{sv}av)
    int id = 0;
    QVariantMap properties;
    QList<QDBusVariant> children;
    static auto fields(auto &s) { return std::tie(s.id, s.properties, s.children); }
};
struct TrayMenuProperties { // (ia{sv})
    int id = 0;
    QVariantMap properties;
    static auto fields(auto &s) { return std::tie(s.id, s.properties); }
};
using TrayMenuPropertiesList = QList<TrayMenuProperties>;
struct TrayMenuEvent { // (isvu)
    int id = 0;
    QString event;
    QDBusVariant data;
    uint time = 0;
    static auto fields(auto &s) { return std::tie(s.id, s.event, s.data, s.time); }
};
using TrayMenuEvents = QList<TrayMenuEvent>;

template<typename T>
concept TrayStruct = requires(T &s) { T::fields(s); };
template<TrayStruct T> QDBusArgument &operator<<(QDBusArgument &a, const T &s)
{
    a.beginStructure();
    std::apply([&a](const auto &...field) { (a << ... << field); }, T::fields(s));
    a.endStructure();
    return a;
}
template<TrayStruct T> const QDBusArgument &operator>>(const QDBusArgument &a, T &s)
{
    a.beginStructure();
    std::apply([&a](auto &...field) { (a >> ... >> field); }, T::fields(s));
    a.endStructure();
    return a;
}

class TrayItem : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.kde.StatusNotifierItem")
    Q_PROPERTY(QString Category READ category)
    Q_PROPERTY(QString Id READ id)
    Q_PROPERTY(QString Title READ title)
    Q_PROPERTY(QString Status READ status)
    Q_PROPERTY(QString IconName READ iconName)
    Q_PROPERTY(hdsp::TrayPixmaps IconPixmap READ iconPixmap)
    Q_PROPERTY(hdsp::TrayToolTip ToolTip READ toolTip)
    Q_PROPERTY(bool ItemIsMenu READ itemIsMenu)
    Q_PROPERTY(QDBusObjectPath Menu READ menu)
public:
    explicit TrayItem(Tray &tray);

    QString category() const { return QStringLiteral("ApplicationStatus"); }
    QString id() const { return QStringLiteral("hdspmixer-ng"); }
    QString title() const { return tray_.title(); }
    QString status() const { return QStringLiteral("Active"); }
    QString iconName() const;
    TrayPixmaps iconPixmap() const { return pixmaps_; }
    TrayToolTip toolTip() const { return { {}, {}, tray_.title(), {} }; }
    bool itemIsMenu() const { return false; }
    QDBusObjectPath menu() const;

public slots:
    void Activate(int x, int y);
    void SecondaryActivate(int x, int y);
    void ContextMenu(int x, int y);
    void Scroll(int delta, const QString &orientation);
    void ProvideXdgActivationToken(const QString &token);

signals:
    void NewTitle();
    void NewToolTip();

private:
    Tray &tray_;
    TrayPixmaps pixmaps_;
};

class TrayMenu : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "com.canonical.dbusmenu")
    Q_PROPERTY(uint Version READ version)
    Q_PROPERTY(QString TextDirection READ textDirection)
    Q_PROPERTY(QString Status READ status)
    Q_PROPERTY(QStringList IconThemePath READ iconThemePath)
public:
    explicit TrayMenu(Tray &tray) : tray_(tray) {}

    uint version() const { return 3; }
    QString textDirection() const { return QStringLiteral("ltr"); }
    QString status() const { return QStringLiteral("normal"); }
    QStringList iconThemePath() const { return {}; }
    void update(); // the entries are others

public slots:
    uint GetLayout(int parentId, int recursionDepth, const QStringList &propertyNames, hdsp::TrayMenuItem &layout);
    hdsp::TrayMenuPropertiesList GetGroupProperties(const QList<int> &ids, const QStringList &propertyNames);
    QDBusVariant GetProperty(int id, const QString &name);
    void Event(int id, const QString &eventId, const QDBusVariant &data, uint timestamp);
    QList<int> EventGroup(const hdsp::TrayMenuEvents &events);
    bool AboutToShow(int id);
    QList<int> AboutToShowGroup(const QList<int> &ids, QList<int> &idErrors);

signals:
    void LayoutUpdated(uint revision, int parent);

private:
    QVariantMap properties(int id) const; // 0 is the menu, then the entries from 1

    Tray &tray_;
    uint revision_ = 1;
};

} // namespace hdsp

Q_DECLARE_METATYPE(hdsp::TrayPixmap)
Q_DECLARE_METATYPE(hdsp::TrayToolTip)
Q_DECLARE_METATYPE(hdsp::TrayMenuItem)
Q_DECLARE_METATYPE(hdsp::TrayMenuProperties)
Q_DECLARE_METATYPE(hdsp::TrayMenuEvent)
