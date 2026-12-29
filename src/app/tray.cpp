// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/tray.h"

#include "app/tray_bus.h"

#include <QCoreApplication>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QGuiApplication>
#include <QIcon>
#include <QImage>
#include <QPixmap>
#include <QtEndian>

#include <utility>

namespace hdsp {
namespace {

// The names are KDE's, but all desktops use them.
const QString kWatcher = QStringLiteral("org.kde.StatusNotifierWatcher");
const QString kWatcherPath = QStringLiteral("/StatusNotifierWatcher");
const QString kItemPath = QStringLiteral("/StatusNotifierItem");
const QString kMenuPath = QStringLiteral("/MenuBar");

void registerTypes()
{
    static const bool once = [] {
        qDBusRegisterMetaType<TrayPixmap>();
        qDBusRegisterMetaType<TrayPixmaps>();
        qDBusRegisterMetaType<TrayToolTip>();
        qDBusRegisterMetaType<TrayMenuItem>();
        qDBusRegisterMetaType<TrayMenuProperties>();
        qDBusRegisterMetaType<TrayMenuPropertiesList>();
        qDBusRegisterMetaType<TrayMenuEvent>();
        qDBusRegisterMetaType<TrayMenuEvents>();
        qDBusRegisterMetaType<QList<QDBusVariant>>();
        qDBusRegisterMetaType<QList<int>>();
        return true;
    }();
    Q_UNUSED(once);
}

} // namespace

// --- Tray

Tray::Tray(const QDBusConnection &bus, int patienceMs)
    : bus_(bus)
    , name_(QStringLiteral("org.kde.StatusNotifierItem-%1-1").arg(QCoreApplication::applicationPid()))
{
    patience_.setSingleShot(true);
    patience_.setInterval(patienceMs);
    connect(&patience_, &QTimer::timeout, this, [this] {
        available_ = false;
        emit availableChanged();
    });
    if (!bus_.isConnected())
        return;
    registerTypes();
    auto *const owner = new QDBusServiceWatcher(kWatcher, bus_, QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(owner, &QDBusServiceWatcher::serviceOwnerChanged, this, [this](const QString &, const QString &, const QString &now) {
        if (shown_ && !now.isEmpty())
            announce(); // a new one knows of nobody
        ask();
    });
    for (const char *signal : { "StatusNotifierHostRegistered", "StatusNotifierHostUnregistered" })
        bus_.connect(kWatcher, kWatcherPath, kWatcher, QLatin1String(signal), this, SLOT(ask()));
    ask();
}

Tray::~Tray()
{
    setShown(false);
}

void Tray::ask()
{
    QDBusMessage question = QDBusMessage::createMethodCall(
        kWatcher, kWatcherPath, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
    question << kWatcher << QStringLiteral("IsStatusNotifierHostRegistered");
    question.setAutoStartService(false);
    auto *const call = new QDBusPendingCallWatcher(bus_.asyncCall(question), this);
    connect(call, &QDBusPendingCallWatcher::finished, this, [this, call, number = ++asked_] {
        call->deleteLater();
        const QDBusPendingReply<QDBusVariant> reply = *call;
        if (number == asked_)
            answer(!reply.isError() && reply.value().variant().toBool());
    });
}

void Tray::answer(bool available)
{
    if (!available) {
        if (available_ && !patience_.isActive())
            patience_.start();
        return;
    }
    patience_.stop();
    if (!std::exchange(available_, true))
        emit availableChanged();
}

void Tray::announce()
{
    QDBusMessage message = QDBusMessage::createMethodCall(kWatcher, kWatcherPath, kWatcher,
                                                          QStringLiteral("RegisterStatusNotifierItem"));
    message << name_;
    message.setAutoStartService(false);
    bus_.asyncCall(message);
}

void Tray::setShown(bool shown)
{
    if (shown == shown_ || !bus_.isConnected())
        return;
    shown_ = shown;
    if (shown) {
        item_ = std::make_unique<TrayItem>(*this);
        menu_ = std::make_unique<TrayMenu>(*this);
        const auto all = QDBusConnection::ExportAllProperties | QDBusConnection::ExportAllSlots
            | QDBusConnection::ExportAllSignals;
        bus_.registerObject(kItemPath, item_.get(), all);
        bus_.registerObject(kMenuPath, menu_.get(), all);
        bus_.registerService(name_);
        announce();
    } else {
        bus_.unregisterService(name_); // the desktop then removes the icon
        bus_.unregisterObject(kItemPath);
        bus_.unregisterObject(kMenuPath);
        item_.reset();
        menu_.reset();
    }
    emit changed();
}

void Tray::setTitle(const QString &title)
{
    if (std::exchange(title_, title) == title)
        return;
    if (item_) {
        emit item_->NewTitle();
        emit item_->NewToolTip();
    }
    emit changed();
}

void Tray::setEntries(const QVariantList &entries)
{
    if (std::exchange(entries_, entries) == entries)
        return;
    if (menu_)
        menu_->update();
    emit changed();
}

// --- The icon

TrayItem::TrayItem(Tray &tray)
    : tray_(tray)
{
    // Drawn here: the desktop does not find an icon that is in an AppImage.
    const QIcon icon = QGuiApplication::windowIcon();
    for (const int size : { 16, 22, 32, 48, 64 }) {
        QImage image = icon.pixmap(QSize(size, size), 1.0).toImage().convertToFormat(QImage::Format_ARGB32);
        if (image.isNull())
            continue;
        TrayPixmap pixmap{ image.width(), image.height(), {} };
        for (int y = 0; y < image.height(); ++y) {
            auto *const line = reinterpret_cast<QRgb *>(image.scanLine(y));
            for (int x = 0; x < image.width(); ++x)
                line[x] = qToBigEndian(line[x]);
            pixmap.bytes.append(reinterpret_cast<const char *>(line), image.width() * qsizetype(sizeof(QRgb)));
        }
        pixmaps_.append(pixmap);
    }
}

QString TrayItem::iconName() const
{
    return pixmaps_.isEmpty() ? QStringLiteral("hdspmixerng") : QString();
}

QDBusObjectPath TrayItem::menu() const
{
    return QDBusObjectPath(kMenuPath);
}

void TrayItem::Activate(int, int)
{
    emit tray_.activated();
}

void TrayItem::SecondaryActivate(int, int) {}
void TrayItem::ContextMenu(int, int) {} // the desktop shows it
void TrayItem::Scroll(int, const QString &) {}

void TrayItem::ProvideXdgActivationToken(const QString &token)
{
    qputenv("XDG_ACTIVATION_TOKEN", token.toUtf8()); // where Qt looks for it
}

// --- The menu

void TrayMenu::update()
{
    emit LayoutUpdated(++revision_, 0);
}

QVariantMap TrayMenu::properties(int id) const
{
    if (id == 0)
        return { { QStringLiteral("children-display"), QStringLiteral("submenu") } };
    const QVariantList entries = tray_.entries();
    if (id < 0 || id > entries.size())
        return {};
    const QVariantMap entry = entries[id - 1].toMap();
    if (entry.isEmpty())
        return { { QStringLiteral("type"), QStringLiteral("separator") } };
    QVariantMap properties{
        // An underscore would mark a key.
        { QStringLiteral("label"), entry.value(QStringLiteral("text")).toString().replace(u'_', QLatin1String("__")) },
        { QStringLiteral("enabled"), entry.value(QStringLiteral("enabled"), true).toBool() },
    };
    if (entry.contains(QStringLiteral("checked"))) {
        properties.insert(QStringLiteral("toggle-type"), QStringLiteral("checkmark"));
        properties.insert(QStringLiteral("toggle-state"), int(entry.value(QStringLiteral("checked")).toBool()));
    }
    return properties;
}

uint TrayMenu::GetLayout(int parentId, int recursionDepth, const QStringList &, TrayMenuItem &layout)
{
    layout = { parentId, properties(parentId), {} };
    if (parentId == 0 && recursionDepth != 0)
        for (int id = 1; id <= tray_.entries().size(); ++id)
            layout.children.append(QDBusVariant(QVariant::fromValue(TrayMenuItem{ id, properties(id), {} })));
    return revision_;
}

TrayMenuPropertiesList TrayMenu::GetGroupProperties(const QList<int> &ids, const QStringList &)
{
    TrayMenuPropertiesList all;
    for (int id = 0; id <= tray_.entries().size(); ++id)
        if (ids.isEmpty() || ids.contains(id))
            all.append({ id, properties(id) });
    return all;
}

QDBusVariant TrayMenu::GetProperty(int id, const QString &name)
{
    return QDBusVariant(properties(id).value(name, QString()));
}

void TrayMenu::Event(int id, const QString &eventId, const QDBusVariant &, uint)
{
    if (eventId != u"clicked" || id < 1 || id > tray_.entries().size())
        return;
    const QVariantMap entry = tray_.entries().at(id - 1).toMap();
    if (entry.isEmpty() || !entry.value(QStringLiteral("enabled"), true).toBool())
        return;
    // After the answer: it may end the program.
    QMetaObject::invokeMethod(&tray_, "chosen", Qt::QueuedConnection,
                              Q_ARG(QString, entry.value(QStringLiteral("name")).toString()));
}

QList<int> TrayMenu::EventGroup(const TrayMenuEvents &events)
{
    for (const TrayMenuEvent &event : events)
        Event(event.id, event.event, event.data, event.time);
    return {};
}

bool TrayMenu::AboutToShow(int)
{
    return false; // it is always up to date
}

QList<int> TrayMenu::AboutToShowGroup(const QList<int> &, QList<int> &idErrors)
{
    idErrors.clear();
    return {};
}

// --- On the bus

QDBusArgument &operator<<(QDBusArgument &a, const TrayPixmap &p)
{
    a.beginStructure();
    a << p.width << p.height << p.bytes;
    a.endStructure();
    return a;
}
const QDBusArgument &operator>>(const QDBusArgument &a, TrayPixmap &p)
{
    a.beginStructure();
    a >> p.width >> p.height >> p.bytes;
    a.endStructure();
    return a;
}
QDBusArgument &operator<<(QDBusArgument &a, const TrayToolTip &t)
{
    a.beginStructure();
    a << t.icon << t.pixmaps << t.title << t.text;
    a.endStructure();
    return a;
}
const QDBusArgument &operator>>(const QDBusArgument &a, TrayToolTip &t)
{
    a.beginStructure();
    a >> t.icon >> t.pixmaps >> t.title >> t.text;
    a.endStructure();
    return a;
}
QDBusArgument &operator<<(QDBusArgument &a, const TrayMenuItem &i)
{
    a.beginStructure();
    a << i.id << i.properties << i.children;
    a.endStructure();
    return a;
}
const QDBusArgument &operator>>(const QDBusArgument &a, TrayMenuItem &i)
{
    a.beginStructure();
    a >> i.id >> i.properties >> i.children;
    a.endStructure();
    return a;
}
QDBusArgument &operator<<(QDBusArgument &a, const TrayMenuProperties &p)
{
    a.beginStructure();
    a << p.id << p.properties;
    a.endStructure();
    return a;
}
const QDBusArgument &operator>>(const QDBusArgument &a, TrayMenuProperties &p)
{
    a.beginStructure();
    a >> p.id >> p.properties;
    a.endStructure();
    return a;
}
QDBusArgument &operator<<(QDBusArgument &a, const TrayMenuEvent &e)
{
    a.beginStructure();
    a << e.id << e.event << e.data << e.time;
    a.endStructure();
    return a;
}
const QDBusArgument &operator>>(const QDBusArgument &a, TrayMenuEvent &e)
{
    a.beginStructure();
    a >> e.id >> e.event >> e.data >> e.time;
    a.endStructure();
    return a;
}

} // namespace hdsp
