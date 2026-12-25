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
    message << QStringLiteral("Vitre32") << 0u << icon << title << text << QStringList() << QVariantMap { { QStringLiteral("x-vitre32-anchor"), PlaceInTray(widget) } } << 10000;
    QDBusConnection::sessionBus().call(message, QDBus::NoBlock);
}

}
