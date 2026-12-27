// SPDX-License-Identifier: BSD-2-Clause
#include "StatusNotifier.h"

#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QImage>
#include <QPixmap>
#include <QtEndian>

#include <cstring>

namespace Vitre {

static QString const s_watcherService = QStringLiteral("org.kde.StatusNotifierWatcher");
static QString const s_watcherPath = QStringLiteral("/StatusNotifierWatcher");
static QString const s_itemInterface = QStringLiteral("org.kde.StatusNotifierItem");
static QString const s_properties = QStringLiteral("org.freedesktop.DBus.Properties");
static constexpr int s_timeout = 5000; // milliseconds

StatusNotifierWatcher::StatusNotifierWatcher(QObject* parent)
    : QObject(parent)
{
    m_services.setConnection(QDBusConnection::sessionBus());
    m_services.setWatchMode(QDBusServiceWatcher::WatchForUnregistration);
    connect(&m_services, &QDBusServiceWatcher::serviceUnregistered, this, &StatusNotifierWatcher::ServiceGone);
}

void StatusNotifierWatcher::RegisterStatusNotifierItem(QString const& serviceOrPath)
{
    // Ayatana's library sends a path, and the others a service name.
    bool const isPath = serviceOrPath.startsWith(QLatin1Char('/'));
    auto const service = isPath ? message().service() : serviceOrPath;
    auto const id = service + (isPath ? serviceOrPath : QStringLiteral("/StatusNotifierItem"));
    if (service.isEmpty() || m_items.contains(id))
        return;
    m_items << id;
    m_services.addWatchedService(service);
    Q_EMIT StatusNotifierItemRegistered(id);
}

void StatusNotifierWatcher::RegisterStatusNotifierHost(QString const& service)
{
    if (service.isEmpty() || m_hosts.contains(service))
        return;
    m_hosts << service;
    m_services.addWatchedService(service);
    Q_EMIT StatusNotifierHostRegistered();
}

void StatusNotifierWatcher::ServiceGone(QString const& service)
{
    m_services.removeWatchedService(service);
    if (m_hosts.removeAll(service))
        Q_EMIT StatusNotifierHostUnregistered();
    for (auto const& id : QStringList(m_items)) {
        if (id.section(QLatin1Char('/'), 0, 0) == service) {
            m_items.removeAll(id);
            Q_EMIT StatusNotifierItemUnregistered(id);
        }
    }
}

// Icons come as a list of (width, height, big-endian ARGB) in several sizes.
static QIcon ReadPixmaps(QVariant const& value)
{
    QIcon icon;
    if (!value.canConvert<QDBusArgument>())
        return icon;
    auto const argument = value.value<QDBusArgument>();
    if (argument.currentSignature() != QLatin1String("a(iiay)"))
        return icon;
    argument.beginArray();
    while (!argument.atEnd()) {
        int width = 0;
        int height = 0;
        QByteArray bytes;
        argument.beginStructure();
        argument >> width >> height >> bytes;
        argument.endStructure();
        if (width <= 0 || height <= 0 || width > 1024 || height > 1024 || bytes.size() != qsizetype(width) * height * 4)
            continue;
        QImage image(width, height, QImage::Format_ARGB32);
        for (int y = 0; y < height; ++y)
            qFromBigEndian<quint32>(bytes.constData() + qsizetype(y) * width * 4, width, image.scanLine(y));
        icon.addPixmap(QPixmap::fromImage(image));
    }
    argument.endArray();
    return icon;
}

// Programs may bring a directory with their icons.
static QIcon ReadNamed(QString const& name, QString const& directory)
{
    if (name.isEmpty())
        return {};
    if (name.startsWith(QLatin1Char('/')))
        return QFileInfo::exists(name) ? QIcon(name) : QIcon();
    if (!directory.isEmpty() && QDir::isAbsolutePath(directory)) {
        QIcon icon;
        QDirIterator files(directory, { name + QStringLiteral(".png"), name + QStringLiteral(".svg"), name + QStringLiteral(".xpm") },
            QDir::Files, QDirIterator::Subdirectories);
        while (files.hasNext())
            icon.addFile(files.next());
        if (!icon.isNull())
            return icon;
    }
    return QIcon::fromTheme(name);
}

static QString ReadToolTip(QVariant const& value)
{
    if (!value.canConvert<QDBusArgument>())
        return {};
    auto const argument = value.value<QDBusArgument>();
    if (argument.currentSignature() != QLatin1String("(sa(iiay)ss)"))
        return {};
    QString iconName;
    QString title;
    QString text;
    argument.beginStructure();
    argument >> iconName;
    argument.beginArray();
    while (!argument.atEnd()) {
        int width = 0;
        int height = 0;
        QByteArray bytes;
        argument.beginStructure();
        argument >> width >> height >> bytes;
        argument.endStructure();
    }
    argument.endArray();
    argument >> title >> text;
    argument.endStructure();
    if (title.isEmpty() || text.isEmpty())
        return title + text;
    return title + QLatin1Char('\n') + text;
}

TrayItem::TrayItem(QString id, QObject* parent)
    : QObject(parent)
    , m_id(std::move(id))
    , m_service(m_id.section(QLatin1Char('/'), 0, 0))
    , m_path(m_id.mid(m_service.size()))
{
    auto bus = QDBusConnection::sessionBus();
    for (auto const* signal : { "NewIcon", "NewAttentionIcon", "NewOverlayIcon", "NewToolTip", "NewTitle", "NewStatus", "NewMenu", "NewIconThemePath" })
        bus.connect(m_service, m_path, s_itemInterface, QLatin1String(signal), this, SLOT(Reload()));
    Reload();
}

void TrayItem::Reload()
{
    auto call = QDBusMessage::createMethodCall(m_service, m_path, s_properties, QStringLiteral("GetAll"));
    call << s_itemInterface;
    auto* watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call, s_timeout), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher] {
        watcher->deleteLater();
        QDBusPendingReply<QVariantMap> const reply = *watcher;
        if (reply.isValid())
            Apply(reply.value());
    });
}

