// SPDX-License-Identifier: BSD-2-Clause
#include "TaskbarWindow.h"

#include "ActionApplet.h"
#include "ClockWidget.h"
#include "GroupMenu.h"
#include "Logo.h"
#include "Look.h"
#include "Thumbnail.h"
#include "Toolbars.h"
#include "ButtonSorter.h"
#include "Dialogs.h"
#include "EndTask.h"
#include "SecurityWindow.h"
#include "BatteryApplet.h"
#include "Gripper.h"
#include "HardwareApplet.h"
#include "NetworkApplet.h"
#include "ProgramMenu.h"
#include "QuickLaunch.h"
#include "RowLayout.h"
#include "SuperBar.h"
#include "TrayWidget.h"
#include "VolumeApplet.h"
#include "WorkspacePicker.h"
#include "WirelessWindow.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreWayland/LayerShell.h>
#include <LibVitreTheme/StylePainter.h>

#include <QApplication>
#include <QCoreApplication>
#include <QContextMenuEvent>
#include <QEvent>
#include <QFrame>
#include <QDragEnterEvent>
#include <QApplication>
#include <QBoxLayout>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QWindow>
#include <QPointer>

#include <algorithm>
#include <utility>

namespace Vitre {

static constexpr int s_slideStep = 15; // milliseconds
// Of a button for a window, before those of a program share one
static constexpr int s_leastWidth = 120;

namespace {

// Whether a line stands before the tray, as in the classic look since Windows Vista
bool IsSetOff() { return XdgPaths::IsSince("Vista") && !HasVistaLook() && !IsVerticalBar(); }

// Around the clock and the icons beside it
class TrayFrame final : public QWidget {
protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        QtCanvas canvas(painter);
        auto const& theme = ThemeWatcher::Instance().Current();
        if (HasVistaLook() && HasGlassLook())
            return; // nothing there
        if (IsSetOff()) {
            painter.fillRect(0, 0, 1, height(), ToQColor(theme[ColorRole::ButtonShadow]));
            painter.fillRect(1, 0, 1, height(), ToQColor(theme[ColorRole::ButtonHilight]));
            StylePainter::DrawFrame(canvas, FromQRect(rect().adjusted(4, 0, 0, 0)), theme, FrameStyle::SunkenPanel);
            return;
        }
        if (auto const* skin = theme.GetSkin(); !skin || !skin->Draw(canvas, FromQRect(rect()), IsVerticalBar() ? "traynotifyvert::traynotify.background" : "traynotifyhoriz::traynotify.background"))
            StylePainter::DrawFrame(canvas, FromQRect(rect()), theme, FrameStyle::SunkenPanel);
    }
};

}

bool TaskbarWindow::HasSkin()
{
    auto const* skin = ThemeWatcher::Instance().Current().GetSkin();
    return skin && skin->Has("taskbar.backgroundbottom");
}

int TaskbarWindow::Height() { return HasSevenLook() ? (HasSmallButtons() ? 30 : 40) : HasSkin() || XdgPaths::Edition() == "XP" ? 30 : 28; }
int TaskbarWindow::Thickness()
{
    if (!IsVerticalBar())
        return Height();
    return HasVistaLook() ? 62 : HasSkin() ? 100 : 64;
}

QSize TaskbarWindow::SizeOn(QSize screen)
{
    auto const more = OrbMargins();
    return IsVerticalBar() ? QSize(Thickness(), screen.height()) : QSize(screen.width(), Height() + more.top() + more.bottom());
}

Qt::Edges TaskbarWindow::Anchors()
{
    static constexpr Qt::Edges all = Qt::TopEdge | Qt::BottomEdge | Qt::LeftEdge | Qt::RightEdge;
    return all & ~Qt::Edges(BarEdge == Qt::BottomEdge ? Qt::TopEdge : BarEdge == Qt::TopEdge ? Qt::BottomEdge : BarEdge == Qt::LeftEdge ? Qt::RightEdge : Qt::LeftEdge);
}

static constexpr std::pair<Qt::Edge, char const*> s_edges[] { { Qt::BottomEdge, "Bottom" }, { Qt::TopEdge, "Top" }, { Qt::LeftEdge, "Left" }, { Qt::RightEdge, "Right" } };

void TaskbarWindow::LoadEdge()
{
    auto const wanted = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}).Get("Taskbar", "Edge").value_or("");
    BarEdge = Qt::BottomEdge;
    for (auto const& [edge, name] : s_edges) {
        if (wanted == name)
            BarEdge = edge;
    }
}

bool TaskbarWindow::IsLocked() { return XdgPaths::Edition() != "2000" && ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}).GetBool("Taskbar", "Locked").value_or(true); }

QMenu* TaskbarWindow::CurrentMenu() const
{
    if (m_orbMenu)
        return m_orbMenu;
    // That of Windows XP has two columns with a classic scheme, too, unless the user
    // prefers the older one.
    bool const isOld = XdgPaths::Edition() != "XP" || ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}).GetBool("StartMenu", "Classic").value_or(false);
    return isOld ? m_menu : static_cast<QMenu*>(m_panel);
}

