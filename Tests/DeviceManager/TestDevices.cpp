// SPDX-License-Identifier: BSD-2-Clause
// Reads a made-up computer, never the real one.
#include <Devices.h>
#include <NetworkAgent.h>
#include <NetworkApplet.h>

#include <LibVitreShell/DrawingTablets.h>
#include <LibVitreShell/HardwareWatcher.h>

#include <QDir>
#include <QFile>
#include <QProcess>
#include <QTemporaryDir>
#include <QTest>

using namespace Vitre;

class TestDevices final : public QObject {
    Q_OBJECT

    QTemporaryDir m_root;

    void Write(QString const& path, QByteArray const& text)
    {
        auto const full = m_root.path() + QLatin1Char('/') + path;
        QDir().mkpath(QFileInfo(full).path());
        QFile file(full);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(text);
    }
    void Link(QString const& path, QString const& to)
    {
        auto const full = m_root.path() + QLatin1Char('/') + path;
        QDir().mkpath(QFileInfo(full).path());
        QVERIFY(QFile::link(m_root.path() + QLatin1Char('/') + to, full));
    }
    static Device const* Find(QList<Device> const& devices, QString const& name)
    {
        for (auto const& device : devices) {
            if (device.name == name)
                return &device;
        }
        return nullptr;
    }

private Q_SLOTS:
    void initTestCase()
    {
        QVERIFY(m_root.isValid());
        Write("usr/share/hwdata/pci.ids", "# comment\n10de  NVIDIA Corporation\n\t1f82  TU117 [GeForce GTX 1650]\n\t\t1234 5678  A board\n8086  Intel Corporation\n\t15bc  Ethernet Connection\nC 03  Display controller\n");
        Write("usr/share/hwdata/usb.ids", "046d  Logitech, Inc.\n\tc093  Mouse\n");
        Write("proc/cpuinfo", "processor\t: 0\nmodel name\t: Intel(R) Core(TM) i7\n\nprocessor\t: 1\nmodel name\t: Intel(R) Core(TM) i7\n");
        Write("sys/class/dmi/id/product_name", "To Be Filled By O.E.M.\n");
        Write("sys/class/dmi/id/board_name", "Board\n");
        // A graphics card with a driver, and a network card without one
        auto const pci = QStringLiteral("sys/devices/pci0000:00/");
        for (auto const& [id, vendor, device, type] : { std::tuple { "0000:01:00.0", "0x10de", "0x1f82", "0x030000" }, { "0000:00:1f.6", "0x8086", "0x15bc", "0x020000" } }) {
            auto const at = pci + QLatin1String(id);
            Write(at + "/vendor", vendor);
            Write(at + "/device", device);
            Write(at + "/class", type);
            Write(at + "/irq", "16\n");
            Write(at + "/resource", "0x00000000f0000000 0x00000000f0ffffff 0x0000000000040200\n0x0000000000000000 0x0000000000000000 0x0000000000000000\n0x000000000000e000 0x000000000000e07f 0x0000000000040101\n");
            Link("sys/bus/pci/devices/" + QString::fromLatin1(id), at);
        }
        Write("sys/bus/pci/drivers/nvidia/x", "");
        Link(pci + "0000:01:00.0/driver", "sys/bus/pci/drivers/nvidia");
        // A mouse that is turned off, below the network card for once
        auto const usb = pci + QStringLiteral("0000:00:1f.6/usb1/1-1");
        Write(usb + "/idVendor", "046d\n");
        Write(usb + "/idProduct", "c093\n");
        Write(usb + "/bDeviceClass", "00\n");
        Write(usb + "/product", "Corded Mouse\n");
        Write(usb + "/authorized", "0\n");
        Write(usb + "/1-1:1.0/bInterfaceClass", "03\n");
        Link("sys/bus/usb/devices/1-1", usb);
        // A screen called "TEST", by a maker "ABC"
        QByteArray edid(128, 0);
        edid[8] = 0x04;
        edid[9] = 0x43;
        edid.replace(54, 18, QByteArray("\0\0\0\xfc\0TEST\n        ", 18));
        Write("sys/class/drm/card1-DP-1/status", "connected\n");
        Write("sys/class/drm/card1-DP-1/edid", edid);
        Write("sys/class/drm/card1-DP-2/status", "disconnected\n");
    }

