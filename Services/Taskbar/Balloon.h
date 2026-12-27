// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QDBusConnection>
#include <QDBusMessage>
#include <QVariantMap>
#include <QWidget>

namespace Vitre {

// Tells the user something with a balloon, and goes on at once.
// In Windows XP, its tail points to the widget.
inline int PlaceInTray(QWidget const& widget) { return widget.window()->width() - widget.mapTo(widget.window(), QPoint(widget.width() / 2, 0)).x(); }

inline void ShowBalloon(QWidget const& widget, QString const& icon, QString const& title, QString const& text)
{
    auto message = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("/org/freedesktop/Notifications"), QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("Notify"));
    // One in the box with the hidden icons comes to the tray for it.
    auto const id = widget.property("vitreTrayId").toString();
    auto const hints = id.isEmpty() ? QVariantMap { { QStringLiteral("x-vitre32-anchor"), PlaceInTray(widget) } } : QVariantMap {};
    message << (id.isEmpty() ? QStringLiteral("Vitre32") : id) << 0u << icon << title << text << QStringList() << hints << 10000;
    QDBusConnection::sessionBus().call(message, QDBus::NoBlock);
}

}