TaskbarWindow::TaskbarWindow()
    : m_startButton(new TaskButton(this))
    , m_menu(new StartMenu(m_launcher, m_shell, this))
    , m_panel(new StartPanel(m_launcher, m_shell, *m_menu, this))
    , m_orbMenu(XdgPaths::IsSince("Vista") ? new OrbMenu(m_launcher, m_shell, *m_menu, this) : nullptr)
{
    setWindowTitle(QStringLiteral("Taskbar"));
    if (XdgPaths::IsSince("Vista"))
        setAttribute(Qt::WA_TranslucentBackground);
    m_thumbnail = new Thumbnail(*this);
    m_regroup.setSingleShot(true);
    connect(&m_regroup, &QTimer::timeout, this, &TaskbarWindow::Regroup);
    setAcceptDrops(true); // for Quick Launch, which has no width while it is empty
    setAttribute(Qt::WA_AlwaysShowToolTips); // a panel is never the active window

    auto* layout = new QBoxLayout(QBoxLayout::LeftToRight, this);
    // The measures are those of Windows 2000.
    layout->setContentsMargins(2, 4, 2, 2);
    layout->setSpacing(0);

    m_startButton->SetBold(true);
    m_startButton->setToolTip(XdgPaths::IsSince("Vista") ? tr("Start", "button") : tr("Click here to begin"));
    LoadStartButton();
    connect(&ThemeWatcher::Instance(), &ThemeWatcher::Changed, this, &TaskbarWindow::LoadStartButton);
    m_startButton->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_startButton, &QWidget::customContextMenuRequested, this, [this] {
        auto* menu = new QMenu(this);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        if (XdgPaths::IsSince("7")) {
            menu->addAction(tr("P&roperties"), this, [] { Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/TaskbarSettings") }); });
            menu->addAction(tr("O&pen Windows Explorer"), this, [] { Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/FileManager") }); });
            menu->popup(BesideTaskbar(*this, m_startButton->mapToGlobal(QPoint(0, 0)), menu->sizeHint()));
            return;
        }
        menu->addAction(tr("&Open"), this, &TaskbarWindow::OpenSystemMenu, Qt::QueuedConnection);
        menu->addAction(tr("&Explore"), this, [] { Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/FileManager") }); });
        menu->addSeparator();
        menu->addAction(tr("P&roperties"), this, [] { Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/TaskbarSettings") }); });
        menu->popup(BesideTaskbar(*this, m_startButton->mapToGlobal(QPoint(0, 0)), menu->sizeHint()));
    });
    connect(m_startButton, &QAbstractButton::pressed, this, &TaskbarWindow::OpenSystemMenu);
    for (QMenu* menu : { static_cast<QMenu*>(m_menu), static_cast<QMenu*>(m_panel), static_cast<QMenu*>(m_orbMenu) }) {
        if (!menu)
            continue;
        connect(menu, &QMenu::aboutToHide, this, [this] { m_startButton->Release(); });
    }
    connect(&m_shell, &ShellClient::SystemMenuRequested, this, &TaskbarWindow::OpenSystemMenu);
    connect(&m_shell, &ShellClient::ShortcutPressed, this, [this](ShellClient::Shortcut shortcut) {
        if (shortcut == ShellClient::Shortcut::Run)
            ShowRunDialog(m_launcher);
        else if (shortcut == ShellClient::Shortcut::Security)
            ShowSecurityWindow(m_shell);
        else if (shortcut == ShellClient::Shortcut::Explorer || shortcut == ShellClient::Shortcut::Search)
            Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/FileManager"), shortcut == ShellClient::Shortcut::Explorer ? QStringLiteral("computer:/") : QStringLiteral("--search") });
    });
    layout->addWidget(m_startButton);
    connect(&m_shell, &ShellClient::ScreenshotRequested, this, [](int kind) {
        static char const* const kinds[] = { "desktop", "region", "window", "screen" };
        if (kind == 4)
            Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/Shot"), QStringLiteral("-r"), QStringLiteral("-c") });
        if (kind >= 0 && kind < 4)
            Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/Shot"), QStringLiteral("--show"), QLatin1String(kinds[kind]) });
    });

    m_quickLaunch = new QuickLaunch(m_launcher);
    connect(m_quickLaunch, &QuickLaunch::ShowDesktopClicked, &m_shell, &ShellClient::ToggleShowDesktop);
    layout->addSpacing(3);
    m_quickLaunchGripper = new Gripper;
    layout->addWidget(m_quickLaunchGripper);
    layout->addWidget(m_quickLaunch);
    layout->addSpacing(5);
    m_secondGripper = new Gripper;
    layout->addWidget(m_secondGripper);
    layout->addSpacing(1);

    m_windowLayout = new QBoxLayout(QBoxLayout::LeftToRight);
    m_windowLayout->setSpacing(3);
    m_sorter = new ButtonSorter(*m_windowLayout, this);
    connect(m_sorter, &ButtonSorter::Dropped, this, &TaskbarWindow::ReturnFocus);
    connect(m_quickLaunch, &QuickLaunch::Rearranged, this, &TaskbarWindow::ReturnFocus);
    layout->addLayout(m_windowLayout, 1);
    m_superBar = new SuperBar(m_launcher, m_shell, *this);
    connect(m_superBar, &SuperBar::Dropped, this, &TaskbarWindow::ReturnFocus);
    connect(m_superBar, &SuperBar::WindowMenuRequested, this, &TaskbarWindow::ShowWindowMenu);
    layout->addWidget(m_superBar, 1);
    // For the menus of programs in the start menu
    ProgramPins::has = [this, guard = QPointer(this)](QString const& id) {
        if (!guard)
            return false;
        auto const* entry = m_launcher.Find(id);
        return HasSevenLook() ? m_superBar->IsPinned(id) : entry && m_quickLaunch->Contains(*entry);
    };
    ProgramPins::set = [this, guard = QPointer(this)](QString const& id, bool isWanted) {
        if (!guard)
            return;
        if (HasSevenLook())
            m_superBar->SetPinned(id, isWanted);
        else if (auto const* entry = m_launcher.Find(id); entry && isWanted)
            m_quickLaunch->Add(*entry);
        else
            m_quickLaunch->Remove(id);
    };
    m_toolbars = new Toolbars(m_launcher);
    layout->addWidget(m_toolbars);
    m_windowLayout->addStretch(1);
    for (auto* window : m_shell.Windows())
        AddWindow(window);
    connect(&m_shell, &ShellClient::WindowAdded, this, &TaskbarWindow::AddWindow);
    connect(&m_shell, &ShellClient::WindowRemoved, this, &TaskbarWindow::RemoveWindow);

    AddTray(*layout);
    ApplySkin();
    connect(&ThemeWatcher::Instance(), &ThemeWatcher::Changed, this, &TaskbarWindow::ApplySkin);
    connect(&m_slide, &QTimer::timeout, this, &TaskbarWindow::Slide);
    connect(&ThemeWatcher::Instance(), &ThemeWatcher::Changed, this, &TaskbarWindow::PlaceItself);
    connect(&ThemeWatcher::Instance(), &ThemeWatcher::Changed, &m_regroup, [this] { m_regroup.start(0); });
}

// The measures of all versions, and of each edge of the screen
void TaskbarWindow::ApplySkin()
{
    bool const hasSkin = HasSkin();
    bool const isVista = HasVistaLook();
    bool const isVertical = IsVerticalBar();
    setMinimumSize(0, 0);
    setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
    if (isVertical)
        setFixedWidth(Thickness());
    else
        setFixedHeight(SizeOn({}).height());
    auto* row = static_cast<QBoxLayout*>(layout());
    auto const direction = isVertical ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight;
    row->setDirection(direction);
    m_windowLayout->setDirection(direction);
    // There, the Start button lies on the taskbar and is higher.
    if (isVista) {
        auto const orb = OrbMargins();
        row->setContentsMargins(isVertical ? QMargins(0, HasSevenLook() ? 53 : 48, 0, 0) : QMargins(HasSevenLook() ? 50 : 58, orb.top(), 0, orb.bottom()));
    } else if (hasSkin) {
        row->setContentsMargins(0, 0, 0, 0);
    } else {
        // Four at the side of the screen, where the edge is; in Windows XP, at both
        int const other = XdgPaths::Edition() == "XP" && !isVertical ? 4 : 2;
        row->setContentsMargins(BarEdge == Qt::RightEdge ? 4 : 2, BarEdge == Qt::BottomEdge ? 4 : other, BarEdge == Qt::LeftEdge ? 4 : 2, BarEdge == Qt::TopEdge ? 4 : other);
    }
    if (isVista && row->indexOf(m_startButton) >= 0) {
        row->removeWidget(m_startButton);
        m_startButton->raise();
    } else if (!isVista && row->indexOf(m_startButton) < 0) {
        row->insertWidget(0, m_startButton);
    }
    if (isVista)
        m_startButton->move(isVertical ? (HasSevenLook() ? 4 : 1) : 0, isVertical && HasSevenLook() ? 7 : 0);
    int const inside = Thickness() - row->contentsMargins().left() - row->contentsMargins().right();
    m_tray->setMinimumSize(0, 0);
    m_tray->setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
    if (isVertical) {
        m_tray->setFixedWidth(inside);
        m_trayRow->setSpacing(HasSevenLook() ? 1 : 2);
        m_trayRow->setContentsMargins(HasSevenLook() ? QMargins(7, 10, 2, 0) : isVista ? QMargins(2, 19, 2, 5) : hasSkin ? QMargins(2, 19, 2, 4) : QMargins(1, 3, 1, 3));
    } else {
        m_tray->setFixedHeight(hasSkin ? Height() : 22);
        m_trayRow->setSpacing(HasSevenLook() ? 0 : 2);
        m_trayRow->setContentsMargins(isVista ? QMargins(HasSevenLook() ? 15 : 19, 0, HasSevenLook() ? 0 : 2, 0) : hasSkin ? QMargins(19, 2, 4, 0) : QMargins(IsSetOff() ? 8 : 4, 1, 1, 1));
        MakeRoomForArrow();
    }
    m_trayRow->SetWrapWidth(isVertical ? inside : 0);
    m_trayRow->SetLeft(isVertical && HasSevenLook());
    for (auto* child : { static_cast<QWidget*>(findChild<TrayWidget*>()), static_cast<QWidget*>(m_quickLaunch) }) {
        if (auto* wrapping = dynamic_cast<RowLayout*>(child->layout())) {
            wrapping->SetWrapWidth(isVertical ? inside - (HasSevenLook() ? 9 : 4) : 0);
            wrapping->SetLeft(isVertical && HasSevenLook());
            if (HasSevenLook())
                wrapping->setSpacing(isVertical ? 1 : 0);
        }
    }
    // The place of an icon has another size at the side of the screen.
    for (auto* cell : { static_cast<QWidget*>(findChild<HardwareApplet*>()), static_cast<QWidget*>(findChild<ActionApplet*>()), static_cast<QWidget*>(findChild<NetworkApplet*>()), static_cast<QWidget*>(findChild<BatteryApplet*>()) }) {
        if (HasSevenLook() && cell)
            FitTrayCell(*cell);
    }
    if (auto* icons = findChild<TrayWidget*>())
        icons->UpdateSizes();
    m_quickLaunch->setMinimumSize(0, 0);
    m_quickLaunch->setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
    if (isVertical)
        m_quickLaunch->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    else
        m_quickLaunch->setFixedHeight(22);
    m_windowLayout->setSpacing(hasSkin ? 0 : 3);
    bool const isSeven = HasSevenLook();
    if (isSeven)
        m_quickLaunch->setFixedSize(0, 0);
    m_superBar->setVisible(isSeven);
    m_toolbars->Load();
    row->setStretchFactor(m_windowLayout, isSeven ? 0 : 1);
    m_showDesktop->setVisible(isSeven);
    bool const hasGrippers = !isVertical && !IsLocked() && !isSeven;
    m_secondGripper->setVisible(hasGrippers);
    m_quickLaunchGripper->setVisible(hasGrippers && !m_quickLaunch->isHidden());
    // Without them there is some space instead.
    m_quickLaunch->layout()->setContentsMargins(hasSkin || hasGrippers || isVertical ? QMargins() : QMargins(3, 0, 5, 0));
    for (auto* button : std::as_const(m_buttons))
        Shape(*button);
    for (auto* button : std::as_const(m_groups))
        Shape(*button);
    LoadStartButton();
    m_startButton->updateGeometry();
    m_thumbnail->Leave();
    m_regroup.start(0);
    ApplyGlass();
}

// As wide as a taskbar at the side, or as there is room for
void TaskbarWindow::Shape(TaskButton& button)
{
    button.setMaximumWidth(IsVerticalBar() ? QWIDGETSIZE_MAX : 160);
    button.setFixedHeight(HasVistaLook() ? 30 : HasSkin() ? 28 : 22);
    m_windowLayout->setStretchFactor(&button, IsVerticalBar() ? 0 : 1000);
}

// Where it is translucent, and where the pointer is over it
// The arrow of Windows XP is on the edge of the tray.
void TaskbarWindow::MakeRoomForArrow()
{
    auto const* icons = findChild<TrayWidget*>();
    if (!icons || XdgPaths::Edition() != "XP" || IsVerticalBar())
        return;
    bool const hasSkin = HasSkin();
    m_trayRow->setContentsMargins(hasSkin ? QMargins(icons->HasArrow() ? 0 : 19, 2, 4, 0) : QMargins(icons->HasArrow() ? 1 : 4, 1, 1, 1));
}

void TaskbarWindow::ApplyGlass()
{
    if (!XdgPaths::IsSince("Vista") || !isVisible())
        return;
    auto const bar = rect().marginsRemoved(OrbMargins());
    SetGlass(*this, GlassKind::Shell, HasVistaLook() && HasGlassLook() ? bar : QRect());
    if (auto* handle = windowHandle())
        handle->setMask(bar != rect() && m_hidden == 0 ? QRegion(bar) + (HasSevenLook() ? QRegion(9, BarEdge == Qt::TopEdge ? 0 : 9, 36, 36, QRegion::Ellipse) : QRegion(9, BarEdge == Qt::TopEdge ? -6 : 2, 42, 42, QRegion::Ellipse)).intersected(rect()) : QRegion(bar));
    update();
}

void TaskbarWindow::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);
    QTimer::singleShot(0, this, &TaskbarWindow::ApplyGlass);
}

void TaskbarWindow::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    ApplyGlass();
    m_regroup.start(0);
}

void TaskbarWindow::AddTray(QBoxLayout& layout)
{
    auto* tray = new TrayFrame;
    m_tray = tray;
    auto* row = m_trayRow = new RowLayout(tray);
    row->setContentsMargins(3, 0, 0, 0);
    row->setSpacing(2);
    row->addWidget(new WorkspacePicker(m_shell));
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    if (settings.GetBool("Taskbar", "Graphs").value_or(false)) {
        for (auto const& info : m_applets.Applets())
            row->addWidget(new AppletWidget(m_applets.CreateApplet(info.id), 17));
    }
    auto* icons = new TrayWidget;
    row->addWidget(icons);
    connect(icons, &TrayWidget::ArrowChanged, this, &TaskbarWindow::MakeRoomForArrow);
    auto* volume = new VolumeApplet;
    connect(&m_shell, &ShellClient::VolumeKeyPressed, volume, &VolumeApplet::Step);
    auto* network = new NetworkApplet;
    connect(network, &NetworkApplet::ViewNetworks, this, &WirelessWindow::Open);
    if (XdgPaths::IsSince("7") || XdgPaths::Edition() == "XP") {
        // Those of the system can be hidden there, too, and in Windows 7 the user can put them
        // in any order, also between those of programs.
        icons->AddOwn("Vitre32.Hardware", new HardwareApplet);
        icons->AddOwn("Vitre32.ActionCenter", new ActionApplet);
        icons->AddOwn("Vitre32.Power", new BatteryApplet);
        icons->AddOwn("Vitre32.Network", network);
        icons->AddOwn("Vitre32.Volume", volume);
    } else {
        row->addWidget(new HardwareApplet);
        row->addWidget(new ActionApplet);
        row->addWidget(network);
        row->addWidget(new BatteryApplet);
        row->addWidget(volume);
    }
    auto* clock = new ClockWidget;
    clock->setProperty("vitreRow", QStringLiteral("Whole"));
    row->addWidget(clock);
    layout.addSpacing(2);
    layout.addWidget(tray);
    m_showDesktop = new ShowDesktopButton(m_shell);
    connect(static_cast<ShowDesktopButton*>(m_showDesktop), &QAbstractButton::clicked, &m_shell, &ShellClient::ToggleShowDesktop);
    layout.addWidget(m_showDesktop);
}

void TaskbarWindow::AddWindow(ShellWindow* window)
{
    connect(window, &ShellWindow::Hangs, this, [this, window] {
        auto const* entry = m_launcher.FindForWindow(window->AppId());
        AskAboutHanging(*window, entry ? QString::fromStdString(entry->name) : window->AppId().isEmpty() ? QString(window->Title()).remove(QStringLiteral(" (Not Responding)")) : window->AppId(), m_launcher.IconForWindow(window->AppId(), window->Icon()));
    });
    auto* button = new TaskButton;
    button->setCheckable(true);
    button->setContextMenuPolicy(Qt::CustomContextMenu);
    button->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    button->setMinimumWidth(24);
    m_buttons.insert(window, button);
    button->installEventFilter(this);
    m_sorter->Watch(*button);
    // Before the stretch, which keeps the buttons to the left.
    m_windowLayout->insertWidget(m_windowLayout->count() - 1, button);
    Shape(*button);

    auto const update = [this, window, button] {
        button->setText(window->Title().isEmpty() ? window->AppId() : window->Title());
        button->setToolTip(button->text());
        button->setIcon(m_launcher.IconForWindow(window->AppId(), window->Icon()));
        button->setChecked(window->IsActive() && !window->IsMinimized());
        if (auto* group = m_groups.value(ProgramOf(*window)); group || !button->property("program").isValid() || button->property("program").toString() != ProgramOf(*window)) {
            button->setProperty("program", ProgramOf(*window));
            m_regroup.start(0);
        }
    };
    update();
    connect(window, &ShellWindow::Changed, button, update);
    auto* flashes = new QTimer(button);
    flashes->setInterval(100);
    auto const flash = [window, button, flashes] {
        auto const time = window->AttentionTime();
        button->SetFlash(FlashStrength(time));
        time >= 0 && time < FlashTime * Flashes ? (flashes->isActive() ? void() : flashes->start()) : flashes->stop();
    };
    connect(flashes, &QTimer::timeout, button, flash);
    connect(window, &ShellWindow::Changed, button, flash);
    connect(button, &QAbstractButton::clicked, window, [window, button] {
        if (window->IsActive() && !window->IsMinimized())
            window->SetMinimized(true);
        else
            window->Activate();
        // The compositor decides; its answer will update the button.
        button->setChecked(window->IsActive() && !window->IsMinimized());
    });
    connect(button, &QWidget::customContextMenuRequested, window, [this, window, button](QPoint position) {
        ShowWindowMenu(window, button->mapToGlobal(position));
    });
}

bool TaskbarWindow::eventFilter(QObject* object, QEvent* event)
{
    if (HoverButton(object, event))
        return true;
    auto const type = event->type();
    if (type == QEvent::Move || type == QEvent::Resize || type == QEvent::Paint) {
        // Minimized windows fly to their button.
        auto* button = static_cast<TaskButton*>(object);
        if (auto* window = m_buttons.key(button)) {
            if (!button->isHidden())
                window->SetButton(*button);
        } else if (auto const program = m_groups.key(button); !program.isEmpty()) {
            for (auto* each : WindowsOf(program))
                each->SetButton(*button);
        }
    }
    return QWidget::eventFilter(object, event);
}

// The Control Panel is a part of Explorer, except in Windows 7.
QString TaskbarWindow::ProgramOf(ShellWindow const& window) const
{
    auto const id = window.AppId().toLower();
    // Windows XP shows some folders with icons of their own.
    static QSet<QString> const s_parts { QStringLiteral("org.vitre32.controlpanel"), QStringLiteral("org.vitre32.mycomputer"), QStringLiteral("org.vitre32.mydocuments"), QStringLiteral("org.vitre32.recyclebin") };
    return s_parts.contains(id) ? QStringLiteral("org.vitre32.filemanager") : id;
}

QList<ShellWindow*> TaskbarWindow::WindowsOf(QString const& program) const
{
    QList<ShellWindow*> windows;
    for (auto* window : m_shell.Windows()) {
        if (ProgramOf(*window) == program)
            windows << window;
    }
    return windows;
}

void TaskbarWindow::Regroup()
{
    QHash<QString, int> counts;
    for (auto* window : m_shell.Windows())
        ++counts[ProgramOf(*window)];
    QStringList grouped;
    if (HasSevenLook()) {
        for (auto* button : std::as_const(m_buttons))
            button->hide();
        for (auto* button : std::as_const(m_groups))
            button->hide();
        return;
    }
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    if ((HasVistaLook() || XdgPaths::Edition() == "XP") && settings.GetBool("Taskbar", "Group").value_or(true)) {
        // Those of the program with the most windows first, until all have space
        int buttons = int(m_shell.Windows().size());
        auto const room = m_windowLayout->geometry().size();
        while (IsVerticalBar() ? buttons * 30 > room.height() : buttons * s_leastWidth > room.width()) {
            QString most;
            for (auto it = counts.cbegin(); it != counts.cend(); ++it) {
                if (it.value() > 1 && !it.key().isEmpty() && !grouped.contains(it.key()) && (most.isEmpty() || it.value() > counts[most] || (it.value() == counts[most] && it.key() < most)))
                    most = it.key();
            }
            if (most.isEmpty())
                break;
            grouped << most;
            buttons -= counts[most] - 1;
        }
    }
    for (auto it = m_groups.begin(); it != m_groups.end();) {
        if (grouped.contains(it.key())) {
            ++it;
            continue;
        }
        it.value()->hide();
        it.value()->deleteLater();
        it = m_groups.erase(it);
    }
    for (auto const& program : std::as_const(grouped)) {
        auto*& button = m_groups[program];
        auto const windows = WindowsOf(program);
        if (!button) {
            button = MakeGroupButton(program);
            m_windowLayout->insertWidget(m_windowLayout->indexOf(m_buttons.value(windows.first())), button);
            Shape(*button);
        }
        auto const* entry = m_launcher.FindForWindow(windows.first()->AppId());
        button->setText(entry ? QString::fromStdString(entry->name) : windows.first()->AppId());
        button->setIcon(m_launcher.IconForWindow(windows.first()->AppId(), windows.first()->Icon()));
        button->SetCount(int(windows.size()));
        button->setChecked(std::ranges::any_of(windows, [](auto const* window) { return window->IsActive() && !window->IsMinimized(); }));
    }
    for (auto it = m_buttons.cbegin(); it != m_buttons.cend(); ++it)
        it.value()->setVisible(!grouped.contains(ProgramOf(*it.key())));
}

TaskButton* TaskbarWindow::MakeGroupButton(QString const& program)
{
    auto* button = new TaskButton;
    button->setCheckable(true);
    button->setContextMenuPolicy(Qt::CustomContextMenu);
    button->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    button->setMinimumWidth(24);
    button->installEventFilter(this);
    m_sorter->Watch(*button);
    connect(button, &QAbstractButton::clicked, this, [this, program] { OpenGroup(program); });
    connect(button, &QWidget::customContextMenuRequested, this, [this, program, button](QPoint position) { ShowGroupMenu(program, button->mapToGlobal(position)); });
    return button;
}

void TaskbarWindow::OpenGroup(QString const& program)
{
    auto* button = m_groups.value(program);
    if (!button)
        return;
    m_thumbnail->Leave();
    button->setChecked(true);
    auto* menu = new GroupMenu(WindowsOf(program), button->text(), button->icon(), button->width(), *m_thumbnail, this);
    connect(menu, &GroupMenu::MenuRequested, this, [this](ShellWindow* window, QPoint at) {
        QTimer::singleShot(0, window, [this, window, at] { ShowWindowMenu(window, at); });
    });
    connect(menu, &QObject::destroyed, &m_regroup, [this] { m_regroup.start(0); }); // whether it is active
    menu->ShowAbove(*button);
}

void TaskbarWindow::ShowGroupMenu(QString const& program, QPoint position)
{
    m_thumbnail->Leave();
    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    auto const forAll = [this, program](void (*act)(ShellWindow&)) {
        return [this, program, act] {
            for (auto* window : WindowsOf(program))
                act(*window);
        };
    };
    menu->addAction(tr("&Restore Group"), this, forAll([](ShellWindow& window) { window.Activate(); }));
    menu->addAction(tr("&Minimize Group"), this, forAll([](ShellWindow& window) { window.SetMinimized(true); }));
    menu->addSeparator();
    menu->addAction(tr("&Close Group"), this, forAll([](ShellWindow& window) { window.Close(); }));
    menu->popup(BesideTaskbar(*this, position, menu->sizeHint()));
}

// Pictures of the windows, once the pointer rests on their button. Returns whether
// that was all.
bool TaskbarWindow::HoverButton(QObject* object, QEvent* event)
{
    auto const type = event->type();
    if ((type != QEvent::Enter && type != QEvent::Leave && type != QEvent::ToolTip && type != QEvent::MouseButtonPress) || !HasVistaLook())
        return false;
    if (type == QEvent::Leave || type == QEvent::MouseButtonPress) {
        m_thumbnail->Leave();
        return false;
    }
    if (!Thumbnail::ArePossible())
        return false;
    if (type == QEvent::ToolTip)
        return true; // it comes with the picture
    auto* button = static_cast<TaskButton*>(object);
    QList<ShellWindow*> windows;
    if (auto* window = m_buttons.key(button)) {
        windows << window;
    } else {
        windows = WindowsOf(m_groups.key(button));
        // The one that was used last, as far as is known
        std::ranges::stable_sort(windows, [](auto const* a, auto const* b) { return a->IsActive() > b->IsActive(); });
    }
    m_thumbnail->ShowFor(windows, { button->mapToGlobal(QPoint(0, 0)), button->size() });
    return false;
}

// From the settings file:
//
//   [Taskbar]
//   StartText=Start          may be empty
//   StartIcon=/path/to/a/picture, or the name of an icon
void TaskbarWindow::LoadStartButton()
{
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    auto const name = QString::fromStdString(settings.Get("Taskbar", "StartIcon").value_or(""));
    auto icon = name.startsWith(QLatin1Char('/')) ? QIcon(name) : name.isEmpty() ? QIcon() : QIcon::fromTheme(name);
    if (icon.pixmap(16, 16).isNull())
        icon = LogoIcon();
    m_startButton->setIcon(icon);
    m_startButton->setText(QString::fromStdString(settings.Get("Taskbar", "StartText").value_or(tr("Start", "button").toStdString())).left(40));
    m_startButton->setAccessibleName(tr("Start"));
    m_startButton->setFixedSize(m_startButton->sizeHint());
}

void TaskbarWindow::dragEnterEvent(QDragEnterEvent* event)
{
    if (event->mimeData()->hasUrls())
        event->acceptProposedAction();
}

void TaskbarWindow::dropEvent(QDropEvent* event)
{
    if (HasSevenLook()) {
        for (auto const& url : event->mimeData()->urls()) {
            if (auto const id = url.fileName(); m_launcher.Find(id))
                m_superBar->SetPinned(id, true);
        }
    } else {
        m_quickLaunch->Add(event->mimeData()->urls());
    }
    event->acceptProposedAction();
}

// Pressing a button to drag it took the keyboard away from the window that had it.
void TaskbarWindow::ReturnFocus()
{
    for (auto* window : m_shell.Windows()) {
        if (window->IsActive() && !window->IsMinimized())
            window->Activate();
    }
}

void TaskbarWindow::RemoveWindow(ShellWindow* window)
{
    m_thumbnail->Leave();
    if (auto* button = m_buttons.take(window))
        delete button;
    m_regroup.start(0);
}

void TaskbarWindow::ShowWindowMenu(ShellWindow* window, QPoint position)
{
    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    connect(window, &QObject::destroyed, menu, &QWidget::close);
    // `window` as the context: nothing happens if it closes first.
    // The same as on a titlebar.
    bool const plain = !window->IsMinimized() && !window->IsMaximized();
    menu->addAction(tr("&Restore"), window, [window] {
        if (window->IsMinimized())
            window->Activate();
        else
            window->SetMaximized(false);
    })->setEnabled(!plain);
    menu->addAction(tr("&Move"), window, [window] { window->Move(); }, Qt::QueuedConnection)->setEnabled(plain);
    menu->addAction(tr("Mi&nimize"), window, [window] { window->SetMinimized(true); })->setEnabled(!window->IsMinimized());
    menu->addAction(tr("Ma&ximize"), window, [window] {
        if (window->IsMinimized())
            window->Activate();
        window->SetMaximized(true);
    })->setEnabled(!window->IsMaximized());
    menu->addSeparator();
    auto* onTop = menu->addAction(tr("Always on &Top"), window, [window] { window->SetAlwaysOnTop(!window->IsAlwaysOnTop()); });
    onTop->setCheckable(true);
    onTop->setChecked(window->IsAlwaysOnTop());
    menu->addSeparator();
    if (int const count = m_shell.WorkspaceCount(); count > 1) {
        auto* workspaces = menu->addMenu(tr("Move to &Workspace"));
        for (int i = 0; i < count; ++i)
            workspaces->addAction(QStringLiteral("&%1").arg(i + 1), window, [window, i] { window->MoveToWorkspace(i); });
    }
    if (auto const* entry = m_launcher.FindForWindow(window->AppId()); entry && !HasSevenLook() && !m_quickLaunch->Contains(*entry))
        menu->addAction(tr("&Add to Quick Launch"), window, [this, entry = *entry] { m_quickLaunch->Add(entry); });
    menu->addSeparator();
    menu->addAction(tr("&Close"), window, [window] { window->Close(); });
    menu->addAction(tr("&End Task"), window, [window] { EndTask(*window); });
    menu->popup(BesideTaskbar(*this, position, menu->sizeHint()));
}

void TaskbarWindow::contextMenuEvent(QContextMenuEvent* event)
{
    auto const run = [](char const* program) { Launcher::Run({ QCoreApplication::applicationDirPath() + QLatin1Char('/') + QLatin1String(program) }); };
    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    if (HasSevenLook()) {
        m_toolbars->FillMenu(*menu->addMenu(tr("&Toolbars")));
        menu->addSeparator();
    } else {
    auto* toolbars = menu->addMenu(tr("&Toolbars"));
    auto* quickLaunch = toolbars->addAction(tr("Quick Launch"), this, [this] {
        auto settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
        settings.Set("Taskbar", "ShowQuickLaunch", m_quickLaunch->isHidden() ? "true" : "false");
        settings.Save(XdgPaths::SettingsFile());
    });
    quickLaunch->setCheckable(true);
    quickLaunch->setChecked(!m_quickLaunch->isHidden());
    menu->addSeparator();
    }
    // The entries of the menu 205 of explorer.exe in each version
    if (auto const* clock = findChild<ClockWidget*>(); clock && clock->isVisible() && clock->rect().contains(clock->mapFromGlobal(event->globalPos()))) {
        menu->setDefaultAction(menu->addAction(tr("&Adjust Date/Time"), this, [run] { run("ClockSettings"); }));
        if (XdgPaths::Edition() != "2000")
            menu->addSeparator();
    }
    using Arrangement = ShellClient::Arrangement;
    auto const windows = m_shell.Windows();
    // That of Windows 7 also brings them back.
    bool const areAllAway = XdgPaths::IsSince("7") && !windows.isEmpty() && std::ranges::all_of(windows, [](auto const* window) { return window->IsMinimized(); });
    bool const hasWindows = !windows.isEmpty() && !areAllAway;
    bool const isVista = XdgPaths::IsSince("Vista");
    bool const isSeven = XdgPaths::IsSince("7");
    for (auto const& [text, arrangement] : { std::pair { isSeven ? tr("Casca&de windows") : isVista ? tr("Casca&de Windows") : tr("Ca&scade Windows"), Arrangement::Cascade },
             { isSeven ? tr("Show windows s&tacked") : isVista ? tr("Show Windows S&tacked") : tr("Tile Windows &Horizontally"), Arrangement::TileHorizontally },
             { isSeven ? tr("Show windows s&ide by side") : isVista ? tr("Show Windows S&ide by Side") : tr("Tile Windows V&ertically"), Arrangement::TileVertically } })
        menu->addAction(text, this, [this, arrangement] { m_shell.ArrangeWindows(arrangement); })->setEnabled(hasWindows);
    if (XdgPaths::Edition() == "2000")
        menu->addSeparator();
    if (areAllAway)
        menu->addAction(tr("&Show open windows"), this, [this] {
            for (auto* window : m_shell.Windows())
                window->SetMinimized(false);
        });
    else
        menu->addAction(XdgPaths::Edition() == "2000" ? tr("&Minimize All Windows") : XdgPaths::IsSince("7") ? tr("&Show the desktop") : tr("&Show the Desktop"), this, [this] {
            for (auto* window : m_shell.Windows())
                window->SetMinimized(true);
        })->setEnabled(hasWindows || XdgPaths::Edition() == "XP");
    menu->addSeparator();
    menu->addAction(XdgPaths::Edition() == "2000" ? tr("Tas&k Manager...") : isSeven ? tr("Start Tas&k Manager") : tr("Tas&k Manager"), this, [run] { run("SystemMonitor"); });
    menu->addSeparator();
    if (XdgPaths::Edition() != "2000") {
        auto* lock = menu->addAction(XdgPaths::IsSince("7") ? tr("&Lock the taskbar") : tr("&Lock the Taskbar"), this, [] {
            auto settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
            settings.Set("Taskbar", "Locked", IsLocked() ? "false" : "true");
            settings.Save(XdgPaths::SettingsFile());
        });
        lock->setCheckable(true);
        lock->setChecked(IsLocked());
    }
    menu->addAction(tr("P&roperties"), this, [run] { run("TaskbarSettings"); });
    // That of XP and 7 ends at the pointer, and lies over the taskbar.
    if ((isSeven || XdgPaths::Edition() == "XP") && BarEdge == Qt::BottomEdge)
        menu->popup(event->globalPos() - QPoint(0, menu->sizeHint().height()));
    else
        menu->popup(BesideTaskbar(*this, event->globalPos(), menu->sizeHint()));
}

void TaskbarWindow::PlaceItself()
{
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    bool const showQuickLaunch = settings.GetBool("Taskbar", "ShowQuickLaunch").value_or(XdgPaths::Edition() != "XP" && (!HasSkin() || HasVistaLook())) && !HasSevenLook();
    m_quickLaunch->setVisible(showQuickLaunch);
    m_quickLaunchGripper->setVisible(showQuickLaunch && !IsVerticalBar() && (!HasSkin() || !IsLocked()));
    if (!m_isMoving)
        LoadEdge();
    bool const onTop = settings.GetBool("Taskbar", "AlwaysOnTop").value_or(true);
    bool const autoHide = settings.GetBool("Taskbar", "AutoHide").value_or(false);
    // It is lower in the classic schemes.
    if (onTop == m_onTop && autoHide == m_autoHide && m_placedHeight == Thickness() && m_placedEdge == BarEdge)
        return;
    if (m_placedEdge != BarEdge || m_placedHeight != Thickness()) {
        ApplySkin();
        MoveLayerSurface(*this, Anchors(), SizeOn(screen()->size()));
    }
    m_placedEdge = BarEdge;
    m_placedHeight = Thickness();
    m_onTop = onTop;
    m_autoHide = autoHide;
    if (autoHide)
        m_slide.start(s_slideStep);
    else
        m_hidden = 0;
    ApplyPlace();
}

void TaskbarWindow::ApplyPlace()
{
    // Out of the way, it takes no space from the windows.
    bool const takesSpace = m_onTop && !m_autoHide;
    ApplyGlass(); // what the pointer can hit
    // Out of sight, nothing of it shall stick out above the edge.
    m_startButton->setVisible(!HasVistaLook() || m_hidden < Thickness() - 2);
    UpdateLayerSurface(*this, m_onTop ? LayerOptions::Layer::Top : LayerOptions::Layer::Bottom, takesSpace ? Thickness() : 0, -m_hidden);
    update(); // sends the change
}

// Dragging a place where nothing is takes it to the nearest edge of the screen.
void TaskbarWindow::mousePressEvent(QMouseEvent* event)
{
    QWidget::mousePressEvent(event);
    m_isPressed = event->button() == Qt::LeftButton && !IsLocked();
    m_pressedAt = event->position().toPoint();
    m_origin = mapToGlobal(QPoint(0, 0));
    if (m_isPressed)
        event->accept();
}

void TaskbarWindow::mouseMoveEvent(QMouseEvent* event)
{
    // The compositor counts from where the window was when the button went down.
    auto const at = event->position().toPoint();
    if (!m_isPressed || !(event->buttons() & Qt::LeftButton) || (!m_isMoving && (at - m_pressedAt).manhattanLength() < 3 * QApplication::startDragDistance()))
        return;
    m_isMoving = true;
    auto const area = screen()->geometry();
    double const x = double(m_origin.x() + at.x() - area.left()) / area.width();
    double const y = double(m_origin.y() + at.y() - area.top()) / area.height();
    std::pair<double, Qt::Edge> const edges[] { { 1 - y, Qt::BottomEdge }, { y, Qt::TopEdge }, { x, Qt::LeftEdge }, { 1 - x, Qt::RightEdge } };
    MoveTo(std::ranges::min_element(edges, {}, &std::pair<double, Qt::Edge>::first)->second);
}

void TaskbarWindow::mouseReleaseEvent(QMouseEvent* event)
{
    QWidget::mouseReleaseEvent(event);
    m_isPressed = false;
    if (!std::exchange(m_isMoving, false))
        return;
    auto settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    for (auto const& [edge, name] : s_edges) {
        if (edge == BarEdge)
            settings.Set("Taskbar", "Edge", name);
    }
    settings.Save(XdgPaths::SettingsFile());
}

void TaskbarWindow::MoveTo(Qt::Edge edge)
{
    if (edge == BarEdge)
        return;
    BarEdge = edge;
    PlaceItself();
}

void TaskbarWindow::enterEvent(QEnterEvent* event)
{
    QWidget::enterEvent(event);
    if (m_autoHide)
        m_slide.start(s_slideStep);
}

void TaskbarWindow::Slide()
{
    bool const wanted = !m_autoHide || underMouse() || QApplication::activePopupWidget() || QApplication::mouseButtons() != Qt::NoButton;
    int const target = wanted ? 0 : Thickness() - 2; // two rows stay, for the pointer to find
    if (m_hidden == target) {
        // Look again later whether the pointer is still there.
        if (wanted && m_autoHide)
            m_slide.start(500);
        else
            m_slide.stop();
        return;
    }
    m_slide.start(s_slideStep);
    m_hidden = m_hidden < target ? std::min(target, m_hidden + 5) : std::max(target, m_hidden - 9);
    ApplyPlace();
}

void TaskbarWindow::OpenSystemMenu()
{
    if (m_hidden > 0) {
        m_hidden = 0;
        ApplyPlace();
        m_slide.start(500);
    }
    auto* menu = CurrentMenu();
    if (menu->isVisible()) {
        menu->close();
        return;
    }
    m_panel->Refresh();
    if (m_orbMenu)
        m_orbMenu->Refresh();
    m_thumbnail->Leave();
    m_startButton->setDown(true);
    // The menu fills itself when shown; its size is needed before that.
    menu->ensurePolished();
    auto const corner = m_startButton->mapToGlobal(QPoint(0, 0));
    menu->popup(BesideTaskbar(*this, corner, menu->sizeHint()) + QPoint(0, menu == m_menu && BarEdge == Qt::BottomEdge ? 2 : menu == m_orbMenu && BarEdge == Qt::TopEdge ? -OrbMenu::Overhang() : 0)); // whose picture is above it
}

// From beside the Start button to the tray, as far as it is lighter
QRect TaskbarWindow::BandArea() const
{
    auto const area = m_superBar->geometry();
    auto const bar = rect().marginsRemoved(OrbMargins()); // without what the Start button needs above it
    return IsVerticalBar() ? QRect(0, area.top() - 1, width(), area.height() + 12) : QRect(area.left(), bar.top(), area.width() + 11, bar.height());
}

void TaskbarWindow::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    auto const& theme = ThemeWatcher::Instance().Current();
    std::string const side = BarEdge == Qt::BottomEdge ? "bottom" : BarEdge == Qt::TopEdge ? "top" : BarEdge == Qt::LeftEdge ? "left" : "right";
    if (HasVistaLook()) {
        painter.setCompositionMode(QPainter::CompositionMode_Source);
        painter.fillRect(rect(), Qt::transparent);
        painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
        QtCanvas canvas(painter);
        // Behind the buttons of programs, that of Windows 7 is lighter.
        std::string const band = std::string("taskband2composited::taskband2.") + (BarEdge == Qt::BottomEdge ? "1" : BarEdge == Qt::TopEdge ? "2" : BarEdge == Qt::LeftEdge ? "3" : "4");
        QRect const programs = HasSevenLook() && HasGlassLook() && theme.GetSkin()->Has(band.c_str()) ? BandArea() : QRect();
        if (!programs.isEmpty()) {
            theme.GetSkin()->Draw(canvas, FromQRect(programs), band);
            painter.setClipRegion(QRegion(rect()) - programs - m_showDesktop->geometry());
        }
        theme.GetSkin()->Draw(canvas, FromQRect(rect().marginsRemoved(OrbMargins())), (HasSevenLook() ? (HasGlassLook() ? "taskbar2composited::taskbar.background" : "taskbar2::taskbar.background") : HasGlassLook() ? "taskbarcomposited::taskbar.background" : "taskbar.background") + side);
        return;
    }
    if (HasSkin()) {
        QtCanvas canvas(painter);
        theme.GetSkin()->Draw(canvas, FromQRect(rect()), "taskbar.background" + side);
        return;
    }
    painter.fillRect(rect(), ToQColor(theme[ColorRole::ButtonFace]));
    auto const line = [&](QRect const& where, ColorRole color) { painter.fillRect(where, ToQColor(theme[color])); };
    switch (BarEdge) {
    case Qt::BottomEdge:
        line({ 0, 1, width(), 1 }, ColorRole::ButtonHilight);
        break;
    case Qt::RightEdge:
        line({ 1, 0, 1, height() }, ColorRole::ButtonHilight);
        break;
    case Qt::TopEdge:
        line({ 0, height() - 2, width(), 1 }, ColorRole::ButtonShadow);
        line({ 0, height() - 1, width(), 1 }, ColorRole::ButtonDkShadow);
        break;
    case Qt::LeftEdge:
        line({ width() - 2, 0, 1, height() }, ColorRole::ButtonShadow);
        line({ width() - 1, 0, 1, height() }, ColorRole::ButtonDkShadow);
        break;
    }
}

}
