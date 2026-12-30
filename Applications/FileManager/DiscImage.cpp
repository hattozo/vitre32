// SPDX-License-Identifier: BSD-2-Clause
#include "DiscImage.h"

#include <LibVitreShell/UnmountedDrives.h>

#include <LibVitreShell/RootDialog.h>

#include <QCoreApplication>
#include <QFile>
#include <QMessageBox>
#include <QProcess>
#include <QStandardPaths>
#include <QStorageInfo>

#include <pwd.h>
#include <unistd.h>

namespace Vitre {

static QString Tr(char const* text) { return QCoreApplication::translate("DiscImage", text); }

bool DiscImage::IsImage(QFileInfo const& file)
{
    return file.isFile() && file.suffix().compare(QLatin1String("iso"), Qt::CaseInsensitive) == 0;
}

bool DiscImage::CanMount()
{
    return !QStandardPaths::findExecutable(QStringLiteral("udisksctl")).isEmpty() && !QStandardPaths::findExecutable(QStringLiteral("gdbus")).isEmpty();
}

QStringList DiscImage::MountCommand(QString const& image, QString const& user)
{
    // The device goes away by itself with the last one who uses it. If mounting
    // fails, nobody does.
    auto const script = QStringLiteral(R"(
device=$(LC_ALL=C udisksctl loop-setup --read-only --no-user-interaction --file "$1" | sed -n 's|.*\(/dev/loop[0-9][0-9]*\).*|\1|p')
[ -n "$device" ] || exit 1
object=/org/freedesktop/UDisks2/block_devices/${device#/dev/}
call() { gdbus call --system --dest org.freedesktop.UDisks2 --object-path "$object" --method "org.freedesktop.UDisks2.$@"; }
# It looks at what is in there first.
for i in 1 2 3 4 5 6 7 8 9 10; do
    call Filesystem.Mount "{'as-user': <'$2'>, 'options': <'ro'>}" && result=0 && break
    result=1
    sleep 0.3
done
call Loop.SetAutoclear true "{}" >/dev/null
[ "$result" = 0 ] || udisksctl loop-delete --no-user-interaction --block-device "$device"
exit "$result"
)");
    return { QStringLiteral("sh"), QStringLiteral("-c"), script, QStringLiteral("sh"), image, user };
}

// Where the device for this file is, from the kernel
static QString FindMounted(QString const& image)
{
    for (auto const& volume : QStorageInfo::mountedVolumes()) {
        auto const device = QString::fromUtf8(volume.device());
        if (!device.startsWith(QLatin1String("/dev/loop")))
            continue;
        QFile file(QStringLiteral("/sys/block/%1/loop/backing_file").arg(device.mid(5)));
        if (file.open(QIODevice::ReadOnly) && QString::fromUtf8(file.readAll()).trimmed() == image)
            return volume.rootPath();
    }
    return {};
}

QString DiscImage::Mount(QFileInfo const& file, QWidget* parent)
{
    auto const image = file.canonicalFilePath();
    if (auto const there = FindMounted(image); !there.isEmpty())
        return there;
    auto const* user = ::getpwuid(::getuid());
    if (!user || !RootDialog::Run(parent, Tr("Mount"), Tr("show \"%1\" as a disk").arg(file.fileName()), MountCommand(image, QString::fromLocal8Bit(user->pw_name))))
        return {};
    auto const place = FindMounted(image);
    if (place.isEmpty())
        QMessageBox::warning(parent, Tr("Mount"), Tr("\"%1\" can't be shown as a disk. You can still extract it.").arg(file.fileName()));
    return place;
}

bool DiscImage::CanUnmount(QString const& path)
{
    return (path.startsWith(QLatin1String("/run/media/")) || path.startsWith(QLatin1String("/media/"))) && !QStandardPaths::findExecutable(QStringLiteral("udisksctl")).isEmpty();
}

bool DiscImage::Unmount(QString const& path, QWidget* parent)
{
    auto const device = QString::fromUtf8(QStorageInfo(path).device());
    QProcess process;
    process.setProcessChannelMode(QProcess::MergedChannels);
    process.start(QStringLiteral("udisksctl"), { QStringLiteral("unmount"), QStringLiteral("--no-user-interaction"), QStringLiteral("--block-device"), device });
    if (process.waitForFinished(30000) && process.exitCode() == 0) {
        UnmountedDrives::OpenTray(device); // of a real disc
        return true;
    }
    auto const text = QString::fromUtf8(process.readAll());
    QMessageBox::warning(parent, Tr("Eject"), text.contains(QLatin1String("busy")) ? Tr("A program still uses \"%1\". Close its files and windows, and try again.").arg(path) : text.section(QLatin1Char('\n'), -2).trimmed());
    return false;
}

}
