// SPDX-License-Identifier: BSD-2-Clause
#include "AutoLogon.h"

#include <QCoreApplication>
#include <QProcess>

namespace Vitre {

static QString Helper() { return qEnvironmentVariable("VITRE_TEST_LOGIN_HELPER", QCoreApplication::applicationDirPath() + QStringLiteral("/SetUpLogin")); }

static QString Ask(QStringList const& question)
{
    QProcess process;
    process.start(Helper(), question);
    process.waitForFinished(3000);
    return QString::fromUtf8(process.readAllStandardOutput()).trimmed();
}

bool AutoLogon::IsPossible() { return Ask({ QStringLiteral("status") }) == QLatin1String("on"); }
QString AutoLogon::User() { return Ask({ QStringLiteral("auto-logon"), QStringLiteral("status") }); }

QStringList AutoLogon::CommandFor(QString const& user)
{
    QStringList const command { Helper(), QStringLiteral("auto-logon") };
    return user.isEmpty() ? command + QStringList { QStringLiteral("off") } : command + QStringList { QStringLiteral("on"), user };
}

}
