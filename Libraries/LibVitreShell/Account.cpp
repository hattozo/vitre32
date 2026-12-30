// SPDX-License-Identifier: BSD-2-Clause
#include "Account.h"
#include "Banner.h"

#include <LibVitreCore/XdgPaths.h>

#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QIcon>
#include <QImageReader>
#include <QSaveFile>

#include <fcntl.h>
#include <pwd.h>
#include <sys/stat.h>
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

// As in /tmp, everybody may have a file there, but not change those of others.
static QString SharedPictures()
{
    auto const test = qEnvironmentVariable("VITRE_TEST_USER_PICTURES");
    return test.isEmpty() ? QStringLiteral("/var/lib/Vitre32/Pictures") : test;
}

static QString SharedPicture(uid_t user) { return SharedPictures() + QLatin1Char('/') + QString::number(user); }

void ShareUserPicture()
{
    auto const target = SharedPicture(::getuid());
    QImageReader reader(QDir::homePath() + QStringLiteral("/.face"));
    reader.setDecideFormatFromContent(true);
    auto const picture = reader.read();
    if (picture.isNull()) {
        QFile::remove(target);
        return;
    }
    if (!QFileInfo(SharedPictures()).isWritable())
        return;
    QByteArray data;
    QBuffer buffer(&data);
    buffer.open(QIODevice::WriteOnly);
    if (!picture.scaled(256, 256, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation).save(&buffer, "PNG"))
        return;
    if (QFile now(target); now.open(QIODevice::ReadOnly) && now.readAll() == data)
        return;
    QSaveFile file(target);
    if (file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit())
        QFile::setPermissions(target, QFile::ReadOwner | QFile::WriteOwner | QFile::ReadGroup | QFile::ReadOther);
}

// Of somebody else, so nothing about it can be trusted
static QPixmap ReadShared(uid_t user)
{
    int const fd = ::open(QFile::encodeName(SharedPicture(user)).constData(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0)
        return {};
    struct stat status {};
    QFile file;
    if (::fstat(fd, &status) != 0 || !S_ISREG(status.st_mode) || status.st_uid != user || status.st_size > 8 * 1024 * 1024 || !file.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) {
        if (!file.isOpen())
            ::close(fd);
        return {};
    }
    QImageReader reader(&file);
    reader.setDecideFormatFromContent(true);
    if (auto const size = reader.size(); !size.isValid() || size.width() > 8192 || size.height() > 8192)
        return {};
    return QPixmap::fromImage(reader.read());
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
    if (QPixmap const picture(home + QStringLiteral("/.face")); !picture.isNull())
        return fitted(picture);
    if (auto const picture = user ? ReadShared(user->pw_uid) : QPixmap(); !picture.isNull())
        return fitted(picture);
    for (auto const& path : { QStringLiteral("/var/lib/AccountsService/icons/") + name }) {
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
