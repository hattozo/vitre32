// SPDX-License-Identifier: BSD-2-Clause
#include "ScreenCast.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMetaType>
#include <QGuiApplication>
#include <QMenu>
#include <QScreen>

namespace Vitre32 {

// What a session's video streams are described with: a(ua{sv})
struct StreamInfo {
    uint node { 0 };
    QVariantMap properties;
};

static QDBusArgument& operator<<(QDBusArgument& argument, StreamInfo const& info)
{
    argument.beginStructure();
    argument << info.node << info.properties;
    argument.endStructure();
    return argument;
}

static QDBusArgument const& operator>>(QDBusArgument const& argument, StreamInfo& info)
{
    argument.beginStructure();
    argument >> info.node >> info.properties;
    argument.endStructure();
    return argument;
}

struct Pair {
    int first { 0 };
    int second { 0 };
};

static QDBusArgument& operator<<(QDBusArgument& argument, Pair const& pair)
{
    argument.beginStructure();
    argument << pair.first << pair.second;
    argument.endStructure();
    return argument;
}

static QDBusArgument const& operator>>(QDBusArgument const& argument, Pair& pair)
{
    argument.beginStructure();
    argument >> pair.first >> pair.second;
    argument.endStructure();
    return argument;
}

ScreenCast::ScreenCast(CaptureDisplay& display)
    : m_display(display)
{
    qDBusRegisterMetaType<StreamInfo>();
    qDBusRegisterMetaType<QList<StreamInfo>>();
    qDBusRegisterMetaType<Pair>();
}

ScreenCast::~ScreenCast() = default;

ScreenCast::Session* ScreenCast::Find(QString const& path)
{
    auto const it = m_sessions.find(path);
    return it == m_sessions.end() ? nullptr : it->second.get();
}

uint ScreenCast::CreateSession(QDBusObjectPath const&, QDBusObjectPath const& sessionPath, QString const&, QVariantMap const&, QVariantMap&)
{
    auto const path = sessionPath.path();
    if (Find(path))
        return PortalFailed;
    auto session = std::make_unique<Session>();
    session->handle = std::make_unique<PortalHandle>(path, true);
    // Not at once, as ending it deletes the sender.
    connect(session->handle.get(), &PortalHandle::CloseRequested, this, [this, path] { End(path); }, Qt::QueuedConnection);
    m_sessions.emplace(path, std::move(session));
    return PortalSuccess;
}

uint ScreenCast::SelectSources(QDBusObjectPath const&, QDBusObjectPath const& path, QString const&, QVariantMap const& options, QVariantMap&)
{
    auto* session = Find(path.path());
    if (!session)
        return PortalFailed;
    session->types = options.value(QStringLiteral("types"), uint(Monitor)).toUInt() & SourceTypes();
    if (!session->types)
        return PortalFailed;
    session->multiple = options.value(QStringLiteral("multiple")).toBool();
    session->withCursor = options.value(QStringLiteral("cursor_mode"), uint(Hidden)).toUInt() == Embedded;
    return PortalSuccess;
}

uint ScreenCast::Start(QDBusObjectPath const& handle, QDBusObjectPath const& sessionPath, QString const& appId, QString const&, QVariantMap const&, QVariantMap&)
{
    auto const path = sessionPath.path();
    auto* session = Find(path);
    if (!session || session->dialog || !session->streams.empty())
        return PortalFailed;
    setDelayedReply(true);
    session->request = message();
    session->requestHandle = std::make_unique<PortalHandle>(handle.path(), false);
    connect(session->requestHandle.get(), &PortalHandle::CloseRequested, this, [this, path] { End(path); }, Qt::QueuedConnection);

    auto const* entry = m_launcher.FindForWindow(appId);
    session->dialog = std::make_unique<SourceDialog>(m_display, m_launcher, entry ? QString::fromStdString(entry->name) : appId,
        session->types & Monitor, session->types & Window, session->multiple);
    connect(session->dialog.get(), &QDialog::finished, this, [this, path] { Chosen(path); }, Qt::QueuedConnection);
    session->dialog->show();
    session->dialog->raise();
    session->dialog->activateWindow();
    return PortalSuccess; // not sent
}

void ScreenCast::Chosen(QString const& path)
{
    auto* session = Find(path);
    if (!session || !session->dialog)
        return;
    if (session->dialog->result() == QDialog::Accepted)
        session->choices = session->dialog->Choices();
    session->dialog.reset();
    if (session->choices.empty()) {
        Answer(*session, PortalCancelled);
        return;
    }
    for (auto const& choice : session->choices) {
        auto stream = std::make_unique<Stream>(m_pipeWire, m_display, choice.isWindow, choice.id, session->withCursor);
        connect(stream.get(), &Stream::Ready, this, [this, path] { StreamReady(path); }, Qt::QueuedConnection);
        connect(stream.get(), &Stream::Stopped, this, [this, path] { End(path); }, Qt::QueuedConnection);
        session->streams.push_back(std::move(stream));
    }
}

void ScreenCast::StreamReady(QString const& path)
{
    auto* session = Find(path);
    if (!session)
        return;
    QList<StreamInfo> streams;
    for (std::size_t i = 0; i < session->streams.size(); ++i) {
        auto const& stream = *session->streams[i];
        if (!stream.Node())
            return; // the last one will bring us back here
        auto const& choice = session->choices[i];
        StreamInfo info { stream.Node(), {} };
        info.properties.insert(QStringLiteral("source_type"), uint(choice.isWindow ? Window : Monitor));
        info.properties.insert(QStringLiteral("size"), QVariant::fromValue(Pair { stream.Size().width(), stream.Size().height() }));
        for (auto const* screen : QGuiApplication::screens()) {
            if (choice.isWindow || screen->name() != choice.id)
                continue;
            // In the coordinates of the desktop, unlike the image itself.
            auto const area = screen->geometry();
            info.properties.insert(QStringLiteral("position"), QVariant::fromValue(Pair { area.x(), area.y() }));
            info.properties.insert(QStringLiteral("size"), QVariant::fromValue(Pair { area.width(), area.height() }));
        }
        streams.append(info);
    }
    Answer(*session, PortalSuccess, { { QStringLiteral("streams"), QVariant::fromValue(streams) } });
    UpdateTray();
}

void ScreenCast::Answer(Session& session, uint response, QVariantMap const& results)
{
    if (session.request.type() != QDBusMessage::MethodCallMessage)
        return;
    QDBusConnection::sessionBus().send(session.request.createReply({ response, results }));
    session.request = {};
    session.requestHandle.reset();
}

void ScreenCast::End(QString const& path)
{
    auto const it = m_sessions.find(path);
    if (it == m_sessions.end())
        return;
    Answer(*it->second, PortalFailed);
    it->second->handle->AnnounceClosed();
    m_sessions.erase(it);
    UpdateTray();
}

// Nobody should be watched without noticing.
void ScreenCast::UpdateTray()
{
    bool active = false;
    for (auto const& [path, session] : m_sessions)
        active = active || !session->streams.empty();
    if (!active) {
        m_tray.reset();
        return;
    }
    if (m_tray)
        return;
    m_tray = std::make_unique<QSystemTrayIcon>(QIcon::fromTheme(QStringLiteral("video-display")));
    m_tray->setToolTip(tr("Your screen is being shared"));
    auto* menu = new QMenu;
    connect(m_tray.get(), &QObject::destroyed, menu, &QObject::deleteLater);
    connect(menu->addAction(tr("Stop Sharing")), &QAction::triggered, this, [this] {
        QStringList paths;
        for (auto const& [path, session] : m_sessions) {
            if (!session->streams.empty())
                paths.append(path);
        }
        for (auto const& path : paths)
            End(path); }, Qt::QueuedConnection);
    m_tray->setContextMenu(menu);
    m_tray->show();
}

}

Q_DECLARE_METATYPE(Vitre32::StreamInfo)
Q_DECLARE_METATYPE(Vitre32::Pair)

