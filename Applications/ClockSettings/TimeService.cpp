// SPDX-License-Identifier: BSD-2-Clause
#include "TimeService.h"

#include <LibVitreShell/RootDialog.h>

#include <QCoreApplication>
#include <QDateTime>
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
    // Nothing in this session could ask for a password on its behalf.
    if (reply.errorName().endsWith(QLatin1String("InteractiveAuthorizationRequired")) || reply.errorName().endsWith(QLatin1String("AccessDenied"))) {
        QStringList command { QStringLiteral("timedatectl") };
        if (method == QLatin1String("SetTime"))
            command << QStringLiteral("set-time") << QDateTime::fromMSecsSinceEpoch(arguments.first().toLongLong() / 1000).toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
        else if (method == QLatin1String("SetTimezone"))
            command << QStringLiteral("set-timezone") << arguments.first().toString();
        else
            command << QStringLiteral("set-ntp") << (arguments.first().toBool() ? QStringLiteral("true") : QStringLiteral("false"));
        return RootDialog::Run(parent, QCoreApplication::translate("TimeService", "Date/Time Properties"), QCoreApplication::translate("TimeService", "change the clock"), command);
    }
    bool const missing = reply.errorName().endsWith(QLatin1String(".ServiceUnknown")) || reply.errorName().endsWith(QLatin1String(".Disconnected"));
    QMessageBox::warning(parent, QCoreApplication::translate("TimeService", "Date/Time Properties"),
        missing ? QCoreApplication::translate("TimeService", "This system has no service that lets programs change the clock. The administrator can change it with the date command.")
                : QCoreApplication::translate("TimeService", "The clock could not be changed.\n\n%1").arg(reply.errorMessage()));
    return false;
}

}
