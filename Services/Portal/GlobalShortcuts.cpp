// SPDX-License-Identifier: BSD-2-Clause
#include "GlobalShortcuts.h"

#include <LibVitre32Core/ConfigFile.h>
#include <LibVitre32Core/XdgPaths.h>

#include <QDBusConnection>
#include <QDBusMetaType>
#include <QUrl>

namespace Vitre32 {

QDBusArgument& operator<<(QDBusArgument& argument, PortalShortcut const& shortcut)
{
    argument.beginStructure();
    argument << shortcut.id << shortcut.properties;
    argument.endStructure();
    return argument;
}

QDBusArgument const& operator>>(QDBusArgument const& argument, PortalShortcut& shortcut)
{
    argument.beginStructure();
    argument >> shortcut.id >> shortcut.properties;
    argument.endStructure();
    return argument;
}

static std::filesystem::path StoragePath() { return XdgPaths::SettingsFile().parent_path() / "Shortcuts.ini"; }
// Programs choose these, and could otherwise break the file.
static std::string Encoded(QString const& text) { return QUrl::toPercentEncoding(text.isEmpty() ? QStringLiteral("unknown") : text).toStdString(); }

GlobalShortcuts::GlobalShortcuts(QObject& portal)
    : QDBusAbstractAdaptor(&portal)
{
    qDBusRegisterMetaType<PortalShortcut>();
    qDBusRegisterMetaType<QList<PortalShortcut>>();
    connect(&m_shell, &ShellClient::KeyChanged, this, [this](int grab, bool pressed, uint time) {
        for (auto const& [path, session] : m_sessions) {
            for (auto const& shortcut : session->shortcuts) {
                if (shortcut.grab != grab)
                    continue;
                QDBusObjectPath const object(path);
                if (pressed)
                    Q_EMIT Activated(object, shortcut.id, time, {});
                else
                    Q_EMIT Deactivated(object, shortcut.id, time, {});
                return;
            }
        }
    });
}

GlobalShortcuts::~GlobalShortcuts() = default;

GlobalShortcuts::Session* GlobalShortcuts::Find(QString const& path)
{
    auto const it = m_sessions.find(path);
    return it == m_sessions.end() ? nullptr : it->second.get();
}

QList<PortalShortcut> GlobalShortcuts::Describe(QList<Shortcut> const& shortcuts)
{
    QList<PortalShortcut> list;
    for (auto const& shortcut : shortcuts) {
        list.append({ shortcut.id,
            { { QStringLiteral("description"), shortcut.description }, { QStringLiteral("trigger_description"), shortcut.key.ForUser() } } });
    }
    return list;
}

uint GlobalShortcuts::CreateSession(QDBusObjectPath const&, QDBusObjectPath const& sessionPath, QString const& appId, QVariantMap const&, QVariantMap&)
{
    auto const path = sessionPath.path();
    if (Find(path))
        return PortalFailed;
    auto session = std::make_unique<Session>();
    session->appId = appId;
    session->handle = std::make_unique<PortalHandle>(path, true);
    connect(session->handle.get(), &PortalHandle::CloseRequested, this, [this, path] { End(path); }, Qt::QueuedConnection);
    m_sessions.emplace(path, std::move(session));
    return PortalSuccess;
}

uint GlobalShortcuts::BindShortcuts(QDBusObjectPath const& handle, QDBusObjectPath const& sessionPath, QList<PortalShortcut> const& wanted, QString const&, QVariantMap const&,
    QDBusMessage const& message, QVariantMap& results)
{
    auto const path = sessionPath.path();
    auto* session = Find(path);
    if (!session || session->dialog)
        return PortalFailed;

    auto const stored = ConfigFile::Load(StoragePath()).value_or(ConfigFile {});
    bool known = !wanted.isEmpty();
    session->asked.clear();
    for (auto const& entry : wanted) {
        Shortcut shortcut { entry.id, entry.properties.value(QStringLiteral("description")).toString(), {} };
        if (shortcut.description.isEmpty())
            shortcut.description = shortcut.id;
        if (auto const key = stored.Get(Encoded(session->appId), Encoded(shortcut.id))) {
            shortcut.key = ShortcutKey::Parse(QString::fromStdString(*key)); // none, if the user wanted that
        } else {
            known = false;
            shortcut.key = ShortcutKey::Parse(entry.properties.value(QStringLiteral("preferred_trigger")).toString());
        }
        session->asked << shortcut;
    }
    if (known || wanted.isEmpty()) {
        // The user has agreed to all of them before.
        Bind(*session, session->asked);
        results.insert(QStringLiteral("shortcuts"), QVariant::fromValue(Describe(session->shortcuts)));
        return PortalSuccess;
    }
    message.setDelayedReply(true);
    session->request = message;
    session->requestHandle = std::make_unique<PortalHandle>(handle.path(), false);
    connect(session->requestHandle.get(), &PortalHandle::CloseRequested, this, [this, path] {
        if (auto* s = Find(path); s && s->dialog)
            s->dialog->reject();
    }, Qt::QueuedConnection);
    Ask(path);
    return PortalSuccess; // not sent
}

uint GlobalShortcuts::ListShortcuts(QDBusObjectPath const&, QDBusObjectPath const& sessionPath, QVariantMap& results)
{
    auto const* session = Find(sessionPath.path());
    if (!session)
        return PortalFailed;
    results.insert(QStringLiteral("shortcuts"), QVariant::fromValue(Describe(session->shortcuts)));
    return PortalSuccess;
}

void GlobalShortcuts::ConfigureShortcuts(QDBusObjectPath const& sessionPath, QString const&, QVariantMap const&)
{
    auto* session = Find(sessionPath.path());
    if (!session || session->shortcuts.isEmpty())
        return;
    if (!session->dialog) {
        session->asked = session->shortcuts;
        Ask(sessionPath.path());
        return;
    }
    session->dialog->raise();
    session->dialog->activateWindow();
}

void GlobalShortcuts::Ask(QString const& path)
{
    auto* session = Find(path);
    // The old keys must reach the window that changes them.
    for (auto const& shortcut : session->shortcuts)
        m_shell.UngrabKey(shortcut.grab);
    auto const* entry = m_launcher.FindForWindow(session->appId);
    QList<ShortcutDialog::Entry> entries;
    for (auto const& shortcut : session->asked)
        entries.append({ shortcut.description, shortcut.key });
    session->dialog = std::make_unique<ShortcutDialog>(entry ? QString::fromStdString(entry->name) : session->appId, entries);
    connect(session->dialog.get(), &QDialog::finished, this, [this, path] { Answered(path); }, Qt::QueuedConnection);
    session->dialog->show();
    session->dialog->raise();
    session->dialog->activateWindow();
}

void GlobalShortcuts::Answered(QString const& path)
{
    auto* session = Find(path);
    if (!session || !session->dialog)
        return;
    bool const accepted = session->dialog->result() == QDialog::Accepted;
    auto const keys = session->dialog->Keys();
    session->dialog.reset();
    if (!accepted) {
        Bind(*session, QList<Shortcut>(session->shortcuts)); // as before
        Reply(*session, PortalCancelled);
        return;
    }
    auto stored = ConfigFile::Load(StoragePath()).value_or(ConfigFile {});
    for (int i = 0; i < keys.size(); ++i) {
        session->asked[i].key = keys[i];
        stored.Set(Encoded(session->appId), Encoded(session->asked[i].id), keys[i].ToString().toStdString());
    }
    stored.Save(StoragePath());
    Bind(*session, session->asked);
    if (session->request.type() == QDBusMessage::MethodCallMessage)
        Reply(*session, PortalSuccess);
    else
        Q_EMIT ShortcutsChanged(QDBusObjectPath(path), Describe(session->shortcuts));
}

void GlobalShortcuts::Bind(Session& session, QList<Shortcut> const& shortcuts)
{
    for (auto const& shortcut : session.shortcuts)
        m_shell.UngrabKey(shortcut.grab);
    session.shortcuts = shortcuts;
    for (auto& shortcut : session.shortcuts) {
        shortcut.grab = m_nextGrab++;
        if (shortcut.key.IsValid())
            m_shell.GrabKey(shortcut.grab, shortcut.key.modifiers, shortcut.key.keysym);
    }
}

void GlobalShortcuts::Reply(Session& session, uint response)
{
    if (session.request.type() != QDBusMessage::MethodCallMessage)
        return;
    QVariantMap results;
    if (response == PortalSuccess)
        results.insert(QStringLiteral("shortcuts"), QVariant::fromValue(Describe(session.shortcuts)));
    QDBusConnection::sessionBus().send(session.request.createReply({ response, results }));
    session.request = {};
    session.requestHandle.reset();
}

void GlobalShortcuts::End(QString const& path)
{
    auto const it = m_sessions.find(path);
    if (it == m_sessions.end())
        return;
    Bind(*it->second, {});
    Reply(*it->second, PortalFailed);
    it->second->handle->AnnounceClosed();
    m_sessions.erase(it);
}

}
