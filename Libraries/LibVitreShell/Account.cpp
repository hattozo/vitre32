// SPDX-License-Identifier: BSD-2-Clause
#include "Account.h"
#include "Banner.h"

#include <QDir>
#include <QIcon>

#include <pwd.h>
#include <unistd.h>

namespace Vitre {

QString UserName(QString const& login)
{
    auto const* user = login.isEmpty() ? ::getpwuid(::getuid()) : ::getpwnam(login.toLocal8Bit().constData());
    if (!user)
        return login.isEmpty() ? QString::number(::getuid()) : login;
    // The full name comes first in the comment field, and may be missing.
    auto const full = QString::fromLocal8Bit(user->pw_gecos).section(QLatin1Char(','), 0, 0).trimmed();
    auto const name = QString::fromLocal8Bit(user->pw_name);
    return full.isEmpty() || full.contains(QLatin1Char('&')) ? name : full;
}

QPixmap UserPicture(QString const& login)
{
    auto const* user = login.isEmpty() ? nullptr : ::getpwnam(login.toLocal8Bit().constData());
    auto const home = user ? QString::fromLocal8Bit(user->pw_dir) : QDir::homePath();
    auto const name = login.isEmpty() ? qEnvironmentVariable("USER") : login;
    for (auto const& path : { home + QStringLiteral("/.face"), QStringLiteral("/var/lib/AccountsService/icons/") + name }) {
        if (QPixmap const picture(path); !picture.isNull())
            return picture.scaled(48, 48, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation).copy(0, 0, 48, 48);
    }
    auto const own = ImportedBitmap("UserPicture");
    return own.isNull() ? QIcon::fromTheme(QStringLiteral("system-users")).pixmap(48, 48) : own;
}

}
