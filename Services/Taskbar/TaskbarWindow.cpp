// SPDX-License-Identifier: BSD-2-Clause
#include "TaskbarWindow.h"

#include "ClockWidget.h"
#include "Logo.h"
#include "ButtonSorter.h"
#include "Dialogs.h"
#include "EndTask.h"
#include "SecurityWindow.h"
#include "BatteryApplet.h"
#include "Gripper.h"
#include "HardwareApplet.h"
#include "NetworkApplet.h"
#include "QuickLaunch.h"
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
#include <QHBoxLayout>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>

#include <algorithm>

namespace Vitre {

static constexpr int s_slideStep = 15; // milliseconds

namespace {

// Around the clock and the icons beside it
class TrayFrame final : public QWidget {
protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        QtCanvas canvas(painter);
        auto const& theme = ThemeWatcher::Instance().Current();
        if (auto const* skin = theme.GetSkin(); !skin || !skin->Draw(canvas, FromQRect(rect()), "traynotifyhoriz::traynotify.background"))
            StylePainter::DrawFrame(canvas, FromQRect(rect()), theme, FrameStyle::SunkenPanel);
    }
};

}

bool TaskbarWindow::HasSkin()
{
    auto const* skin = ThemeWatcher::Instance().Current().GetSkin();
    return skin && skin->Has("taskbar.backgroundbottom");
}

int TaskbarWindow::Height() { return HasSkin() ? 30 : 28; }

QMenu* TaskbarWindow::CurrentMenu() const
{
    auto const* skin = ThemeWatcher::Instance().Current().GetSkin();
    return skin && skin->Has("startpanel.userpane") ? static_cast<QMenu*>(m_panel) : m_menu;
}

