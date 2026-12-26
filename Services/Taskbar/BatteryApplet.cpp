// SPDX-License-Identifier: BSD-2-Clause
#include "BatteryApplet.h"
#include "Look.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreShell/Launcher.h>
#include <LibVitreShell/PowerSchemes.h>

#include <QActionGroup>
#include <QApplication>
#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QIcon>
#include <QMenu>
#include <QPainter>

namespace Vitre {

static void OpenPower(char const* page) { Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/Applets"), QStringLiteral("power"), QLatin1String(page) }); }

BatteryApplet::BatteryApplet(QWidget* parent)
    : QWidget(parent)
{
    setFixedWidth(16);
    m_clickTimer.setSingleShot(true);
    connect(&m_clickTimer, &QTimer::timeout, this, &BatteryApplet::ShowSchemes);
    connect(&m_battery, &Battery::Changed, this, &BatteryApplet::Update);
    connect(&ThemeWatcher::Instance(), &ThemeWatcher::Changed, this, &BatteryApplet::Update);
    Update();
}

void BatteryApplet::Update()
{
    auto const& status = m_battery.Current();
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    // While there is other power, only if the user always wants to see it.
    setVisible(status.isPresent && (status.isInUse || settings.GetBool("Taskbar", "ShowPower").value_or(true)));
    setToolTip(Battery::Describe(status));
    update();
}

void BatteryApplet::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    QIcon::fromTheme(Battery::IconFor(m_battery.Current()), QIcon::fromTheme(QStringLiteral("battery"))).paint(&painter, 0, (height() - 16) / 2, 16, 16);
}

void BatteryApplet::mousePressEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton)
        m_clickTimer.start(QApplication::doubleClickInterval());
}

void BatteryApplet::mouseDoubleClickEvent(QMouseEvent* event)
{
    m_clickTimer.stop();
    if (event->button() == Qt::LeftButton)
        OpenPower("meter");
}

void BatteryApplet::ShowSchemes()
{
    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    auto* group = new QActionGroup(menu);
    int const current = CurrentPowerScheme(ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}));
    int number = 0;
    for (auto const& scheme : PowerSchemes) {
        auto* action = menu->addAction(NameOf(scheme), this, [scheme] {
            auto settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
            SetPowerScheme(settings, scheme);
            settings.Save(XdgPaths::SettingsFile());
        });
        action->setCheckable(true);
        action->setChecked(number++ == current);
        group->addAction(action);
    }
    menu->popup(BesideTaskbar(*this, mapToGlobal(QPoint(width(), height())), menu->sizeHint(), true));
}

void BatteryApplet::contextMenuEvent(QContextMenuEvent* event)
{
    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->addAction(tr("&Adjust Power Properties"), this, [] { OpenPower("schemes"); });
    menu->setDefaultAction(menu->addAction(tr("&Open Power Meter"), this, [] { OpenPower("meter"); }));
    menu->popup(event->globalPos());
    event->accept();
}

}
