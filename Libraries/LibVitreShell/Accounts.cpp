// SPDX-License-Identifier: BSD-2-Clause
#include "Accounts.h"

#include "Account.h"
#include "RootDialog.h"

#include <LibVitreCore/XdgPaths.h>

#include <QCoreApplication>
#include <QDir>
#include <QMessageBox>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryFile>

#include <algorithm>

#include <grp.h>
#include <pwd.h>
#include <unistd.h>

namespace Vitre {

static QString Tr(char const* text) { return QCoreApplication::translate("Vitre::UserEntry", text); }

QString UserEntry::AdministratorGroup()
{
    for (auto const* name : { "wheel", "sudo" }) {
        if (::getgrnam(name))
            return QString::fromLatin1(name);
    }
    return {};
}

static UserEntry MakeEntry(passwd const& user)
{
    UserEntry entry { QString::fromLocal8Bit(user.pw_name), {}, QString::fromLocal8Bit(user.pw_dir), user.pw_uid == 0, user.pw_uid == ::getuid() };
    entry.name = UserName(entry.login);
    for (auto const* name : { "wheel", "sudo" }) {
        auto const* group = ::getgrnam(name);
        for (char** member = group ? group->gr_mem : nullptr; member && *member; ++member)
            entry.isAdministrator = entry.isAdministrator || entry.login == QString::fromLocal8Bit(*member);
    }
    return entry;
}

QList<UserEntry> UserEntry::All()
{
    QList<QByteArray> logins;
    ::setpwent();
    while (auto const* user = ::getpwent()) {
        // The others are for services.
        QByteArray const shell(user->pw_shell);
        if (user->pw_uid >= 1000 && user->pw_uid < 60000 && !shell.endsWith("nologin") && !shell.endsWith("/false"))
            logins << user->pw_name;
    }
    ::endpwent();
    QList<UserEntry> all;
    for (auto const& login : std::as_const(logins)) {
        if (auto const* user = ::getpwnam(login.constData()))
            all << MakeEntry(*user);
    }
    std::ranges::stable_sort(all, [](auto const& a, auto const& b) { return a.isMe && !b.isMe; });
    return all;
}

UserEntry UserEntry::Find(QString const& login)
{
    if (auto const* user = login.isEmpty() ? ::getpwuid(::getuid()) : ::getpwnam(login.toLocal8Bit().constData()))
        return MakeEntry(*user);
    auto const number = QString::number(::getuid());
    return { number, number, QDir::homePath(), false, true };
}

QString UserEntry::LoginFor(QString const& full)
{
    auto const name = full.trimmed();
    if (name.contains(QLatin1Char(':')) || name.contains(QLatin1Char(',')) || name.contains(QLatin1Char('\n')))
        return {};
    QString login;
    for (auto const letter : name.normalized(QString::NormalizationForm_D).toLower()) {
        if ((letter >= QLatin1Char('a') && letter <= QLatin1Char('z')) || letter == QLatin1Char('_') || (!login.isEmpty() && (letter.isDigit() || letter == QLatin1Char('-')) && letter.unicode() < 128))
            login += letter;
        else if (letter == QLatin1Char(' ') && !login.isEmpty())
            login += QLatin1Char('_');
    }
    return login.left(30);
}

QStringList UserEntry::Pictures()
{
    QStringList paths;
    for (auto const& directory : XdgPaths::ResourceDirs()) {
        QDir const pictures(QString::fromStdString((directory / "UserPictures").string()));
        for (auto const& file : pictures.entryInfoList({ QStringLiteral("*.png"), QStringLiteral("*.jpg"), QStringLiteral("*.bmp") }, QDir::Files, QDir::Name))
            paths << file.filePath();
        if (!paths.isEmpty())
            break;
    }
    return paths;
}

static bool RunAsRoot(QWidget* parent, QString const& purpose, QStringList const& command)
{
    if (QStandardPaths::findExecutable(command.first()).isEmpty() && !QFileInfo::exists(QStringLiteral("/usr/sbin/") + command.first())) {
        QMessageBox::warning(parent, Tr("User Accounts"), Tr("This system has no command \"%1\", which is needed for this.").arg(command.first()));
        return false;
    }
    return RootDialog::Run(parent, Tr("User Accounts"), purpose, command);
}

bool UserEntry::Create(QWidget* parent, QString const& full, bool isAdministrator)
{
    auto const name = full.trimmed();
    auto const login = LoginFor(name);
    if (login.isEmpty())
        return false;
    if (::getpwnam(login.toLatin1().constData())) {
        QMessageBox::warning(parent, Tr("User Accounts"), Tr("There is already an account with the name \"%1\". Type a different name.").arg(login));
        return false;
    }
    QStringList command { QStringLiteral("useradd"), QStringLiteral("-m"), QStringLiteral("-c"), name };
    if (isAdministrator)
        command << QStringLiteral("-G") << AdministratorGroup();
    return RunAsRoot(parent, Tr("create the account \"%1\"").arg(name), command << login);
}

bool UserEntry::Rename(QWidget* parent, QString const& wanted) const
{
    return RunAsRoot(parent, Tr("change the name of %1").arg(name), { QStringLiteral("usermod"), QStringLiteral("-c"), wanted.trimmed(), login });
}

bool UserEntry::SetAdministrator(QWidget* parent, bool is) const
{
    return RunAsRoot(parent, Tr("change what %1 may do").arg(name), { QStringLiteral("gpasswd"), is ? QStringLiteral("-a") : QStringLiteral("-d"), login, AdministratorGroup() });
}

bool UserEntry::SetPicture(QWidget* parent, QImage const& picture) const
{
    auto const wanted = picture.scaled(256, 256, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
    auto const square = wanted.copy((wanted.width() - 256) / 2, (wanted.height() - 256) / 2, 256, 256);
    if (isMe) {
        auto const path = QDir::homePath() + QStringLiteral("/.face");
        if (!square.save(path, "PNG")) {
            QMessageBox::warning(parent, Tr("User Accounts"), Tr("The picture could not be saved."));
            return false;
        }
        QFile::setPermissions(path, QFile::permissions(path) | QFile::ReadGroup | QFile::ReadOther); // for the login screen
        ShareUserPicture(); // which may not see that one
        return true;
    }
    QTemporaryFile file;
    if (!file.open() || !square.save(&file, "PNG") || !file.flush())
        return false;
    return RunAsRoot(parent, Tr("change the picture of %1").arg(name), { QStringLiteral("install"), QStringLiteral("-D"), QStringLiteral("-m"), QStringLiteral("644"), file.fileName(), QStringLiteral("/var/lib/AccountsService/icons/") + login });
}

bool UserEntry::Delete(QWidget* parent, bool withFiles) const
{
    if (isMe || login == QLatin1String("root"))
        return false;
    QStringList command { QStringLiteral("userdel") };
    if (withFiles)
        command << QStringLiteral("-r");
    return RunAsRoot(parent, Tr("delete the account of %1").arg(name), command << login);
}

bool UserEntry::SetPassword(QWidget* parent, QString const& password, QString& why) const
{
    if (password.contains(QLatin1Char('\n')))
        return false;
    // Through its input, as others can see the arguments of all programs
    auto program = RootDialog::Open(parent, Tr("User Accounts"), Tr("change the password of %1").arg(name), { QStringLiteral("sh"), QStringLiteral("-c"), QStringLiteral("echo VITRE-STARTED; exec chpasswd") });
    if (!program)
        return false;
    auto line = (login + QLatin1Char(':') + password + QLatin1Char('\n')).toUtf8();
    program->write(line);
    line.fill('x');
    program->closeWriteChannel();
    if (program->waitForFinished(15000) && program->exitCode() == 0)
        return true;
    why = QString::fromLocal8Bit(program->readAllStandardError()).trimmed();
    if (why.isEmpty())
        why = Tr("The password could not be changed.");
    return false;
}

}