TaskbarWindow::TaskbarWindow()
    : m_startButton(new TaskButton(this))
    , m_menu(new StartMenu(m_launcher, m_shell, this))
    , m_panel(new StartPanel(m_launcher, m_shell, *m_menu, this))
{
    setWindowTitle(QStringLiteral("Taskbar"));
    setFixedHeight(Height());
    setAcceptDrops(true); // for Quick Launch, which has no width while it is empty
    setAttribute(Qt::WA_AlwaysShowToolTips); // a panel is never the active window

    auto* layout = new QHBoxLayout(this);
    // The measures are those of Windows 2000.
    layout->setContentsMargins(2, 4, 2, 2);
    layout->setSpacing(0);

    m_startButton->SetBold(true);
    LoadStartButton();
    connect(&ThemeWatcher::Instance(), &ThemeWatcher::Changed, this, &TaskbarWindow::LoadStartButton);
    m_startButton->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_startButton, &QWidget::customContextMenuRequested, this, [this] {
        auto* menu = new QMenu(this);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        menu->addAction(tr("&Open"), this, &TaskbarWindow::OpenSystemMenu, Qt::QueuedConnection);
        menu->addAction(tr("&Explore"), this, [] { Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/FileManager") }); });
        menu->addSeparator();
        menu->addAction(tr("P&roperties"), this, [] { Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/TaskbarSettings") }); });
        menu->popup(mapToGlobal(QPoint(m_startButton->x(), 0)) - QPoint(0, menu->sizeHint().height()));
    });
    connect(m_startButton, &QAbstractButton::pressed, this, &TaskbarWindow::OpenSystemMenu);
    for (QMenu* menu : { static_cast<QMenu*>(m_menu), static_cast<QMenu*>(m_panel) })
        connect(menu, &QMenu::aboutToHide, this, [this] { m_startButton->setDown(false); });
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

    m_windowLayout = new QHBoxLayout;
    m_windowLayout->setSpacing(3);
    m_sorter = new ButtonSorter(*m_windowLayout, this);
    connect(m_sorter, &ButtonSorter::Dropped, this, &TaskbarWindow::ReturnFocus);
    connect(m_quickLaunch, &QuickLaunch::Rearranged, this, &TaskbarWindow::ReturnFocus);
    layout->addLayout(m_windowLayout, 1);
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
}

// The measures of both
void TaskbarWindow::ApplySkin()
{
    bool const hasSkin = HasSkin();
    setFixedHeight(Height());
    layout()->setContentsMargins(hasSkin ? QMargins(0, 0, 0, 0) : QMargins(2, 4, 2, 2));
    m_tray->setFixedHeight(hasSkin ? Height() : 22);
    m_tray->layout()->setContentsMargins(hasSkin ? QMargins(19, 2, 4, 0) : QMargins(4, 1, 1, 1));
    m_windowLayout->setSpacing(hasSkin ? 0 : 3);
    m_secondGripper->setVisible(!hasSkin);
    m_quickLaunchGripper->setVisible(!hasSkin && !m_quickLaunch->isHidden());
    for (auto* button : std::as_const(m_buttons))
        button->setFixedHeight(hasSkin ? 28 : 22);
    LoadStartButton();
}

void TaskbarWindow::AddTray(QHBoxLayout& layout)
{
    auto* tray = new TrayFrame;
    m_tray = tray;
    auto* row = new QHBoxLayout(tray);
    row->setContentsMargins(3, 0, 0, 0);
    row->setSpacing(2);
    row->addWidget(new WorkspacePicker(m_shell));
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    if (settings.GetBool("Taskbar", "Graphs").value_or(false)) {
        for (auto const& info : m_applets.Applets())
            row->addWidget(new AppletWidget(m_applets.CreateApplet(info.id), 17));
    }
    row->addWidget(new TrayWidget);
    auto* volume = new VolumeApplet;
    connect(&m_shell, &ShellClient::VolumeKeyPressed, volume, &VolumeApplet::Step);
    row->addWidget(new HardwareApplet);
    auto* network = new NetworkApplet;
    connect(network, &NetworkApplet::ViewNetworks, this, &WirelessWindow::Open);
    row->addWidget(network);
    row->addWidget(new BatteryApplet);
    row->addWidget(volume);
    row->addWidget(new ClockWidget);
    layout.addSpacing(2);
    layout.addWidget(tray);
}

void TaskbarWindow::AddWindow(ShellWindow* window)
{
    auto* button = new TaskButton;
    button->setCheckable(true);
    button->setContextMenuPolicy(Qt::CustomContextMenu);
    button->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    button->setMinimumWidth(24);
    button->setMaximumWidth(160);
    button->setFixedHeight(HasSkin() ? 28 : 22);
    m_buttons.insert(window, button);
    button->installEventFilter(this);
    m_sorter->Watch(*button);
    // Before the stretch, which keeps the buttons to the left.
    m_windowLayout->insertWidget(m_windowLayout->count() - 1, button, 1000);

    auto const update = [this, window, button] {
        button->setText(window->Title().isEmpty() ? window->AppId() : window->Title());
        button->setToolTip(button->text());
        button->setIcon(Launcher::IconFor(m_launcher.FindForWindow(window->AppId())));
        button->setChecked(window->IsActive() && !window->IsMinimized());
    };
    update();
    connect(window, &ShellWindow::Changed, button, update);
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
    auto const type = event->type();
    if (type == QEvent::Move || type == QEvent::Resize || type == QEvent::Paint) {
        // Minimized windows fly to their button.
        auto* button = static_cast<TaskButton*>(object);
        if (auto* window = m_buttons.key(button))
            window->SetButton(*button);
    }
    return QWidget::eventFilter(object, event);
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
    m_startButton->setText(QString::fromStdString(settings.Get("Taskbar", "StartText").value_or(tr("Start").toStdString())).left(40));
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
    m_quickLaunch->Add(event->mimeData()->urls());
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
    if (auto* button = m_buttons.take(window))
        delete button;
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
    if (auto const* entry = m_launcher.FindForWindow(window->AppId()); entry && !m_quickLaunch->Contains(*entry))
        menu->addAction(tr("&Add to Quick Launch"), window, [this, entry = *entry] { m_quickLaunch->Add(entry); });
    menu->addSeparator();
    menu->addAction(tr("&Close"), window, [window] { window->Close(); });
    menu->addAction(tr("&End Task"), window, [window] { EndTask(*window); });
    menu->popup(QPoint(position.x(), mapToGlobal(QPoint(0, 0)).y() - menu->sizeHint().height()));
}

void TaskbarWindow::contextMenuEvent(QContextMenuEvent* event)
{
    auto const run = [](char const* program) { Launcher::Run({ QCoreApplication::applicationDirPath() + QLatin1Char('/') + QLatin1String(program) }); };
    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    auto* toolbars = menu->addMenu(tr("&Toolbars"));
    auto* quickLaunch = toolbars->addAction(tr("Quick Launch"), this, [this] {
        auto settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
        settings.Set("Taskbar", "ShowQuickLaunch", m_quickLaunch->isHidden() ? "true" : "false");
        settings.Save(XdgPaths::SettingsFile());
    });
    quickLaunch->setCheckable(true);
    quickLaunch->setChecked(!m_quickLaunch->isHidden());
    menu->addSeparator();
    menu->setDefaultAction(menu->addAction(tr("&Adjust Date/Time"), this, [run] { run("ClockSettings"); }));
    using Arrangement = ShellClient::Arrangement;
    bool const hasWindows = !m_shell.Windows().isEmpty();
    for (auto const& [text, arrangement] : { std::pair { tr("Ca&scade Windows"), Arrangement::Cascade },
             { tr("Tile Windows &Horizontally"), Arrangement::TileHorizontally }, { tr("Tile Windows V&ertically"), Arrangement::TileVertically } })
        menu->addAction(text, this, [this, arrangement] { m_shell.ArrangeWindows(arrangement); })->setEnabled(hasWindows);
    menu->addSeparator();
    menu->addAction(tr("&Minimize All Windows"), this, [this] {
        for (auto* window : m_shell.Windows())
            window->SetMinimized(true);
    })->setEnabled(hasWindows);
    menu->addSeparator();
    menu->addAction(tr("&Task Manager..."), this, [run] { run("SystemMonitor"); });
    menu->addSeparator();
    menu->addAction(tr("P&roperties"), this, [run] { run("TaskbarSettings"); });
    menu->popup(QPoint(event->globalPos().x(), mapToGlobal(QPoint(0, 0)).y() - menu->sizeHint().height()));
}

void TaskbarWindow::PlaceItself()
{
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    bool const showQuickLaunch = settings.GetBool("Taskbar", "ShowQuickLaunch").value_or(!HasSkin());
    m_quickLaunch->setVisible(showQuickLaunch);
    m_quickLaunchGripper->setVisible(showQuickLaunch && !HasSkin()); // Windows XP locks the taskbar
    bool const onTop = settings.GetBool("Taskbar", "AlwaysOnTop").value_or(true);
    bool const autoHide = settings.GetBool("Taskbar", "AutoHide").value_or(false);
    // It is lower in the classic schemes.
    if (onTop == m_onTop && autoHide == m_autoHide && m_placedHeight == Height())
        return;
    m_placedHeight = Height();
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
    UpdateLayerSurface(*this, m_onTop ? LayerOptions::Layer::Top : LayerOptions::Layer::Bottom, takesSpace ? Height() : 0, -m_hidden);
    update(); // sends the change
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
    int const target = wanted ? 0 : Height() - 2; // two rows stay, for the pointer to find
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
    m_startButton->setDown(true);
    // The menu fills itself when shown; its size is needed before that.
    menu->ensurePolished();
    auto const corner = m_startButton->mapToGlobal(QPoint(0, 0));
    menu->popup(QPoint(corner.x(), mapToGlobal(QPoint(0, 0)).y() - menu->sizeHint().height() + (menu == m_menu ? 2 : 0)));
}

void TaskbarWindow::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    auto const& theme = ThemeWatcher::Instance().Current();
    if (HasSkin()) {
        QtCanvas canvas(painter);
        theme.GetSkin()->Draw(canvas, FromQRect(rect()), "taskbar.backgroundbottom");
        return;
    }
    painter.fillRect(rect(), ToQColor(theme[ColorRole::ButtonFace]));
    painter.fillRect(0, 1, width(), 1, ToQColor(theme[ColorRole::ButtonHilight]));
}

}
