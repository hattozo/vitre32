// SPDX-License-Identifier: BSD-2-Clause
#include "Partitions.h"

#include <QApplication>
#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusVariant>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QThread>

#include <algorithm>

namespace Vitre {

using Kind = DiskRegion::Kind;

static QString Tr(char const* text) { return QCoreApplication::translate("Vitre::Disks", text); }

static constexpr qint64 s_mega = 1 << 20;
static constexpr auto s_service = QLatin1String("org.freedesktop.UDisks2");
static constexpr qulonglong s_activeFlag = 0x80; // in the table of an MBR

// --- What is possible, without touching anything

static bool IsNeededPlace(QString const& place)
{
    static QStringList const s_system { QStringLiteral("/boot"), QStringLiteral("/efi"), QStringLiteral("/home"), QStringLiteral("/usr"), QStringLiteral("/var"), QStringLiteral("/opt"), QStringLiteral("/nix"), QStringLiteral("/srv"), QStringLiteral("/etc"), QStringLiteral("/root") };
    auto const home = QDir::homePath() + QLatin1Char('/');
    auto const path = place + QLatin1Char('/');
    return place == QLatin1String("/") || home.startsWith(path) || path.startsWith(home) || std::ranges::any_of(s_system, [&](QString const& root) { return place == root || place.startsWith(root + QLatin1Char('/')); });
}

bool Partitions::IsNeeded(DiskRegion const& region) { return region.isInUse || std::ranges::any_of(region.places, IsNeededPlace); }
bool Partitions::IsNeeded(PhysicalDisk const& disk)
{
    return std::ranges::any_of(disk.regions, [](DiskRegion const& region) { return IsNeeded(region); });
}

static bool IsMbr(PhysicalDisk const& disk) { return disk.table == QLatin1String("dos"); }

QList<Partitions::Type> Partitions::TypesFor(PhysicalDisk const& disk, DiskRegion const& region)
{
    if (disk.kind == PhysicalDisk::Kind::Disc || region.IsVolume() || (!IsMbr(disk) && disk.table != QLatin1String("gpt")))
        return {};
    if (region.kind == Kind::Free)
        return { Type::Logical };
    if (!IsMbr(disk))
        return { Type::Primary };
    // An MBR has room for four, of which one can be extended.
    auto const primaries = std::ranges::count(disk.regions, Kind::Primary, &DiskRegion::kind);
    bool const hasExtended = !disk.extended.isEmpty();
    if (primaries + hasExtended >= 4)
        return {};
    return hasExtended ? QList { Type::Primary } : QList { Type::Primary, Type::Extended };
}

static qint64 Up(qint64 bytes) { return (bytes + s_mega - 1) / s_mega * s_mega; }
static qint64 Down(qint64 bytes) { return bytes / s_mega * s_mega; }

// Partitions begin at whole megabytes. The first one leaves room for the table, the last
// one for its copy, and one within an extended partition for what leads to it.
static std::pair<qint64, qint64> Room(PhysicalDisk const& disk, DiskRegion const& region, Partitions::Type type)
{
    qint64 const start = type == Partitions::Type::Logical ? Up(region.start + 1) : std::max(s_mega, Up(region.start));
    qint64 const end = Down(std::min(region.start + region.size, disk.size - (IsMbr(disk) ? 0 : s_mega)));
    return { start, std::max<qint64>(0, end - start) };
}

qint64 Partitions::Largest(PhysicalDisk const& disk, DiskRegion const& region, Type type) { return Room(disk, region, type).second; }

QList<Partitions::Step> Partitions::Plan(PhysicalDisk const& disk, DiskRegion const& region, Wish const& wish)
{
    if (!TypesFor(disk, region).contains(wish.type) || wish.size < 8 * s_mega)
        return {};
    auto const [start, most] = Room(disk, region, wish.type);
    qint64 const size = std::min(Down(wish.size), most);
    if (size < 8 * s_mega)
        return {};
    // By what will be in it
    bool const isOfWindows = wish.fileSystem.isEmpty() || wish.fileSystem == QLatin1String("ntfs") || wish.fileSystem == QLatin1String("exfat");
    bool const isFat = wish.fileSystem == QLatin1String("vfat");
    auto const code = wish.type == Type::Extended ? QStringLiteral("0x05")
        : IsMbr(disk)                             ? isOfWindows ? QStringLiteral("0x07") : isFat ? QStringLiteral("0x0c") : QStringLiteral("0x83")
        : isOfWindows || isFat                    ? QStringLiteral("ebd0a0a2-b9e5-4433-87c0-68b6b72699c7")
                                                  : QStringLiteral("0fc63daf-8483-4772-8e79-3d69d8477de4");
    return { { wish.type, start, size, code } };
}

bool Partitions::CanInitialize(PhysicalDisk const& disk)
{
    return disk.kind != PhysicalDisk::Kind::Disc && disk.table.isEmpty() && disk.size > 16 * s_mega && std::ranges::all_of(disk.regions, [](auto const& region) { return region.kind == Kind::Unallocated; });
}

// --- udisks

static QString ObjectOf(QString const& device)
{
    QString path;
    for (auto const letter : device.toLatin1()) {
        bool const isPlain = (letter >= 'a' && letter <= 'z') || (letter >= 'A' && letter <= 'Z') || (letter >= '0' && letter <= '9');
        path += isPlain ? QString(QLatin1Char(letter)) : QStringLiteral("_%1").arg(int(uchar(letter)), 2, 16, QLatin1Char('0'));
    }
    return QStringLiteral("/org/freedesktop/UDisks2/block_devices/") + path;
}

static QVariant Property(QString const& object, char const* interface, char const* name)
{
    auto ask = QDBusMessage::createMethodCall(s_service, object, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
    ask << QString(s_service + QLatin1Char('.') + QLatin1String(interface)) << QLatin1String(name);
    auto const reply = QDBusConnection::systemBus().call(ask, QDBus::Block, 5000);
    return reply.type() == QDBusMessage::ReplyMessage ? reply.arguments().value(0).value<QDBusVariant>().variant() : QVariant();
}

static QString Call(QString const& object, char const* interface, char const* method, QVariantList arguments, QString* result = nullptr, int seconds = 300)
{
    auto message = QDBusMessage::createMethodCall(s_service, object, s_service + QLatin1Char('.') + QLatin1String(interface), QLatin1String(method));
    message.setInteractiveAuthorizationAllowed(true); // the agent of polkit asks for a password
    message.setArguments(std::move(arguments));
    QApplication::setOverrideCursor(Qt::WaitCursor);
    auto const reply = QDBusConnection::systemBus().call(message, QDBus::BlockWithGui, seconds * 1000);
    QApplication::restoreOverrideCursor();
    if (reply.type() == QDBusMessage::ErrorMessage)
        return reply.errorMessage().isEmpty() ? reply.errorName() : reply.errorMessage();
    if (result)
        *result = reply.arguments().value(0).value<QDBusObjectPath>().path();
    return {};
}

// What uses a device right now, as the kernel says, or nothing
static QString UserOf(QString const& device)
{
    QDir const holders(QStringLiteral("/sys/class/block/%1/holders").arg(device));
    if (auto const names = holders.entryList(QDir::AllEntries | QDir::NoDotAndDotDot); !names.isEmpty())
        return names.join(QStringLiteral(", "));
    auto const path = QStringLiteral("/dev/") + device;
    QFile swaps(QStringLiteral("/proc/swaps"));
    if (swaps.open(QIODevice::ReadOnly)) {
        for (auto const& line : swaps.readAll().split('\n')) {
            if (QFileInfo(QString::fromLocal8Bit(line.split(' ').value(0).split('\t').value(0))).canonicalFilePath() == path)
                return Tr("Page File");
        }
    }
    // By the numbers of the device, as it can have several names
    QFile numbers(QStringLiteral("/sys/class/block/%1/dev").arg(device));
    auto const wanted = numbers.open(QIODevice::ReadOnly) ? numbers.readAll().trimmed() : QByteArray();
    QFile mounts(QStringLiteral("/proc/self/mountinfo"));
    if (wanted.isEmpty() || !mounts.open(QIODevice::ReadOnly))
        return Tr("unknown"); // then rather not
    for (auto const& line : mounts.readAll().split('\n')) {
        auto const parts = line.split(' ');
        if (parts.size() < 10)
            continue;
        // Btrfs has numbers of its own, so the name counts as well.
        auto const dash = parts.indexOf("-");
        auto const source = dash > 0 ? parts.value(dash + 2) : QByteArray();
        if (parts[2] != wanted && QFileInfo(QString::fromLocal8Bit(source)).canonicalFilePath() != path)
            continue;
        auto place = QString::fromLocal8Bit(parts[4]);
        place.replace(QLatin1String("\\040"), QLatin1String(" "));
        if (IsNeededPlace(place))
            return place;
    }
    return {};
}

static QString Changed() { return Tr("This disk has changed since it was shown. Look at it again before you go on."); }

static qint64 KernelSays(QString const& device, char const* name)
{
    QFile file(QStringLiteral("/sys/class/block/%1/%2").arg(device, QLatin1String(name)));
    return file.open(QIODevice::ReadOnly) ? file.readAll().trimmed().toLongLong() : -1;
}

// Whether the partition is still what the window shows
static QString CheckPartition(PhysicalDisk const& disk, QString const& device, qint64 start, qint64 size, bool mayBeNeeded = false)
{
    auto const object = ObjectOf(device);
    if (device.isEmpty() || Property(object, "Partition", "Offset").toLongLong() != start || (size >= 0 && Property(object, "Partition", "Size").toLongLong() != size)
        || Property(object, "Partition", "Table").value<QDBusObjectPath>().path() != ObjectOf(disk.device))
        return Changed();
    // What the kernel calls this name must be what the table has under this number.
    if (KernelSays(device, "start") * 512 != start || KernelSays(device, "partition") != Property(object, "Partition", "Number").toLongLong())
        return Changed();
    if (auto const user = UserOf(device); !user.isEmpty() && (!mayBeNeeded || !user.startsWith(QLatin1Char('/'))))
        return Tr("The computer needs this partition (%1).").arg(user);
    return {};
}

static QList<QDBusObjectPath> PartitionsOf(PhysicalDisk const& disk)
{
    QList<QDBusObjectPath> found;
    auto const all = Property(ObjectOf(disk.device), "PartitionTable", "Partitions");
    if (all.canConvert<QDBusArgument>())
        all.value<QDBusArgument>() >> found;
    return found;
}

// Logical drives are numbered without gaps in the table. Once one was deleted, those behind
// it have other numbers there, which the kernel doesn't take over as long as anything of the
// disk is mounted. "sda6" is then another one for the kernel than for the table, and what is
// meant for one would hit the other: so nothing is done until both agree again.
static bool AreNumbersRight(PhysicalDisk const& disk)
{
    if (!IsMbr(disk))
        return true;
    uint count = 0, highest = 0;
    for (auto const& one : PartitionsOf(disk)) {
        auto const device = QString::fromLocal8Bit(Property(one.path(), "Block", "Device").toByteArray().constData());
        // udisks has the number of the table, once it has looked there again.
        auto const number = uint(std::max<qint64>(0, KernelSays(QFileInfo(device).fileName(), "partition")));
        if (number == 0 || Property(one.path(), "Partition", "Number").toUInt() != number)
            return false;
        if (number > 4) {
            ++count;
            highest = std::max(highest, number);
        }
    }
    return count == 0 || highest == count + 4;
}

static bool Renumber(PhysicalDisk const& disk)
{
    (void)Call(ObjectOf(disk.device), "Block", "Rescan", { QVariantMap {} });
    for (int tries = 0; tries < 20; ++tries) {
        if (AreNumbersRight(disk))
            return true;
        QThread::msleep(100);
    }
    return false;
}

static QString CheckNumbers(PhysicalDisk const& disk)
{
    if (AreNumbersRight(disk))
        return {};
    return Renumber(disk) ? Changed() : Tr("The logical drives of this disk have new numbers, which the computer doesn't know yet. Unmount all volumes of this disk, or restart the computer, before you change them.");
}

// Whether the disk still has the same partitions, so that the space is still empty
static QString CheckDisk(PhysicalDisk const& disk)
{
    auto const object = ObjectOf(disk.device);
    if (Property(object, "Block", "Size").toLongLong() != disk.size || Property(object, "PartitionTable", "Type").toString() != disk.table)
        return Changed();
    QStringList devices;
    for (auto const& region : disk.regions) {
        if (region.IsVolume())
            devices << ObjectOf(region.device);
    }
    if (!disk.extended.isEmpty())
        devices << ObjectOf(disk.extended);
    auto const now = PartitionsOf(disk);
    if (now.size() != devices.size() || !std::ranges::all_of(now, [&](auto const& one) { return devices.contains(one.path()); }))
        return Changed();
    return {};
}

static QString FormatObject(QString const& object, Partitions::Wish const& wish)
{
    QVariantMap options { { QStringLiteral("update-partition-type"), true }, { QStringLiteral("take-ownership"), true } };
    if (!wish.label.isEmpty())
        options.insert(QStringLiteral("label"), wish.label);
    if (!wish.isQuick)
        options.insert(QStringLiteral("erase"), QStringLiteral("zero"));
    return Call(object, "Block", "Format", { wish.fileSystem, options }, nullptr, 24 * 60 * 60);
}

QString Partitions::Format(PhysicalDisk const& disk, DiskRegion const& region, Wish const& wish)
{
    if (IsNeeded(region) || region.isForSystem)
        return Tr("The computer needs this partition (%1).").arg(region.places.join(QStringLiteral(", ")));
    if (!region.IsVolume() || wish.fileSystem.isEmpty())
        return Changed();
    if (auto const problem = CheckPartition(disk, region.device, region.start, region.size); !problem.isEmpty())
        return problem;
    auto const object = ObjectOf(region.device);
    if (!region.places.isEmpty()) {
        if (auto const problem = Call(object, "Filesystem", "Unmount", { QVariantMap {} }); !problem.isEmpty())
            return problem;
    }
    if (auto const problem = FormatObject(object, wish); !problem.isEmpty())
        return problem;
    return Call(object, "Filesystem", "Mount", { QVariantMap {} });
}

qint64 Partitions::MostToGrow(PhysicalDisk const& disk, DiskRegion const& region)
{
    if (region.isInUse || disk.table.isEmpty() || region.fileSystem == Tr("Encrypted"))
        return 0;
    auto const it = std::ranges::find_if(disk.regions, [&](DiskRegion const& one) { return one.start == region.start && one.device == region.device; });
    if (region.device.isEmpty() || it == disk.regions.end() || it + 1 == disk.regions.end())
        return 0;
    auto const& next = *(it + 1);
    qint64 const end = region.start + region.size;
    if (next.kind != (region.kind == Kind::Logical ? Kind::Free : Kind::Unallocated) || std::abs(next.start - end) > s_mega)
        return 0;
    // As with a new one, GPT needs the last megabyte for its copy.
    return std::max<qint64>(0, Down(std::min(next.start + next.size, disk.size - (IsMbr(disk) ? 0 : s_mega))) - end) / s_mega * s_mega;
}

qint64 Partitions::MostToShrink(PhysicalDisk const& disk, DiskRegion const& region)
{
    if (IsNeeded(region) || region.isForSystem || disk.table.isEmpty() || region.device.isEmpty())
        return 0;
    if (region.free < 0)
        return -1;
    // Its tables need some of what is free, and a file system that is full is slow. In the
    // end its own program decides, and refuses if it can't.
    return Down(std::min(region.free * 9 / 10, region.size - 64 * s_mega));
}

// What the program for this file system can do, or nothing
enum Resizing : qulonglong { ShrinksUnmounted = 2, GrowsUnmounted = 4, ShrinksMounted = 8, GrowsMounted = 16 };
static qulonglong ResizingOf(QString const& type, QString& missing)
{
    auto ask = QDBusMessage::createMethodCall(s_service, QStringLiteral("/org/freedesktop/UDisks2/Manager"), QStringLiteral("org.freedesktop.UDisks2.Manager"), QStringLiteral("CanResize"));
    ask << type;
    auto const reply = QDBusConnection::systemBus().call(ask, QDBus::Block, 10000);
    if (reply.type() != QDBusMessage::ReplyMessage || !reply.arguments().value(0).canConvert<QDBusArgument>())
        return 0;
    bool isPossible = false;
    qulonglong modes = 0;
    auto const argument = reply.arguments().value(0).value<QDBusArgument>();
    argument.beginStructure();
    argument >> isPossible >> modes >> missing;
    argument.endStructure();
    return isPossible ? modes : 0;
}

static QString CantResize(QString const& type, QString const& missing)
{
    return missing.isEmpty() ? Tr("Volumes with the file system %1 can't be made larger or smaller here.").arg(Partitions::NameOf(type)) : Tr("The program %1 is needed for this, which is not installed.").arg(missing);
}

QString Partitions::Grow(PhysicalDisk const& disk, DiskRegion const& region, qint64 by)
{
    by = Down(by);
    if (by < s_mega || by > MostToGrow(disk, region))
        return Tr("There is not enough space behind this volume.");
    if (auto const problem = CheckDisk(disk); !problem.isEmpty())
        return problem;
    if (region.kind == Kind::Logical) {
        if (auto const problem = CheckNumbers(disk); !problem.isEmpty())
            return problem;
    }
    // One that the computer needs can grow while it is mounted, and only then.
    if (auto const problem = CheckPartition(disk, region.device, region.start, region.size, true); !problem.isEmpty())
        return problem;
    auto const object = ObjectOf(region.device);
    auto const type = Property(object, "Block", "IdType").toString();
    bool const hasFiles = Property(object, "Block", "IdUsage").toString() == QLatin1String("filesystem");
    QString missing;
    auto const modes = hasFiles ? ResizingOf(type, missing) : 0;
    bool const isMounted = !region.places.isEmpty() || !UserOf(region.device).isEmpty();
    if (hasFiles && !(modes & (GrowsMounted | GrowsUnmounted)))
        return CantResize(type, missing);
    bool const mustUnmount = hasFiles && isMounted && !(modes & GrowsMounted);
    if (mustUnmount && (IsNeeded(region) || !UserOf(region.device).isEmpty()))
        return Tr("The computer needs this partition (%1).").arg(region.places.join(QStringLiteral(", ")));
    if (mustUnmount) {
        if (auto const problem = Call(object, "Filesystem", "Unmount", { QVariantMap {} }); !problem.isEmpty())
            return problem;
    }
    // First the room, then what is in it
    auto problem = Call(object, "Partition", "Resize", { QVariant::fromValue(qulonglong(region.size + by)), QVariantMap {} });
    if (problem.isEmpty() && hasFiles) {
        if (!isMounted || mustUnmount)
            (void)Call(object, "Filesystem", "Repair", { QVariantMap {} }, nullptr, 60 * 60); // some want to be checked first
        problem = Call(object, "Filesystem", "Resize", { QVariant::fromValue(qulonglong(0)), QVariantMap {} }, nullptr, 24 * 60 * 60);
        if (!problem.isEmpty())
            problem = Tr("The partition is larger now, but its file system is not:") + QLatin1Char('\n') + problem;
    }
    if (mustUnmount)
        (void)Call(object, "Filesystem", "Mount", { QVariantMap {} });
    return problem;
}

QString Partitions::Shrink(PhysicalDisk const& disk, DiskRegion const& region, qint64 by)
{
    by = Down(by);
    if (IsNeeded(region))
        return Tr("The computer needs this partition (%1).").arg(region.places.join(QStringLiteral(", ")));
    if (auto const most = MostToShrink(disk, region); by < s_mega || most == 0 || (most > 0 && by > most) || by > region.size - 64 * s_mega)
        return Tr("This volume can't be made that much smaller.");
    if (region.kind == Kind::Logical) {
        if (auto const problem = CheckNumbers(disk); !problem.isEmpty())
            return problem;
    }
    if (auto const problem = CheckPartition(disk, region.device, region.start, region.size); !problem.isEmpty())
        return problem;
    auto const object = ObjectOf(region.device);
    auto const type = Property(object, "Block", "IdType").toString();
    // Without knowing what is in it, nobody can tell whether its files are at the end.
    if (Property(object, "Block", "IdUsage").toString() != QLatin1String("filesystem"))
        return Tr("This volume has no file system that Vitre32 knows, so it can't be made smaller without losing what is on it.");
    QString missing;
    auto const modes = ResizingOf(type, missing);
    if (!(modes & (ShrinksMounted | ShrinksUnmounted)))
        return CantResize(type, missing);
    bool const wasMounted = !region.places.isEmpty();
    bool const mustUnmount = wasMounted && !(modes & ShrinksMounted);
    if (mustUnmount) {
        if (auto const problem = Call(object, "Filesystem", "Unmount", { QVariantMap {} }); !problem.isEmpty())
            return problem;
    }
    auto const back = [&](QString const& problem) {
        if (mustUnmount)
            (void)Call(object, "Filesystem", "Mount", { QVariantMap {} });
        return problem;
    };
    if (!wasMounted || mustUnmount) {
        if (auto const problem = Call(object, "Filesystem", "Repair", { QVariantMap {} }, nullptr, 60 * 60); !problem.isEmpty())
            return back(problem);
    }
    // First the files move together, and only once that has worked the partition ends earlier.
    // It is a megabyte larger than they need, so that no rounding can cut anything off.
    if (auto const problem = Call(object, "Filesystem", "Resize", { QVariant::fromValue(qulonglong(region.size - by - s_mega)), QVariantMap {} }, nullptr, 24 * 60 * 60); !problem.isEmpty())
        return back(problem);
    auto const problem = Call(object, "Partition", "Resize", { QVariant::fromValue(qulonglong(region.size - by)), QVariantMap {} });
    // Now it can fill the rest, or all of it as before.
    (void)Call(object, "Filesystem", "Resize", { QVariant::fromValue(qulonglong(0)), QVariantMap {} }, nullptr, 60 * 60);
    return back(problem);
}

QString Partitions::Create(PhysicalDisk const& disk, DiskRegion const& region, Wish const& wish)
{
    auto const steps = Plan(disk, region, wish);
    if (steps.isEmpty())
        return Tr("There is no room for such a partition.");
    if (auto const problem = CheckDisk(disk); !problem.isEmpty())
        return problem;
    if (wish.type == Type::Logical) {
        if (auto const problem = CheckNumbers(disk); !problem.isEmpty())
            return problem;
    }
    QString made;
    for (auto const& step : steps) {
        QVariantMap options;
        if (IsMbr(disk))
            options.insert(QStringLiteral("partition-type"), step.type == Type::Extended ? QStringLiteral("extended") : step.type == Type::Logical ? QStringLiteral("logical") : QStringLiteral("primary"));
        if (auto const problem = Call(ObjectOf(disk.device), "PartitionTable", "CreatePartition", { QVariant::fromValue(qulonglong(step.start)), QVariant::fromValue(qulonglong(step.size)), step.code, QString(), options }, &made); !problem.isEmpty())
            return problem;
    }
    if (wish.type == Type::Extended || wish.fileSystem.isEmpty() || made.isEmpty())
        return {};
    // Only what was made just now, within what was empty
    auto const start = Property(made, "Partition", "Offset").toLongLong();
    if (start < region.start || start + Property(made, "Partition", "Size").toLongLong() > region.start + region.size)
        return Changed();
    if (auto const problem = FormatObject(made, wish); !problem.isEmpty())
        return Tr("The partition is there, but it could not be formatted:") + QLatin1Char('\n') + problem;
    return wish.mounts ? Call(made, "Filesystem", "Mount", { QVariantMap {} }) : QString();
}

QString Partitions::Delete(PhysicalDisk const& disk, DiskRegion const& region)
{
    if (IsNeeded(region))
        return Tr("The computer needs this partition (%1).").arg(region.places.join(QStringLiteral(", ")));
    bool const isExtended = region.kind == Kind::Free;
    if (isExtended && std::ranges::count(disk.regions, Kind::Logical, &DiskRegion::kind) > 0)
        return Tr("There are still logical drives in this partition.");
    if (!isExtended && !region.IsVolume())
        return Changed();
    bool const isLogical = region.kind == Kind::Logical;
    if (isLogical) {
        if (auto const problem = CheckNumbers(disk); !problem.isEmpty())
            return problem;
    }
    auto const device = isExtended ? disk.extended : region.device;
    if (auto const problem = CheckPartition(disk, device, region.start, region.size); !problem.isEmpty())
        return problem;
    // Unmounted first, and not by force: whoever still has files open there is told.
    if (!isExtended && !region.places.isEmpty()) {
        if (auto const problem = Call(ObjectOf(device), "Filesystem", "Unmount", { QVariantMap {} }); !problem.isEmpty())
            return problem;
    }
    if (auto const problem = Call(ObjectOf(device), "Partition", "Delete", { QVariantMap {} }); !problem.isEmpty())
        return problem;
    // The others get their new numbers at once if nothing of the disk is in use.
    if (isLogical && !AreNumbersRight(disk))
        (void)Renumber(disk);
    return {};
}

QString Partitions::MarkActive(PhysicalDisk const& disk, DiskRegion const& region, bool isActive)
{
    if (!IsMbr(disk) || region.kind != Kind::Primary)
        return Tr("Only a primary partition of a disk with an MBR can be active.");
    auto const object = ObjectOf(region.device);
    if (Property(object, "Partition", "Offset").toLongLong() != region.start || Property(object, "Partition", "Size").toLongLong() != region.size)
        return Changed();
    // Only one of them can be. The new one comes first, so that a mistake leaves one.
    auto const set = [](QString const& one, bool isWanted) {
        auto const flags = Property(one, "Partition", "Flags").toULongLong();
        auto const wanted = isWanted ? flags | s_activeFlag : flags & ~s_activeFlag;
        return flags == wanted ? QString() : Call(one, "Partition", "SetFlags", { QVariant::fromValue(wanted), QVariantMap {} });
    };
    if (auto const problem = set(object, isActive); !problem.isEmpty() || !isActive)
        return problem;
    for (auto const& other : PartitionsOf(disk)) {
        if (other.path() == object)
            continue;
        if (auto const problem = set(other.path(), false); !problem.isEmpty())
            return problem;
    }
    return {};
}

QString Partitions::Initialize(PhysicalDisk const& disk, bool isGpt)
{
    auto const object = ObjectOf(disk.device);
    // Empty, as udisks sees it now, too
    if (!CanInitialize(disk) || Property(object, "Block", "Size").toLongLong() != disk.size || !Property(object, "Block", "IdUsage").toString().isEmpty() || !Property(object, "PartitionTable", "Type").toString().isEmpty())
        return Changed();
    if (auto const user = UserOf(disk.device); !user.isEmpty())
        return Tr("The computer needs this partition (%1).").arg(user);
    return Call(object, "Block", "Format", { isGpt ? QStringLiteral("gpt") : QStringLiteral("dos"), QVariantMap {} });
}

QHash<QString, qint64> Partitions::SizesOf(QStringList const& devices)
{
    QHash<QString, qint64> sizes;
    for (auto const& device : devices) {
        if (auto const size = Property(ObjectOf(device), "Partition", "Size").toLongLong(); size > 0)
            sizes.insert(device, size);
    }
    return sizes;
}

static constexpr struct {
    char const* type;
    char const* name;
    char const* program;
} s_types[] = { { "ntfs", "NTFS", "mkfs.ntfs" }, { "exfat", "exFAT", "mkfs.exfat" }, { "vfat", "FAT32", "mkfs.vfat" }, { "ext4", "ext4", "mkfs.ext4" }, { "btrfs", "Btrfs", "mkfs.btrfs" }, { "xfs", "XFS", "mkfs.xfs" } };

QStringList Partitions::FileSystems()
{
    QStringList found;
    for (auto const& type : s_types) {
        auto const program = QLatin1String(type.program);
        if (!QStandardPaths::findExecutable(program).isEmpty() || !QStandardPaths::findExecutable(program, { QStringLiteral("/usr/sbin"), QStringLiteral("/sbin") }).isEmpty())
            found << QLatin1String(type.type);
    }
    return found;
}

QString Partitions::NameOf(QString const& fileSystem)
{
    for (auto const& type : s_types) {
        if (fileSystem == QLatin1String(type.type))
            return QLatin1String(type.name);
    }
    return fileSystem;
}

}
