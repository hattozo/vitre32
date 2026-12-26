// SPDX-License-Identifier: BSD-2-Clause
#include "Issues.h"

#include "Launcher.h"
#include "MissingParts.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QPointer>
#include <QProcess>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QThreadPool>

#include <algorithm>
#include <filesystem>

namespace Vitre {

static constexpr int s_first = 20 * 1000; // milliseconds after the start
static constexpr int s_again = 10 * 60 * 1000;

static QString Output(QString const& program, QStringList const& arguments, bool* isGood = nullptr)
{
    if (isGood)
        *isGood = false;
    if (QStandardPaths::findExecutable(program).isEmpty())
        return {};
    QProcess process;
    process.setStandardInputFile(QProcess::nullDevice());
    process.start(program, arguments, QIODevice::ReadOnly);
    if (!process.waitForFinished(8000)) {
        process.kill();
        process.waitForFinished(1000);
        return {};
    }
    if (isGood)
        *isGood = process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0;
    return QString::fromUtf8(process.readAllStandardOutput());
}

QList<std::pair<QString, QString>> IssueWatcher::Kinds()
{
    return { { QStringLiteral("Firewall"), tr("Network firewall") }, { QStringLiteral("Updates"), tr("Software updates") }, { QStringLiteral("Space"), tr("Disk space") }, { QStringLiteral("Services"), tr("System services") }, { QStringLiteral("Parts"), tr("Missing software") }, { QStringLiteral("LoginScreen"), tr("Login screen") } };
}

QList<Issue> IssueWatcher::Find()
{
    QList<Issue> issues;
    // A firewall that is installed but turned off. Its rules can only be read as root,
    // so its service has to do.
    for (auto const* name : { "firewalld", "ufw", "nftables", "iptables" }) {
        auto const state = Output(QStringLiteral("systemctl"), { QStringLiteral("is-active"), QLatin1String(name) }).trimmed();
        if (state == QLatin1String("active")) {
            issues.clear();
            break;
        }
        bool const isInstalled = !QStandardPaths::findExecutable(QLatin1String(name) == QLatin1String("firewalld") ? QStringLiteral("firewall-cmd") : QStringLiteral("ufw")).isEmpty() && (QLatin1String(name) == QLatin1String("firewalld") || QLatin1String(name) == QLatin1String("ufw"));
        if (isInstalled && issues.isEmpty())
            issues << Issue { QStringLiteral("Firewall"), true, true, tr("Network firewall (Important)"), tr("%1 is installed, but turned off.").arg(QLatin1String(name)), tr("&Turn on now"), { QStringLiteral("Terminal"), QStringLiteral("-e"), QStringLiteral("sudo"), QStringLiteral("systemctl"), QStringLiteral("enable"), QStringLiteral("--now"), QLatin1String(name) }, {} };
    }
    // Only what the package manager knows already
    if (int const count = int(Output(QStringLiteral("pacman"), { QStringLiteral("-Qu") }).split(QLatin1Char('\n'), Qt::SkipEmptyParts).size()); count > 0)
        issues << Issue { QStringLiteral("Updates"), false, false, tr("Install updates"), tr("%n program(s) can be updated.", nullptr, count), tr("&View updates"), { QStringLiteral("PackageManager") }, {} };
    QStringList full;
    for (auto const& disk : QStorageInfo::mountedVolumes()) {
        bool const isReal = disk.isValid() && disk.isReady() && !disk.isReadOnly() && disk.device().startsWith("/dev/") && disk.bytesTotal() > qint64(1) << 30;
        if (isReal && disk.bytesAvailable() < std::min(disk.bytesTotal() / 20, qint64(10) << 30) && !full.contains(QString::fromUtf8(disk.device())))
            full << QString::fromUtf8(disk.device()) << disk.rootPath();
    }
    if (!full.isEmpty())
        issues << Issue { QStringLiteral("Space"), false, full[1] == QLatin1String("/"), tr("Free up disk space"), tr("The disk with \"%1\" is almost full.").arg(full[1]), tr("&Open"), { QStringLiteral("FileManager"), QStringLiteral("computer:/") }, {} };
    QStringList failed;
    for (auto const& line : Output(QStringLiteral("systemctl"), { QStringLiteral("--failed"), QStringLiteral("--plain"), QStringLiteral("--no-legend") }).split(QLatin1Char('\n'), Qt::SkipEmptyParts))
        failed << line.simplified().section(QLatin1Char(' '), 0, 0);
    if (!failed.isEmpty())
        issues << Issue { QStringLiteral("Services"), false, false, tr("Check services that stopped working"), tr("%1 could not be started.").arg(failed.mid(0, 3).join(tr(", "))), tr("&View services"), { QStringLiteral("SystemMonitor"), QStringLiteral("-t"), QStringLiteral("services") }, {} };
    if (auto const parts = MissingParts::AtStart(); !parts.isEmpty()) {
        QStringList names;
        for (auto const& id : parts) {
            if (auto const* part = MissingParts::Find(id))
                names << QCoreApplication::translate("Vitre::MissingParts", part->name);
        }
        issues << Issue { QStringLiteral("Parts"), false, false, tr("Install missing software"), tr("Some parts of the desktop need %1.").arg(names.join(tr(", "))), tr("&Install"), { QStringLiteral("MissingParts") }, {} };
    }
    // It has a copy of the artwork, which only root can renew.
    auto const formatOf = [](std::filesystem::path const& directory) {
        auto const manifest = ConfigFile::Load(directory / "Manifest.ini");
        return manifest ? manifest->GetInt("Import", "Format").value_or(0) : 0;
    };
    for (auto const* edition : { "2000", "XP", "Vista", "7" }) {
        auto const own = XdgPaths::DataHome() / "Vitre32/Windows" / edition;
        int const shared = formatOf(std::filesystem::path("/usr/local/share/Vitre32/Windows") / edition);
        if (shared == 0 || formatOf(own) <= shared)
            continue;
        issues << Issue { QStringLiteral("LoginScreen"), false, false, tr("Update the login screen"), tr("The login screen still has older artwork and sounds than this session."), tr("&Update now"),
            { QStringLiteral("Terminal"), QStringLiteral("-e"), QStringLiteral("sudo"), QCoreApplication::applicationDirPath() + QStringLiteral("/ImportWindows"), QStringLiteral("--share-newer"), QString::fromStdString(own.parent_path().string()) }, {} };
        break;
    }
    return issues;
}

QStringList IssueWatcher::Ignored()
{
    return QString::fromStdString(ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}).Get("ActionCenter", "Ignored").value_or("")).split(QLatin1Char(','), Qt::SkipEmptyParts);
}

