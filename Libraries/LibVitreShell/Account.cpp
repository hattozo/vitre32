// SPDX-License-Identifier: BSD-2-Clause
#include "Account.h"
#include "Banner.h"

#include <LibVitreCore/XdgPaths.h>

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

QPixmap PictureFrame()
{
    auto const path = XdgPaths::FindResource("Bitmaps/StartMenuFrame.png");
    if (!path)
        return {};
    auto frame = QImage(QString::fromStdString(path->string())).convertToFormat(QImage::Format_ARGB32);
    // That of Windows 7 comes from a bitmap, whose colors are already multiplied by how
    // opaque they are. Otherwise the shine would be gray.
    if (XdgPaths::IsSince("7"))
        frame.reinterpretAsFormat(QImage::Format_ARGB32_Premultiplied);
    return QPixmap::fromImage(frame);
}

QPixmap UserPicture(QString const& login, int size)
{
    auto const fitted = [size](QPixmap const& picture) {
        auto const scaled = picture.scaled(size, size, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
        return scaled.copy((scaled.width() - size) / 2, (scaled.height() - size) / 2, size, size);
    };
    auto const* user = login.isEmpty() ? nullptr : ::getpwnam(login.toLocal8Bit().constData());
    auto const home = user && user->pw_uid != ::getuid() ? QString::fromLocal8Bit(user->pw_dir) : QDir::homePath();
    auto const name = login.isEmpty() ? qEnvironmentVariable("USER") : login;
    for (auto const& path : { home + QStringLiteral("/.face"), QStringLiteral("/var/lib/AccountsService/icons/") + name }) {
        if (QPixmap const picture(path); !picture.isNull())
            return fitted(picture);
    }
    // That of Windows Vista for whoever has not chosen another
    if (auto const usual = XdgPaths::IsSince("Vista") ? XdgPaths::FindResource("UserPictures/user.png") : std::nullopt) {
        if (QPixmap const picture(QString::fromStdString(usual->string())); !picture.isNull())
            return fitted(picture);
    }
    auto const own = ImportedBitmap("UserPicture");
    return own.isNull() ? QIcon::fromTheme(QStringLiteral("system-users")).pixmap(size, size) : own;
}

}
