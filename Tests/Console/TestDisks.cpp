// SPDX-License-Identifier: BSD-2-Clause
#include "DisksView.h"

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

private:
    QTemporaryDir m_directory;
};

QTEST_MAIN(TestDisks)
#include "TestDisks.moc"