void TrayItem::Apply(QVariantMap const& values)
{
    auto const text = [&](char const* name) { return values.value(QLatin1String(name)).toString(); };
    auto const directory = text("IconThemePath");
    auto const icon = [&](char const* name, char const* pixmap) {
        auto const named = ReadNamed(text(name), directory);
        return named.isNull() ? ReadPixmaps(values.value(QLatin1String(pixmap))) : named;
    };
    auto const status = text("Status");
    m_passive = status == QLatin1String("Passive");
    QIcon found;
    // Qt puts the picture of the message there, while in Windows the program keeps its own.
    if (status == QLatin1String("NeedsAttention") && !text("AttentionIconName").startsWith(QLatin1String("dialog-")))
        found = icon("AttentionIconName", "AttentionIconPixmap");
    if (found.isNull())
        found = icon("IconName", "IconPixmap");
    m_icon = found.isNull() ? QIcon::fromTheme(QStringLiteral("application-x-executable")) : found;

    m_program = text("Id");
    m_toolTip = ReadToolTip(values.value(QStringLiteral("ToolTip")));
    if (m_toolTip.isEmpty())
        m_toolTip = text("Title");
    if (m_toolTip.isEmpty())
        m_toolTip = text("Id");
    m_menu = values.value(QStringLiteral("Menu")).value<QDBusObjectPath>().path();
    if (m_menu == QLatin1String("/") || m_menu == QLatin1String("/NO_DBUSMENU"))
        m_menu.clear();
    m_isMenu = values.value(QStringLiteral("ItemIsMenu")).toBool();
    m_loaded = true;
    if (!m_process)
        m_process = QDBusConnection::sessionBus().interface()->servicePid(m_service).value(); // the bus itself always answers
    Q_EMIT Changed();
}