void IssueWatcher::Ignore(QString const& id, bool isIgnored)
{
    auto ids = Ignored();
    ids.removeAll(id);
    if (isIgnored)
        ids << id;
    auto settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    settings.Set("ActionCenter", "Ignored", ids.join(QLatin1Char(',')).toStdString());
    settings.Save(XdgPaths::SettingsFile());
}

void IssueWatcher::Solve(Issue const& issue)
{
    auto command = issue.command;
    if (!issue.place.isEmpty())
        command = { QStringLiteral("FileManager"), QStringLiteral("control:/") + issue.place };
    if (command.isEmpty())
        return;
    if (!command[0].contains(QLatin1Char('/')))
        command[0].prepend(QCoreApplication::applicationDirPath() + QLatin1Char('/'));
    Launcher::Run(command);
}

IssueWatcher::IssueWatcher(QObject* parent)
    : QObject(parent)
{
    connect(&m_timer, &QTimer::timeout, this, &IssueWatcher::Refresh);
    m_timer.start(s_first);
}

void IssueWatcher::Refresh()
{
    m_timer.start(s_again);
    if (std::exchange(m_isLooking, true))
        return;
    QThreadPool::globalInstance()->start([self = QPointer(this)] {
        auto const found = Find();
        QMetaObject::invokeMethod(qApp, [self, found] {
            if (!self)
                return;
            self->m_isLooking = false;
            auto const ignored = Ignored();
            auto shown = found;
            erase_if(shown, [&](Issue const& issue) { return ignored.contains(issue.id); });
            self->m_issues = shown;
            Q_EMIT self->Changed();
        });
    });
}

}
