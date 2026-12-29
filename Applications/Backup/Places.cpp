// SPDX-License-Identifier: BSD-2-Clause
#include "Places.h"
#include "WizardFrame.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/Phrases.h>
#include <LibVitreShell/RootDialog.h>

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QProcess>
#include <QStandardPaths>
#include <QStorageInfo>

#include <algorithm>
#include <unistd.h>

namespace Vitre {

static auto const Tr = BackupText;

Backup::Location Destination::Location() const
{
    auto location = Backup::Location::Of(root.toStdString());
    location.name = name.toStdString();
    return location;
}

// Of the disk that a device is a part of, from /sys
static QByteArray AboutDisk(QByteArray const& device, char const* what)
{
    auto const name = QFileInfo(QString::fromLocal8Bit(device)).canonicalFilePath().section(QLatin1Char('/'), -1);
    QDir const partition(QFileInfo(QStringLiteral("/sys/class/block/") + name).canonicalFilePath());
    for (auto const& place : { partition.filePath(QLatin1String(what)), partition.filePath(QStringLiteral("../") + QLatin1String(what)) }) {
        if (QFile file(place); file.open(QIODevice::ReadOnly))
            return file.readAll().trimmed();
    }
    return {};
}
static QString DiskOf(QByteArray const& device)
{
    auto const path = QFileInfo(QStringLiteral("/sys/class/block/") + QFileInfo(QString::fromLocal8Bit(device)).canonicalFilePath().section(QLatin1Char('/'), -1)).canonicalFilePath();
    return QFileInfo(path + QStringLiteral("/partition")).exists() ? path.section(QLatin1Char('/'), -2, -2) : path.section(QLatin1Char('/'), -1);
}

std::vector<Destination> Destinations()
{
    std::vector<Destination> found;
    QStringList devices;
    auto const system = QStorageInfo::root().device();
    auto const home = QStorageInfo(QDir::homePath()).device();
    for (auto const& volume : QStorageInfo::mountedVolumes()) {
        auto const root = volume.rootPath();
        bool const isElsewhere = root.startsWith(QLatin1String("/run/media/")) || root.startsWith(QLatin1String("/media/")) || root.startsWith(QLatin1String("/mnt/")) || root == QLatin1String("/mnt");
        if (!volume.device().startsWith("/dev/") || volume.device().startsWith("/dev/loop") || volume.device() == system || volume.device() == home || volume.isReadOnly() || devices.contains(QString::fromLocal8Bit(volume.device())))
            continue;
        if (!isElsewhere && (root.startsWith(QLatin1String("/boot")) || root.startsWith(QLatin1String("/efi")) || root.startsWith(QLatin1String("/var")) || root.startsWith(QLatin1String("/usr")) || root.startsWith(QLatin1String("/home")) || root.startsWith(QLatin1String("/tmp"))))
            continue;
        // On a drive with permissions, somebody may have a folder of their own.
        QString place;
        for (auto const& one : { root, root + QStringLiteral("/Vitre32 Backup"), root + QLatin1Char('/') + QDir::home().dirName() }) {
            if (::access(QFile::encodeName(one).constData(), W_OK) == 0) {
                place = one.endsWith(QLatin1String("Vitre32 Backup")) ? root : one;
                break;
            }
        }
        if (place.isEmpty())
            continue;
        devices << QString::fromLocal8Bit(volume.device());
        Destination one;
        bool const isRemovable = AboutDisk(volume.device(), "removable") == "1" || QFileInfo(QStringLiteral("/sys/class/block/") + DiskOf(volume.device())).canonicalFilePath().contains(QLatin1String("/usb"));
        auto const label = volume.name().isEmpty() ? (isRemovable ? Tr("Removable Disk") : Tr("Local Disk")) : volume.name();
        one.name = QStringLiteral("%1 (%2)").arg(label, root);
        one.icon = QIcon::fromTheme(isRemovable ? QStringLiteral("drive-removable-media") : QStringLiteral("drive-harddisk"), QIcon::fromTheme(QStringLiteral("drive-harddisk")));
        one.root = place;
        one.type = QString::fromLocal8Bit(volume.fileSystemType());
        one.free = volume.bytesAvailable();
        one.all = volume.bytesTotal();
        one.isRemovable = isRemovable;
        found.push_back(one);
    }
    std::ranges::stable_sort(found, [](Destination const& a, Destination const& b) { return std::pair(!a.isRemovable, -a.free) < std::pair(!b.isRemovable, -b.free); });
    return found;
}

QString SizeText(qint64 bytes)
{
    double const size = double(bytes);
    QLocale const locale;
    if (size >= 1LL << 40)
        return Tr("%1 TB").arg(locale.toString(size / (1LL << 40), 'f', 2));
    if (size >= 1 << 30)
        return Tr("%1 GB").arg(locale.toString(size / (1 << 30), 'f', 2));
    if (size >= 1 << 20)
        return Tr("%1 MB").arg(locale.toString(size / (1 << 20), 'f', 2));
    return Tr("%1 KB").arg(locale.toString(qint64(size / 1024) + (bytes % 1024 > 0)));
}

QString DateText(std::time_t time) { return QLocale().toString(QDateTime::fromSecsSinceEpoch(time), QLocale::ShortFormat); }
QString HourText(int hour) { return QLocale().toString(QTime(hour, 0), QLocale::ShortFormat); }

QString DayText(Backup::Schedule const& schedule)
{
    if (schedule.often == Backup::Schedule::Often::Weekly)
        return QLocale().dayName(schedule.day == 0 ? 7 : schedule.day);
    return QString::number(std::clamp(schedule.day, 1, 28));
}

QString ScheduleText(Backup::Schedule const& schedule)
{
    using Often = Backup::Schedule::Often;
    switch (schedule.often) {
    case Often::Off: return Tr("None. You must run a backup manually.");
    case Often::Daily: return Tr("Every day at %1").arg(HourText(schedule.hour));
    case Often::Weekly: return Tr("Every %1 at %2").arg(DayText(schedule), HourText(schedule.hour));
    case Often::Monthly: return Tr("On day %1 of every month at %2").arg(DayText(schedule), HourText(schedule.hour));
    }
    return {};
}

QString ImageTools()
{
    auto const* other = std::getenv("VITRE_TEST_IMAGE_TOOLS");
    return other ? QString::fromLocal8Bit(other) : QCoreApplication::applicationDirPath() + QStringLiteral("/ImageTools");
}

QString ImageTarget(Backup::Location const& location)
{
    auto const folder = QString::fromStdString(location.folder.string());
    return location.uuid.empty() ? folder : QStringLiteral("UUID=%1:%2").arg(QString::fromStdString(location.uuid), folder);
}

ToolLine ToolLine::Parse(QByteArray const& line)
{
    auto words = QString::fromUtf8(line).remove(QLatin1Char('\n')).split(QLatin1Char('\t'));
    for (auto& word : words) {
        if (word == QLatin1String("-"))
            word.clear();
    }
    return { words.takeFirst(), words };
}

QString SystemDrive::Name() const
{
    auto const place = mount == QLatin1String("/") ? Tr("%1 (System)").arg(mount) : mount;
    return label.isEmpty() ? place : QStringLiteral("%1, %2").arg(label, place);
}

std::vector<SystemDrive> SystemDrives(QString* problem)
{
    QProcess process;
    process.start(ImageTools(), { QStringLiteral("drives") });
    std::vector<SystemDrive> drives;
    if (!process.waitForFinished(15000)) {
        if (problem)
            *problem = Tr("The drives of this computer could not be read.");
        return drives;
    }
    for (auto const& line : process.readAllStandardOutput().split('\n')) {
        auto const parsed = ToolLine::Parse(line);
        if (parsed.kind == QLatin1String("drive") && parsed.words.size() >= 7)
            drives.push_back({ parsed.words[0], parsed.words[1], parsed.words[2], parsed.words[3].toLongLong(), parsed.words[5] == QLatin1String("required"), parsed.words[6] });
        else if (parsed.kind == QLatin1String("error") && problem && !parsed.words.isEmpty())
            *problem = Said(parsed.words[0].toStdString());
    }
    return drives;
}

QString Said(std::string const& text)
{
    static auto const s_phrases = Phrases::ForLanguage();
    return QString::fromStdString(s_phrases.Of(text));
}

QString Schedule(Backup::Plan const& plan)
{
    auto const systemctl = QStandardPaths::findExecutable(QStringLiteral("systemctl"));
    auto const directory = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + QStringLiteral("/systemd/user/");
    auto const run = [&](QStringList const& arguments) {
        QProcess process;
        process.start(systemctl, QStringList { QStringLiteral("--user") } + arguments);
        return process.waitForFinished(15000) && process.exitCode() == 0;
    };
    auto const calendar = plan.isPaused ? std::string() : plan.schedule.Calendar();
    if (systemctl.isEmpty() || qEnvironmentVariableIsSet("VITRE_NESTED"))
        return calendar.empty() ? QString() : Tr("This needs systemd, which this computer doesn't use.");
    if (calendar.empty()) {
        run({ QStringLiteral("disable"), QStringLiteral("--now"), QStringLiteral("vitre32-backup.timer") });
        QFile::remove(directory + QStringLiteral("vitre32-backup.timer"));
        QFile::remove(directory + QStringLiteral("vitre32-backup.service"));
        run({ QStringLiteral("daemon-reload") });
        return {};
    }
    QDir().mkpath(directory);
    auto const write = [&](char const* name, QString const& text) {
        QFile file(directory + QLatin1String(name));
        return file.open(QIODevice::WriteOnly) && file.write(text.toUtf8()) >= 0;
    };
    auto program = QCoreApplication::applicationFilePath();
    program.replace(QLatin1Char('%'), QLatin1String("%%"));
    bool const isWritten = write("vitre32-backup.service", QStringLiteral("# Made by Backup and Restore of Vitre32\n[Unit]\nDescription=Backup of Vitre32\n[Service]\nType=oneshot\nNice=10\nIOSchedulingClass=idle\nExecStart=\"%1\" --run\n").arg(program))
        && write("vitre32-backup.timer", QStringLiteral("# Made by Backup and Restore of Vitre32\n[Unit]\nDescription=Backup of Vitre32\n[Timer]\nOnCalendar=%1\nPersistent=true\n[Install]\nWantedBy=timers.target\n").arg(QString::fromStdString(calendar)));
    if (!isWritten || !run({ QStringLiteral("daemon-reload") }) || !run({ QStringLiteral("enable"), QStringLiteral("--now"), QStringLiteral("vitre32-backup.timer") }))
        return Tr("The backup schedule cannot be enabled right now, try again later.");
    return {};
}

bool ScheduleImage(QWidget* parent, Backup::Plan const& plan, Backup::Plan const& before)
{
    auto const isOn = [](Backup::Plan const& one) { return one.IsSet() && one.hasImage && !one.isPaused && one.schedule.often != Backup::Schedule::Often::Off; };
    if (!isOn(plan) && !isOn(before))
        return true;
    if (isOn(plan) == isOn(before) && plan.location == before.location && plan.schedule.Calendar() == before.schedule.Calendar() && plan.keepsOneImage == before.keepsOneImage)
        return true;
    QStringList command { ImageTools(), QStringLiteral("schedule") };
    if (isOn(plan))
        command << ImageTarget(plan.location) << QString::number(plan.keepsOneImage ? 1 : 3) << QString::fromStdString(plan.schedule.Calendar());
    else
        command << QStringLiteral("off");
    return RootDialog::Run(parent, Tr("Windows Backup"), Tr("change when system images are made"), command);
}

}
