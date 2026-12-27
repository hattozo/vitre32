// SPDX-License-Identifier: BSD-2-Clause
#include "BatteryApplet.h"
#include "Look.h"
#include "TrayFlyouts.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreShell/Banner.h>
#include <LibVitreShell/Launcher.h>
#include <LibVitreShell/PowerSchemes.h>

#include <QActionGroup>
#include <QApplication>
#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QIcon>
#include <QMenu>
#include <QPainter>

#include <algorithm>

namespace Vitre {

static void OpenPower(char const* page) { Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/Applets"), QStringLiteral("power"), QLatin1String(page) }); }

BatteryApplet::BatteryApplet(QWidget* parent)
    : QWidget(parent)
{
    setProperty(TrayIconProperty, true);
    m_clickTimer.setSingleShot(true);
    connect(&m_clickTimer, &QTimer::timeout, this, &BatteryApplet::ShowSchemes);
    connect(&m_battery, &Battery::Changed, this, &BatteryApplet::Update);
    connect(&ThemeWatcher::Instance(), &ThemeWatcher::Changed, this, &BatteryApplet::Update);
    Update();
    // Monitors answer slowly, so they are asked before the window opens.
    if (XdgPaths::IsSince("7"))
        QTimer::singleShot(3000, this, [this] {
            if (!m_flyout && m_battery.Current().isPresent)
                m_flyout = new BatteryFlyout(this);
        });
}

void BatteryApplet::Update()
{
    auto const& status = m_battery.Current();
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    FitTrayCell(*this);
    // While there is other power, only if the user always wants to see it.
    setVisible(status.isPresent && (status.isInUse || settings.GetBool("Taskbar", "ShowPower").value_or(true)));
    setToolTip(Battery::Describe(status));
    if (m_flyout)
        m_flyout->SetStatus(status);
    update();
}

// Of a row of them, in which both versions have them in other places
static QPixmap TrayPicture(Battery::Status const& status)
{
    static QPixmap const s_row = XdgPaths::IsSince("Vista") ? ImportedBitmap("BatteryTray") : QPixmap();
    if (s_row.isNull())
        return {};
    int const size = s_row.height();
    auto const at = [&](int number) { return s_row.copy(number * size, 0, size, size); };
    bool const isSeven = XdgPaths::IsSince("7");
    int const percent = std::clamp(status.percent, 0, 100);
    bool const isWorn = status.isWorn && Battery::WarnsOfWear();
    if (!status.isInUse && isWorn)
        return at(31);
    if (!status.isInUse)
        return at(status.isCharging && !isSeven ? 19 + std::min(9, percent / 10) : 32 + percent / 10);
    auto picture = at(isSeven ? (percent * 8 + 50) / 100 : std::min(9, percent / 10));
    if (percent <= Battery::Low || isWorn) {
        QPainter painter(&picture);
        painter.drawPixmap(0, 0, at((isSeven ? 18 : 16) + (percent <= Battery::Reserve || isWorn ? 1 : 0)));
    }
    return picture;
}

void BatteryApplet::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    auto const place = PaintTrayCell(painter, *this, IsPressed(*this));
    if (auto const picture = TrayPicture(m_battery.Current()); !picture.isNull()) {
        painter.drawPixmap(place.topLeft(), picture);
        return;
    }
    QIcon::fromTheme(Battery::IconFor(m_battery.Current()), QIcon::fromTheme(QStringLiteral("battery"))).paint(&painter, place);
}

void BatteryApplet::mousePressEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton && XdgPaths::IsSince("Vista")) {
        if (m_card)
            m_card->hide();
        if (!m_flyout)
            m_flyout = new BatteryFlyout(this);
        m_flyout->SetStatus(m_battery.Current());
        XdgPaths::IsSince("7") ? m_flyout->ShowAbove(*this) : m_flyout->ShowInCorner(*this);
        return;
    }
    if (event->button() == Qt::LeftButton)
        m_clickTimer.start(QApplication::doubleClickInterval());
}

void BatteryApplet::mouseDoubleClickEvent(QMouseEvent* event)
{
    if (XdgPaths::IsSince("Vista"))
        return;
    m_clickTimer.stop();
    if (event->button() == Qt::LeftButton)
        OpenPower("meter");
}

bool BatteryApplet::event(QEvent* event)
{
    if (event->type() == QEvent::ToolTip && HasVistaLook() && !XdgPaths::IsSince("7")) {
        if (!m_card)
            m_card = new TrayCard(*this);
        auto const& status = m_battery.Current();
        int const plan = CurrentPowerPlan(ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}), status.isInUse);
        m_card->SetContents(BatteryFlyout::LargePicture(status), {}, Battery::Describe(status), tr("Current power plan:"), NameOf(PowerPlans[plan]));
        if (!m_flyout || !m_flyout->isVisible())
            m_card->Open();
        return true;
    }
    if (event->type() == QEvent::Leave && m_card)
        m_card->hide();
    return QWidget::event(event);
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
    if (XdgPaths::IsSince("Vista")) {
        menu->addAction(tr("Power &Options"), this, [] { Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/FileManager"), QStringLiteral("control:/PowerOptions") }); });
        menu->addSeparator();
        menu->addAction(XdgPaths::IsSince("7") ? tr("&Turn system icons on or off") : tr("&Show System Icons"), this, [] {
            auto const own = QCoreApplication::applicationDirPath();
            Launcher::Run(XdgPaths::IsSince("7") ? QStringList { own + QStringLiteral("/FileManager"), QStringLiteral("control:/SystemIcons") } : QStringList { own + QStringLiteral("/TaskbarSettings") });
        });
        menu->popup(BesideTaskbar(*this, mapToGlobal(QPoint(width(), height())), menu->sizeHint(), true));
        event->accept();
        return;
    }
    menu->addAction(tr("&Adjust Power Properties"), this, [] { OpenPower("schemes"); });
    menu->setDefaultAction(menu->addAction(tr("&Open Power Meter"), this, [] { OpenPower("meter"); }));
    menu->popup(event->globalPos());
    event->accept();
}

}
