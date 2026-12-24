// SPDX-License-Identifier: BSD-2-Clause
#include "TimeService.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QMessageBox>

namespace Vitre {

bool AskTimeService(QWidget* parent, QString const& method, QVariantList const& arguments)
{
    auto message = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.timedate1"), QStringLiteral("/org/freedesktop/timedate1"),
        QStringLiteral("org.freedesktop.timedate1"), method);
    message.setArguments(arguments);
    message.setInteractiveAuthorizationAllowed(true);
    // Time enough to type a password
    auto const reply = QDBusConnection::systemBus().call(message, QDBus::BlockWithGui, 120000);
    if (reply.type() != QDBusMessage::ErrorMessage)
        return true;
    bool const missing = reply.errorName().endsWith(QLatin1String(".ServiceUnknown")) || reply.errorName().endsWith(QLatin1String(".Disconnected"));
    QMessageBox::warning(parent, QCoreApplication::translate("TimeService", "Date/Time Properties"),
        missing ? QCoreApplication::translate("TimeService", "This system has no service that lets programs change the clock. The administrator can change it with the date command.")
                : QCoreApplication::translate("TimeService", "The clock could not be changed.\n\n%1").arg(reply.errorMessage()));
    return false;
}

}