void TrayItem::Call(char const* method, QVariantList const& arguments, QPoint position, bool showMenuOnError)
{
    auto call = QDBusMessage::createMethodCall(m_service, m_path, s_itemInterface, QLatin1String(method));
    call.setArguments(arguments);
    auto* watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call, s_timeout), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, position, showMenuOnError] {
        watcher->deleteLater();
        // Not after a timeout: the user has long moved on.
        if (showMenuOnError && watcher->isError() && watcher->error().type() != QDBusError::NoReply && !m_menu.isEmpty())
            Q_EMIT MenuRequested(m_service, m_menu, position);
    });
}

void TrayItem::Activate(QPoint position)
{
    if (m_isMenu)
        ShowMenu(position);
    else
        Call("Activate", { position.x(), position.y() }, position, true);
}

void TrayItem::SecondaryActivate(QPoint position) { Call("SecondaryActivate", { position.x(), position.y() }); }

void TrayItem::Scroll(int delta, Qt::Orientation orientation)
{
    Call("Scroll", { delta, orientation == Qt::Horizontal ? QStringLiteral("horizontal") : QStringLiteral("vertical") });
}

void TrayItem::ShowMenu(QPoint position)
{
    if (m_menu.isEmpty())
        Call("ContextMenu", { position.x(), position.y() });
    else
        Q_EMIT MenuRequested(m_service, m_menu, position);
}

StatusNotifierHost& StatusNotifierHost::Instance()
{
    static auto* const host = new StatusNotifierHost(qApp);
    return *host;
}

StatusNotifierHost::StatusNotifierHost(QObject* parent)
    : QObject(parent)
{
    auto bus = QDBusConnection::sessionBus();
    if (!bus.isConnected())
        return;
    // Both sides talk over the bus, no matter which program is the watcher.
    auto* owner = new QDBusServiceWatcher(s_watcherService, bus, QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(owner, &QDBusServiceWatcher::serviceOwnerChanged, this, &StatusNotifierHost::WatcherChanged);
    bus.connect(s_watcherService, s_watcherPath, s_watcherService, QStringLiteral("StatusNotifierItemRegistered"), this, SLOT(Add(QString)));
    bus.connect(s_watcherService, s_watcherPath, s_watcherService, QStringLiteral("StatusNotifierItemUnregistered"), this, SLOT(Remove(QString)));

    bus.registerObject(s_watcherPath, &m_watcher, QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals | QDBusConnection::ExportAllProperties);
    // A nested session must not take over the tray of the desktop around it.
    bus.interface()->registerService(s_watcherService,
        qEnvironmentVariableIsSet("VITRE_NESTED") ? QDBusConnectionInterface::DontQueueService : QDBusConnectionInterface::QueueService);
    WatcherChanged();
}

void StatusNotifierHost::WatcherChanged()
{
    while (!m_items.isEmpty())
        Remove(m_items.first()->Id());
    auto bus = QDBusConnection::sessionBus();
    auto call = QDBusMessage::createMethodCall(s_watcherService, s_watcherPath, s_watcherService, QStringLiteral("RegisterStatusNotifierHost"));
    call << bus.baseService();
    bus.asyncCall(call);
    auto get = QDBusMessage::createMethodCall(s_watcherService, s_watcherPath, s_properties, QStringLiteral("Get"));
    get << s_watcherService << QStringLiteral("RegisteredStatusNotifierItems");
    auto* watcher = new QDBusPendingCallWatcher(bus.asyncCall(get, s_timeout), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher] {
        watcher->deleteLater();
        QDBusPendingReply<QDBusVariant> const reply = *watcher;
        if (!reply.isValid())
            return;
        for (auto const& id : reply.value().variant().toStringList())
            Add(id);
    });
}

void StatusNotifierHost::Add(QString const& id)
{
    for (auto const* item : m_items) {
        if (item->Id() == id)
            return;
    }
    auto* item = new TrayItem(id, this);
    m_items << item;
    Q_EMIT ItemAdded(item);
}

void StatusNotifierHost::Remove(QString const& id)
{
    for (auto* item : QList<TrayItem*>(m_items)) {
        if (item->Id() != id)
            continue;
        m_items.removeOne(item);
        Q_EMIT ItemRemoved(item);
        item->deleteLater();
    }
}

}