    void knowsWhatIsThere()
    {
        auto const devices = ReadDevices(m_root.path());
        QVERIFY(Find(devices, "Board"));
        QCOMPARE(std::count_if(devices.begin(), devices.end(), [](auto const& device) { return device.kind == DeviceClass::Processors; }), 2);
        auto const* card = Find(devices, "NVIDIA GeForce GTX 1650");
        QVERIFY(card && card->kind == DeviceClass::Displays && card->driver == "nvidia" && !card->HasProblem());
        QVERIFY(!card->canDisable); // or nothing could be seen any more
        QCOMPARE(card->resources.size(), 3);
        QCOMPARE(card->resources[0].range, "F0000000 - F0FFFFFF");
        QCOMPARE(card->resources[1].range, "E000 - E07F");
        auto const* network = Find(devices, "Intel Ethernet Connection");
        QVERIFY(network && network->HasProblem() && network->canDisable && network->location == "PCI bus 0, device 31, function 6");
        auto const* mouse = Find(devices, "Corded Mouse");
        QVERIFY(mouse && mouse->isDisabled && !mouse->HasProblem() && mouse->kind == DeviceClass::HumanInterface && mouse->hardwareId == "USB\\VID_046D&PID_C093");
        QCOMPARE(ParentOf(devices, int(mouse - devices.data())), int(network - devices.data()));
        auto const* screen = Find(devices, "TEST");
        QVERIFY(screen && screen->kind == DeviceClass::Monitors && screen->hardwareId.startsWith("MONITOR\\ABC"));
        QVERIFY(ReadDevices(m_root.path() + "/nothing").size() == 1);
    }

    void turnsDevicesOff()
    {
        auto const devices = ReadDevices(m_root.path());
        auto run = [](QStringList command) { return QProcess::execute(command.takeFirst(), command); };
        auto const* mouse = Find(devices, "Corded Mouse");
        QCOMPARE(run(CommandToEnable(*mouse, true)), 0);
        auto const after = ReadDevices(m_root.path());
        QVERIFY(!Find(after, "Corded Mouse")->isDisabled);
        auto const* network = Find(devices, "Intel Ethernet Connection");
        QCOMPARE(run(CommandToEnable(*network, false)), 0);
        auto const last = ReadDevices(m_root.path());
        QVERIFY(Find(last, "Intel Ethernet Connection")->isDisabled);
    }

    void hearsTheKernel()
    {
        auto const event = HardwareWatcher::Parse(QByteArray("add@/devices/a\0ACTION=add\0DEVPATH=/devices/a\0SUBSYSTEM=usb\0DEVTYPE=usb_device\0", 79));
        QVERIFY(event.isAdded && event.isUsbDevice && event.path == "/devices/a");
        QVERIFY(!HardwareWatcher::Parse(QByteArray("remove@/devices/a\0DEVPATH=/devices/a\0SUBSYSTEM=usb\0DEVTYPE=usb_interface\0", 74)).isUsbDevice);
        QVERIFY(HardwareWatcher::Parse(QByteArray("change@/devices/a\0DEVPATH=/devices/a\0SUBSYSTEM=usb\0", 52)).path.isEmpty());
        QVERIFY(HardwareWatcher::Parse("rubbish").path.isEmpty());
    }

    void hearsOfDriversOfTablets()
    {
        auto const message = []<std::size_t N>(char const (&text)[N]) { return QByteArray(text, qsizetype(N) - 1); };
        QVERIFY(HardwareWatcher::Parse(message("add@/devices/virtual/input/input9\0DEVPATH=/devices/virtual/input/input9\0SUBSYSTEM=input\0")).isAdded);
        QVERIFY(HardwareWatcher::Parse(message("add@/devices/virtual/net/a\0DEVPATH=/devices/virtual/net/a\0SUBSYSTEM=net\0")).path.isEmpty());
        QTemporaryDir directory;
        auto const before = qgetenv("VITRE_TEST_SYS");
        qputenv("VITRE_TEST_SYS", directory.path().toLocal8Bit());
        auto const add = [&](char const* event, char const* name) {
            auto const path = directory.filePath(QStringLiteral("class/input/%1/device").arg(QLatin1String(event)));
            QFile file(path + QStringLiteral("/name"));
            return QDir().mkpath(path) && file.open(QIODevice::WriteOnly) && file.write(name) > 0;
        };
        QVERIFY(add("event1", "Some Mouse\n") && !IsPenOnlyMouse());
        QVERIFY(add("event2", "OpenTabletDriver Virtual Tablet\n") && IsPenOnlyMouse());
        QVERIFY(add("event3", "OpenTabletDriver Virtual Artist Tablet\n") && !IsPenOnlyMouse());
        before.isNull() ? qunsetenv("VITRE_TEST_SYS") : qputenv("VITRE_TEST_SYS", before);
    }

    void listsWirelessNetworks()
    {
        auto const networks = NetworkApplet::ParseNetworks(QStringLiteral(" :40:WPA2:Home\n*:70:WPA2:Home\n :90::Caf\\:e\n :99:WPA2:\n"));
        QCOMPARE(networks.size(), 2);
        QVERIFY(networks[0].name == "Home" && networks[0].isCurrent && networks[0].signal == 70 && networks[0].isSecured);
        QVERIFY(networks[1].name == "Caf:e" && !networks[1].isSecured);
        // "Other Network"
        auto const all = NetworkApplet::ParseNetworks(QStringLiteral(" :40:WPA2:Home\n :12:WPA2:\n :30::\n"), true);
        QCOMPARE(all.size(), 2);
        QVERIFY(all[1].name.isEmpty() && all[1].signal == 30 && !all[1].isSecured);
    }

