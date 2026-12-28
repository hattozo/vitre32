// SPDX-License-Identifier: BSD-2-Clause
#include "DisksView.h"
#include "Partitions.h"

#include <QScrollBar>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace Vitre;
using Kind = DiskRegion::Kind;

static QByteArray const s_disks = R"({"blockdevices":[
 {"name":"loop0","type":"loop","size":1000000,"rm":false},
 {"name":"zram0","type":"disk","size":4294967296,"mountpoints":["[SWAP]"]},
 {"name":"sda","type":"disk","size":2147483648,"model":"  Made up ","rm":false,"pttype":"dos","children":[
   {"name":"sda5","type":"part","size":419430400,"start":1638528,"fstype":"vfat","fsver":"FAT16","label":"PHOTOS","mountpoints":[null],"parttype":"0xb","pttype":"dos"},
   {"name":"sda1","type":"part","size":524289024,"start":63,"fstype":"ext4","mountpoints":["/home","/"],"fsavail":"262144512","parttype":"0x83","pttype":"dos"},
   {"name":"sda3","type":"part","size":1024,"start":1638465,"parttype":"0xf","pttype":"dos"},
   {"name":"sda6","type":"part","size":104857600,"start":2662400,"fstype":"crypto_LUKS","parttype":"0x83","pttype":"dos","children":[
      {"name":"secret","type":"crypt","size":104857600,"fstype":"btrfs","label":"Private","mountpoints":["/mnt/private/deep","/mnt/p"]}]}]},
 {"name":"sdb","type":"disk","size":4096000000,"rm":true,"fstype":"exfat","label":"STICK","mountpoints":["/run/media/x/STICK"]},
 {"name":"sr0","type":"rom","size":1073741312,"rm":true}]})";

class TestDisks final : public QObject {
    Q_OBJECT
private Q_SLOTS:
    void initTestCase()
    {
        qputenv("XDG_CONFIG_HOME", m_directory.path().toUtf8());
        qputenv("XDG_DATA_HOME", m_directory.path().toUtf8());
    }

    void ReadsThem()
    {
        auto const disks = ReadDisks(s_disks);
        QCOMPARE(disks.size(), 3);
        QCOMPARE(disks[0].Name(), "Disk 0");
        QCOMPARE(disks[0].model, "Made up");
        // In their order, with what is between them
        QList<Kind> kinds;
        QStringList names;
        for (auto const& region : disks[0].regions) {
            kinds << region.kind;
            names << region.device;
        }
        QCOMPARE(kinds, (QList<Kind> { Kind::Primary, Kind::Unallocated, Kind::Logical, Kind::Free, Kind::Logical, Kind::Unallocated }));
        QCOMPARE(names, (QStringList { "sda1", "", "sda5", "", "sda6", "" }));
        auto const& system = disks[0].regions[0];
        QCOMPARE(system.status, "Healthy (System)");
        QCOMPARE(system.Place(), "/");
        QCOMPARE(system.Title(false), " (/)");
        QCOMPARE(system.free, 262144512);
        QCOMPARE(disks[0].regions[2].fileSystem, "FAT");
        QCOMPARE(disks[0].regions[2].Title(true), "PHOTOS");
        // What is within an encrypted one
        QCOMPARE(disks[0].regions[4].fileSystem, "Btrfs");
        QCOMPARE(disks[0].regions[4].Title(true), "Private  (/mnt/p)");
        QVERIFY(disks[1].kind == PhysicalDisk::Kind::Removable);
        QCOMPARE(disks[1].regions.size(), 1);
        QCOMPARE(disks[1].regions[0].name, "STICK");
        QVERIFY(disks[2].kind == PhysicalDisk::Kind::Disc);
        QCOMPARE(disks[2].size, 0);
        QCOMPARE(disks[2].Name(), "CDRom 0");
        qint64 all = 0;
        for (auto const& region : disks[0].regions)
            all += region.size;
        QVERIFY(all <= disks[0].size && all > disks[0].size - (8 << 20));
    }

    void SizesAreThoseOfWindows()
    {
        QCOMPARE(SizeOfDisk(qint64(2) << 30), "2.00 GB");
        QCOMPARE(SizeOfDisk(500 << 20), "500 MB");
    }

