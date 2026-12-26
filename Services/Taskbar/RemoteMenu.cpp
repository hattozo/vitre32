// SPDX-License-Identifier: BSD-2-Clause
#include "RemoteMenu.h"
#include "Look.h"

#include <QActionGroup>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#include <QDateTime>
#include <QPixmap>
#include <QPointer>
#include <QScreen>

namespace Vitre {

static QString const s_interface = QStringLiteral("com.canonical.dbusmenu");
static constexpr int s_timeout = 3000; // milliseconds
static constexpr int s_maximumDepth = 16;

RemoteMenu::RemoteMenu(QString service, QString path, QWidget* parent)
    : QMenu(parent)
    , m_service(std::move(service))
    , m_path(std::move(path))
{
    connect(this, &QMenu::aboutToHide, this, [this] {
        SendEvent(0, "closed");
        // After the click that closed it has been handled.
        deleteLater();
    });
}

void RemoteMenu::Popup(QString const& service, QString const& path, QPoint corner, QWidget* parent)
{
    auto* menu = new RemoteMenu(service, path, parent);
    auto const show = [menu, corner, parent] {
        menu->Load(0, [menu, corner, parent](Node const& root) {
            menu->Fill(*menu, root);
            if (menu->isEmpty()) {
                menu->deleteLater();
                return;
            }
            menu->SendEvent(0, "opened");
            auto const size = menu->sizeHint();
            if (!HasSevenLook()) {
                menu->popup(BesideTaskbar(*parent, corner, size, true));
                return;
            }
            // At the pointer, and above it if there is no room below
            auto const screen = parent->screen()->geometry();
            menu->popup({ std::max(screen.left(), std::min(corner.x(), screen.right() + 1 - size.width())),
                corner.y() + size.height() > screen.bottom() + 1 ? std::max(screen.top(), corner.y() - size.height()) : corner.y() });
        });
    };
    // Some programs build their menu only now, and answer when that is done.
    auto call = QDBusMessage::createMethodCall(service, path, s_interface, QStringLiteral("AboutToShow"));
    call << 0;
    auto* watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call, s_timeout), menu);
    connect(watcher, &QDBusPendingCallWatcher::finished, menu, [watcher, show] {
        watcher->deleteLater();
        show();
    });
}

RemoteMenu::Node RemoteMenu::ReadNode(QVariant const& value, int depth)
{
    Node node;
    if (!value.canConvert<QDBusArgument>())
        return node;
    auto const argument = value.value<QDBusArgument>();
    if (argument.currentSignature() != QLatin1String("(ia{sv}av)"))
        return node;
    argument.beginStructure();
    argument >> node.id >> node.properties;
    argument.beginArray();
    while (!argument.atEnd()) {
        QDBusVariant child;
        argument >> child;
        if (depth < s_maximumDepth)
            node.children << ReadNode(child.variant(), depth + 1);
    }
    argument.endArray();
    argument.endStructure();
    return node;
}

void RemoteMenu::Load(int id, std::function<void(Node const&)> done)
{
    auto call = QDBusMessage::createMethodCall(m_service, m_path, s_interface, QStringLiteral("GetLayout"));
    call << id << -1 << QStringList();
    auto* watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call, s_timeout), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [watcher, done = std::move(done)] {
        watcher->deleteLater();
        // The revision number, then the item.
        auto const arguments = watcher->reply().arguments();
        done(watcher->isError() || arguments.size() < 2 ? Node {} : ReadNode(arguments.at(1), 0));
    });
}

void RemoteMenu::SendEvent(int id, char const* type)
{
    auto call = QDBusMessage::createMethodCall(m_service, m_path, s_interface, QStringLiteral("Event"));
    call << id << QString::fromLatin1(type) << QVariant::fromValue(QDBusVariant(QString())) << uint(QDateTime::currentSecsSinceEpoch());
    QDBusConnection::sessionBus().send(call);
}

// "_File" marks a shortcut like Qt's "&File", and "__" is an underscore.
static QString Label(QString const& text)
{
    QString result;
    for (int i = 0; i < text.size(); ++i) {
        if (text[i] == QLatin1Char('&')) {
            result += QLatin1String("&&");
        } else if (text[i] == QLatin1Char('_')) {
            if (i + 1 < text.size() && text[i + 1] == QLatin1Char('_')) {
                result += QLatin1Char('_');
                ++i;
            } else {
                result += QLatin1Char('&');
            }
        } else {
            result += text[i];
        }
    }
    return result;
}

void RemoteMenu::Fill(QMenu& menu, Node const& node)
{
    QActionGroup* radios = nullptr;
    for (auto const& child : node.children) {
        auto const& values = child.properties;
        if (!values.value(QStringLiteral("visible"), true).toBool())
            continue;
        if (values.value(QStringLiteral("type")).toString() == QLatin1String("separator")) {
            menu.addSeparator();
            radios = nullptr;
            continue;
        }
        auto const label = Label(values.value(QStringLiteral("label")).toString());
        QIcon icon;
        if (QPixmap pixmap; pixmap.loadFromData(values.value(QStringLiteral("icon-data")).toByteArray()))
            icon = QIcon(pixmap);
        if (auto const name = values.value(QStringLiteral("icon-name")).toString(); icon.isNull() && !name.isEmpty())
            icon = QIcon::fromTheme(name);

        QAction* action = nullptr;
        if (!child.children.isEmpty() || values.value(QStringLiteral("children-display")).toString() == QLatin1String("submenu")) {
            auto* submenu = menu.addMenu(icon, label);
            Fill(*submenu, child);
            PrepareSubmenu(*submenu, child.id);
            action = submenu->menuAction();
        } else {
            action = menu.addAction(icon, label);
            connect(action, &QAction::triggered, this, [this, id = child.id] { SendEvent(id, "clicked"); });
        }
        action->setEnabled(values.value(QStringLiteral("enabled"), true).toBool());
        if (auto const toggle = values.value(QStringLiteral("toggle-type")).toString(); !toggle.isEmpty()) {
            action->setCheckable(true);
            action->setChecked(values.value(QStringLiteral("toggle-state")).toInt() == 1);
            if (toggle == QLatin1String("radio")) {
                if (!radios)
                    radios = new QActionGroup(&menu);
                radios->addAction(action);
            }
        }
    }
}

void RemoteMenu::PrepareSubmenu(QMenu& submenu, int id)
{
    connect(&submenu, &QMenu::aboutToShow, this, [this, id, submenu = QPointer<QMenu>(&submenu)] {
        auto call = QDBusMessage::createMethodCall(m_service, m_path, s_interface, QStringLiteral("AboutToShow"));
        call << id;
        auto* watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call, s_timeout), this);
        connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, id, submenu, watcher] {
            watcher->deleteLater();
            QDBusPendingReply<bool> const needsUpdate = *watcher;
            if (!needsUpdate.isValid() || !needsUpdate.value())
                return;
            Load(id, [this, submenu](Node const& node) {
                if (!submenu || node.children.isEmpty())
                    return;
                submenu->clear();
                Fill(*submenu, node);
            });
        });
        SendEvent(id, "opened");
    });
    connect(&submenu, &QMenu::aboutToHide, this, [this, id] { SendEvent(id, "closed"); });
}

}
