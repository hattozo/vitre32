// SPDX-License-Identifier: BSD-2-Clause
#include "AdvancedTab.h"

#include <LibVitreCore/SysInfo.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/Banner.h>
#include <LibVitreShell/Launcher.h>
#include <LibVitreWayland/OnlyOne.h>

#include <QApplication>
#include <QBitmap>
#include <QGroupBox>
#include <QLabel>
#include <QLocale>
#include <QPushButton>
#include <QSysInfo>

#include <pwd.h>
#include <unistd.h>

namespace Vitre {

// What computer this is.
class GeneralTab final : public SettingsTab {
public:
    GeneralTab()
    {
        auto* picture = new QLabel(this);
        auto monitor = ImportedBitmap("SystemMonitor");
        // Magenta stands for nothing.
        if (auto image = monitor.toImage().convertToFormat(QImage::Format_ARGB32); !image.isNull()) {
            for (int y = 0; y < image.height(); ++y) {
                for (int x = 0; x < image.width(); ++x) {
                    auto const color = image.pixelColor(x, y);
                    if (color.red() > 250 && color.green() < 5 && color.blue() > 250)
                        image.setPixel(x, y, 0);
                }
            }
            monitor = QPixmap::fromImage(image);
        }
        picture->setPixmap(monitor.isNull() ? QIcon::fromTheme(QStringLiteral("my-computer")).pixmap(48, 48) : monitor);
        picture->setGeometry(44, 40, 118, 113);
        picture->setAlignment(Qt::AlignHCenter | Qt::AlignTop);

        auto const* user = ::getpwuid(::getuid());
        auto name = user ? QString::fromLocal8Bit(user->pw_gecos).section(QLatin1Char(','), 0, 0) : QString();
        if (name.isEmpty() && user)
            name = QString::fromLocal8Bit(user->pw_name);
        auto const memory = SysInfo::ReadMemory();
        auto cpu = QString::fromStdString(SysInfo::CpuName());
        if (cpu.isEmpty())
            cpu = QSysInfo::currentCpuArchitecture();
        int y = 18;
        auto const add = [&](QString const& title, QStringList const& lines) {
            (new QLabel(title, this))->setGeometry(196, y, 180, 15);
            y += 18;
            for (auto const& line : lines) {
                auto* label = new QLabel(line, this);
                label->setTextFormat(Qt::PlainText);
                label->setWordWrap(true);
                int const height = label->heightForWidth(165);
                label->setGeometry(214, y, 165, height);
                y += height + 5;
            }
            y += 8;
        };
        add(tr("System:"), { QStringLiteral("Vitre32"), QStringLiteral(VITRE_VERSION), QSysInfo::prettyProductName(), (QSysInfo::kernelType().left(1).toUpper() + QSysInfo::kernelType().mid(1)) + QLatin1Char(' ') + QSysInfo::kernelVersion() });
        add(tr("Registered to:"), { name });
        add(tr("Computer:"), { cpu, memory ? tr("%1 KB RAM").arg(QLocale().toString(qulonglong(memory->totalBytes / 1024))) : QString() });
    }
    void Load(ConfigFile const&) override { }
    void Save(ConfigFile&) override { }
};

// Where Windows opens the Device Manager
class HardwareTab final : public SettingsTab {
public:
    HardwareTab()
    {
        auto* group = new QGroupBox(tr("Device Manager"), this);
        group->setGeometry(13, 14, 361, 98);
        auto* picture = new QLabel(group);
        picture->setPixmap(QIcon::fromTheme(QStringLiteral("device-manager"), QIcon::fromTheme(QStringLiteral("computer"))).pixmap(32, 32));
        picture->setGeometry(10, 20, 32, 32);
        auto* text = new QLabel(tr("The Device Manager lists all the hardware devices installed on your computer. Use the Device Manager to change the properties of any device."), group);
        text->setWordWrap(true);
        text->setAlignment(Qt::AlignTop);
        text->setGeometry(58, 18, 292, 42);
        auto* open = new QPushButton(tr("&Device Manager"), group);
        open->setAutoDefault(false);
        open->setGeometry(207, 66, 144, 23);
        connect(open, &QPushButton::clicked, this, [] { Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/DeviceManager") }); });
    }
    void Load(ConfigFile const&) override { }
    void Save(ConfigFile&) override { }
};

class NetworkTab final : public SettingsTab {
public:
    NetworkTab()
    {
        auto* picture = new QLabel(this);
        picture->setPixmap(QIcon::fromTheme(QStringLiteral("my-computer")).pixmap(32, 32));
        picture->setGeometry(14, 16, 32, 32);
        auto* text = new QLabel(tr("The following information is used to identify your computer on the network."), this);
        text->setWordWrap(true);
        text->setGeometry(62, 18, 310, 30);
        auto const host = QSysInfo::machineHostName();
        (new QLabel(tr("Full computer name:"), this))->setGeometry(14, 70, 130, 15);
        (new QLabel(host, this))->setGeometry(150, 70, 220, 15);
        (new QLabel(tr("Domain:"), this))->setGeometry(14, 94, 130, 15);
        (new QLabel(host.contains(QLatin1Char('.')) ? host.section(QLatin1Char('.'), 1) : tr("(None)"), this))->setGeometry(150, 94, 220, 15);
    }
    void Load(ConfigFile const&) override { }
    void Save(ConfigFile&) override { }
};

}

int main(int argc, char** argv)
{
    using namespace Vitre;
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("System"));
    app.setDesktopFileName(QStringLiteral("org.vitre32.SystemProperties"));
    auto const arguments = app.arguments();
    auto const page = arguments.size() == 3 && arguments[1] == QLatin1String("-t") ? arguments[2] : QString();
    OnlyOne onlyOne(QStringLiteral("SystemProperties"));
    if (!onlyOne.Start(page))
        return 0;
    UseLetters(Letters::Old);
    auto const translate = [](char const* text) { return QCoreApplication::translate("SystemProperties", text); };
    SettingsWindow window(translate("System Properties"));
    window.setFixedSize(404, 437);
    window.AddTab(new GeneralTab, translate("General"), QStringLiteral("general"));
    window.AddTab(new NetworkTab, XdgPaths::Edition() == "2000" ? translate("Network Identification") : translate("Computer Name"), QStringLiteral("network"));
    window.AddTab(new HardwareTab, translate("Hardware"), QStringLiteral("hardware"));
    window.AddTab(new AdvancedTab, translate("Advanced"), QStringLiteral("advanced"));
    window.OpenTab(page);
    QObject::connect(&onlyOne, &OnlyOne::Wanted, &window, &SettingsWindow::OpenTab);
    window.show();
    return app.exec();
}