    void SurvivesNonsense()
    {
        for (int size = 0; size < s_disks.size(); size += 7)
            QVERIFY(ReadDisks(s_disks.first(size)).isEmpty());
        for (auto const* text : { R"({"blockdevices":[{"name":5,"type":"disk","size":"x","children":[1,2,{"type":"part"}]}]})", R"({"blockdevices":{}})",
                 R"({"blockdevices":[{"name":"sda","type":"disk","size":-5,"children":[{"type":"part","start":-9,"size":-7}]}]})" })
            (void)ReadDisks(text);
        // Partitions that lie over each other, and beyond the end
        auto const disks = ReadDisks(R"({"blockdevices":[{"name":"sda","type":"disk","size":1000000000,"children":[
            {"name":"sda1","type":"part","start":0,"size":900000000},{"name":"sda2","type":"part","start":10,"size":9000000000000000000}]}]})");
        QCOMPARE(disks.size(), 1);
        DisksView view;
        view.resize(600, 180);
        view.Show(disks);
        (void)view.grab();
    }

    void CanBeClicked()
    {
        DisksView view;
        int changes = 0, opened = 0;
        QList<QPoint> menus;
        view.changed = [&] { ++changes; };
        view.activated = [&] { ++opened; };
        view.menuWanted = [&](QPoint at) { menus << at; };
        view.resize(620, 400);
        view.Show(ReadDisks(s_disks));
        view.show();
        // All parts are there, beside each other, and large enough to be hit.
        QList<DisksView::Choice> seen;
        for (int x = 0; x < view.viewport()->width(); ++x) {
            auto const at = view.At({ x, 40 });
            if (at.disk == 0 && (seen.isEmpty() || seen.last() != at))
                seen << at;
        }
        QCOMPARE(seen.size(), 7);
        for (int i = 0; i < 7; ++i)
            QCOMPARE(seen[i].region, i - 1);
        QTest::mouseClick(view.viewport(), Qt::LeftButton, {}, { 30, 40 });
        QVERIFY((view.Chosen() == DisksView::Choice { 0, -1 }));
        QTest::keyClick(&view, Qt::Key_Right);
        QVERIFY((view.Chosen() == DisksView::Choice { 0, 0 }));
        QTest::keyClick(&view, Qt::Key_Return);
        QCOMPARE(opened, 1);
        QCOMPARE(changes, 2);
        QContextMenuEvent mouse(QContextMenuEvent::Mouse, { 150, 40 }, view.viewport()->mapToGlobal(QPoint(150, 40)));
        QCoreApplication::sendEvent(view.viewport(), &mouse);
        QCOMPARE(menus.size(), 1);
        // The wheel of a small window reaches the last one.
        view.resize(300, 100);
        view.Choose({ 2, -1 });
        QVERIFY(view.verticalScrollBar()->value() > 0);
        QVERIFY(view.horizontalScrollBar()->maximum() > 0);
        for (auto const scale : { DisksView::Scale::Linear, DisksView::Scale::Same, DisksView::Scale::Logarithm }) {
            view.SetScales(scale, scale);
            (void)view.grab();
        }
    }

    // Only what is computed: nothing here may ever reach a disk.
    void PlansPartitions()
    {
        static constexpr qint64 mega = 1 << 20;
        using Type = Partitions::Type;
        auto const read = [](char const* table, char const* parts, QHash<QString, qint64> const& sizes = {}) {
            return ReadDisks(QByteArray(R"({"blockdevices":[{"name":"sdz","type":"disk","size":8589934592,"pttype":)") + table + R"(,"children":[)" + parts + "]}]}", sizes).value(0);
        };
        auto const plan = [](PhysicalDisk const& disk, int region, Type type, qint64 megas, char const* fileSystem) {
            return Partitions::Plan(disk, disk.regions.value(region), { type, megas * mega, QLatin1String(fileSystem), {}, true, true });
        };

        // An empty disk
        auto const blank = read("null", "");
        QVERIFY(Partitions::CanInitialize(blank));
        QVERIFY(Partitions::TypesFor(blank, blank.regions.value(0)).isEmpty());
        auto const gpt = read("\"gpt\"", "");
        QVERIFY(!Partitions::CanInitialize(gpt));
        QCOMPARE(Partitions::TypesFor(gpt, gpt.regions[0]), QList { Type::Primary });
        QCOMPARE(Partitions::Largest(gpt, gpt.regions[0], Type::Primary), 8190 * mega); // with room for both tables
        auto steps = plan(gpt, 0, Type::Primary, 100000, "ntfs");
        QCOMPARE(steps.size(), 1);
        QCOMPARE(steps[0].start, mega);
        QCOMPARE(steps[0].size, 8190 * mega);
        QCOMPARE(steps[0].code, "ebd0a0a2-b9e5-4433-87c0-68b6b72699c7");
        QVERIFY(plan(gpt, 0, Type::Logical, 100, "ntfs").isEmpty());
        QVERIFY(plan(gpt, 0, Type::Primary, 7, "ntfs").isEmpty());

        // One with an extended partition, of which lsblk says no length
        auto const mbr = read("\"dos\"", R"(
            {"name":"sdz1","type":"part","size":1073741824,"start":2048,"parttype":"0x7","partflags":"0x80","pttype":"dos"},
            {"name":"sdz2","type":"part","size":1024,"start":2099200,"parttype":"0x5","pttype":"dos"},
            {"name":"sdz5","type":"part","size":1073741824,"start":2101248,"parttype":"0x83","pttype":"dos"})", { { "sdz2", 4096 * mega } });
        QCOMPARE(mbr.extended, "sdz2");
        QCOMPARE(mbr.regions.size(), 4);
        QVERIFY(mbr.regions[0].isActive && !mbr.regions[1].isActive);
        QVERIFY(mbr.regions[0].status.contains("Active"));
        QVERIFY(mbr.regions[2].kind == Kind::Free);
        QCOMPARE(mbr.regions[2].start + mbr.regions[2].size, (1025 + 4096) * mega);
        QVERIFY(mbr.regions[3].kind == Kind::Unallocated);
        QCOMPARE(Partitions::TypesFor(mbr, mbr.regions[2]), QList { Type::Logical });
        QCOMPARE(Partitions::TypesFor(mbr, mbr.regions[3]), QList { Type::Primary });
        QVERIFY(Partitions::TypesFor(mbr, mbr.regions[0]).isEmpty());
        steps = plan(mbr, 2, Type::Logical, 64, "ext4");
        QCOMPARE(steps.size(), 1);
        QCOMPARE(steps[0].start, (1026 + 1024 + 1) * mega);
        QCOMPARE(steps[0].code, "0x83");
        // Whatever is asked for, it stays within what is empty.
        for (int const region : { 2, 3 }) {
            for (qint64 const megas : { 8, 500, 3000, 1 << 30 }) {
                auto const type = region == 2 ? Type::Logical : Type::Primary;
                for (auto const& step : plan(mbr, region, type, megas, "vfat"))
                    QVERIFY(step.start >= mbr.regions[region].start && step.size > 0 && step.start + step.size <= mbr.regions[region].start + mbr.regions[region].size);
            }
        }

        // Four are all that an MBR can have.
        auto const full = read("\"dos\"", R"(
            {"name":"sdz1","type":"part","size":104857600,"start":2048,"parttype":"0x7","pttype":"dos"},
            {"name":"sdz2","type":"part","size":104857600,"start":206848,"parttype":"0x7","pttype":"dos"},
            {"name":"sdz3","type":"part","size":104857600,"start":411648,"parttype":"0x7","pttype":"dos"},
            {"name":"sdz4","type":"part","size":104857600,"start":616448,"parttype":"0x7","pttype":"dos"})");
        QVERIFY(Partitions::TypesFor(full, full.regions.last()).isEmpty());
        QVERIFY(plan(full, 4, Type::Primary, 100, "ntfs").isEmpty());
    }

    void KnowsHowMuchTheyCanGrowAndShrink()
    {
        static constexpr qint64 mega = 1 << 20;
        auto const disk = ReadDisks(R"({"blockdevices":[{"name":"sdz","type":"disk","size":8589934592,"pttype":"dos","children":[
            {"name":"sdz1","type":"part","size":1073741824,"start":2048,"parttype":"0x83","pttype":"dos","fstype":"ext4","mountpoints":["/run/media/me/One"],"fsavail":"838860800"},
            {"name":"sdz2","type":"part","size":1073741824,"start":2099200,"parttype":"0x83","pttype":"dos","fstype":"ext4","mountpoints":["/home"],"fsavail":"838860800"},
            {"name":"sdz3","type":"part","size":1024,"start":6293504,"parttype":"0x5","pttype":"dos"},
            {"name":"sdz5","type":"part","size":1073741824,"start":6295552,"parttype":"0x83","pttype":"dos","fstype":"ext4","mountpoints":[null]}]}]})",
            { { "sdz3", 2048 * mega } }).value(0);
        QCOMPARE(disk.regions.size(), 6); // sdz1, sdz2, empty, sdz5, free, empty
        QCOMPARE(Partitions::MostToGrow(disk, disk.regions[0]), 0); // the next one begins right there
        QCOMPARE(Partitions::MostToGrow(disk, disk.regions[1]), 1024 * mega);
        QCOMPARE(Partitions::MostToGrow(disk, disk.regions[3]), 1023 * mega); // within the extended one
        QCOMPARE(Partitions::MostToGrow(disk, disk.regions[2]), 0);
        QCOMPARE(Partitions::MostToShrink(disk, disk.regions[0]), 720 * mega);
        QCOMPARE(Partitions::MostToShrink(disk, disk.regions[1]), 0); // the computer needs it
        QCOMPARE(Partitions::MostToShrink(disk, disk.regions[3]), -1); // not mounted, so who knows
        // Refused before anything is asked
        QVERIFY(!Partitions::Grow(disk, disk.regions[1], 1025 * mega).isEmpty() && !Partitions::Grow(disk, disk.regions[0], mega).isEmpty());
        QVERIFY(!Partitions::Shrink(disk, disk.regions[0], 721 * mega).isEmpty() && !Partitions::Shrink(disk, disk.regions[1], mega).isEmpty() && !Partitions::Shrink(disk, disk.regions[3], 1000 * mega).isEmpty());
        auto const gpt = ReadDisks(R"({"blockdevices":[{"name":"sdz","type":"disk","size":8589934592,"pttype":"gpt","children":[{"name":"sdz1","type":"part","size":1073741824,"start":2048,"fstype":"ext4"}]}]})").value(0);
        QCOMPARE(Partitions::MostToGrow(gpt, gpt.regions[0]), (8192 - 1 - 1 - 1024) * mega); // not over the copy of the table
    }

    void KnowsWhatIsNeeded()
    {
        auto const disks = ReadDisks(R"({"blockdevices":[{"name":"sdz","type":"disk","size":8589934592,"pttype":"gpt","children":[
            {"name":"sdz1","type":"part","size":104857600,"start":2048,"parttype":"c12a7328-f81f-11d2-ba4b-00a0c93ec93b","fstype":"vfat","mountpoints":[null]},
            {"name":"sdz2","type":"part","size":104857600,"start":206848,"fstype":"ext4","mountpoints":["/home"]},
            {"name":"sdz3","type":"part","size":104857600,"start":411648,"fstype":"swap","mountpoints":["[SWAP]"]},
            {"name":"sdz4","type":"part","size":104857600,"start":616448,"fstype":"crypto_LUKS","children":[{"name":"x","type":"crypt","size":1000}]},
            {"name":"sdz5","type":"part","size":104857600,"start":821248,"fstype":"ext4","mountpoints":["/run/media/me/Homework"]}]}]})");
        auto const& regions = disks.value(0).regions;
        QVERIFY(regions.size() >= 5);
        QVERIFY(regions[0].isForSystem);
        QVERIFY(Partitions::IsNeeded(regions[1]) && Partitions::IsNeeded(regions[2]) && Partitions::IsNeeded(regions[3]));
        QVERIFY(!Partitions::IsNeeded(regions[4]));
        QVERIFY(Partitions::IsNeeded(disks[0]));
        QVERIFY(!Partitions::Delete(disks[0], regions[1]).isEmpty()); // refused before anything is asked
    }

private:
    QTemporaryDir m_directory;
};

QTEST_MAIN(TestDisks)
#include "TestDisks.moc"