    void knowsWhatNetworksWantToKnow()
    {
        auto const wireless = QStringLiteral("802-11-wireless-security");
        auto const fields = [&](char const* kind, QStringList const& hints = {}) { return NetworkAgent::FieldsFor({ { wireless, { { "key-mgmt", kind } } } }, wireless, hints); };
        QCOMPARE(fields("wpa-psk"), QStringList { "psk" });
        QCOMPARE(fields("sae"), QStringList { "psk" });
        QCOMPARE(fields("none"), QStringList { "wep-key0" });
        QCOMPARE(fields("wpa-eap", { "psk" }), QStringList { "psk" });
        QCOMPARE(NetworkAgent::FieldsFor({}, QStringLiteral("802-1x"), {}), QStringList({ "identity", "password" }));
        QCOMPARE(NetworkAgent::FieldsFor({}, QStringLiteral("vpn"), { "x-vpn-message:Hello", "password", "otp" }), QStringList({ "password", "otp" }));

        // Those that another desktop has kept for itself go to NetworkManager.
        NetworkAgent::Settings const theirs { { QStringLiteral("connection"), { { "id", "Home" } } }, { wireless, { { "psk", "12345678" }, { "psk-flags", 1u } } } };
        auto const ours = NetworkAgent::OwnedBySystem(theirs);
        QCOMPARE(ours.value(wireless).value(QStringLiteral("psk-flags")).toUInt(), 0u);
        QCOMPARE(ours.value(wireless).value(QStringLiteral("psk")).toString(), QStringLiteral("12345678"));
        QCOMPARE(ours.size(), 2);
        QVERIFY(NetworkAgent::OwnedBySystem(ours).isEmpty()); // nothing left to do
        QVERIFY(NetworkAgent::OwnedBySystem({ { wireless, { { "psk-flags", 1u } } } }).isEmpty()); // without a password
        QVERIFY(NetworkAgent::OwnedBySystem({ { wireless, { { "psk", "x" }, { "psk-flags", 2u } } } }).isEmpty()); // which is never to be kept
    }

    void joinsNetworksWithTheKeyAsInput()
    {
        QTemporaryDir directory;
        QFile program(directory.filePath("nmcli"));
        QVERIFY(program.open(QIODevice::WriteOnly) && program.write(R"(#!/bin/sh
echo "$@" >> "$0.log"
case "$1 $2" in
"-g "*) [ ! -e "$0.known" ] || echo wpa-psk ;;
"connection modify") cat >> "$0.early" ;;
*) cat > "$0.key" ;;
esac
)") > 0);
        program.close();
        QVERIFY(program.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        auto const read = [&](char const* name) {
            QFile file(directory.filePath(QLatin1String(name)));
            return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("missing");
        };
        auto const join = [&](bool isHidden) {
            auto const command = NetworkAgent::JoinCommand(QStringLiteral("My $(net)"), isHidden);
            QFile::remove(directory.filePath("nmcli.log"));
            QProcess process;
            auto environment = QProcessEnvironment::systemEnvironment();
            environment.insert(QStringLiteral("PATH"), directory.path() + QStringLiteral(":/usr/bin:/bin"));
            process.setProcessEnvironment(environment);
            process.start(command.first(), command.mid(1));
            process.write(" secret\\1:2\"$x \n");
            process.closeWriteChannel();
            return process.waitForFinished() && process.exitCode() == 0 && !read("nmcli.log").contains("secret");
        };
        QVERIFY(join(true));
        QCOMPARE(read("nmcli.key"), QByteArray(" secret\\1:2\"$x \n"));
        QVERIFY(read("nmcli.log").endsWith("\n--ask device wifi connect My $(net) hidden yes\n"));
        // One that is known, whose old key has to go
        QVERIFY(QFile::copy(directory.filePath("nmcli"), directory.filePath("nmcli.known")) && join(false));
        QCOMPARE(read("nmcli.key"), QByteArray("802-11-wireless-security.psk:\\040secret\\\\1:2\"$x\\040\n"));
        QCOMPARE(read("nmcli.early"), QByteArray());
        QVERIFY(read("nmcli.log").endsWith("psk-flags 1\nconnection modify id My $(net) 802-11-wireless-security.psk-flags 0\nconnection up id My $(net) passwd-file /dev/stdin\n"));
    }
};

QTEST_MAIN(TestDevices)
#include "TestDevices.moc"
