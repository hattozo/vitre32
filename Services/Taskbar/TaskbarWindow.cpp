// SPDX-License-Identifier: BSD-2-Clause
#include "TaskbarWindow.h"

#include "ClockWidget.h"
#include "Logo.h"
#include "ButtonSorter.h"
#include "QuickLaunch.h"
#include "TrayWidget.h"
#include "VolumeApplet.h"
#include "WorkspacePicker.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreTheme/StylePainter.h>

#include <QApplication>
#include <QCoreApplication>
#include <QEvent>
#include <QFrame>
#include <QDragEnterEvent>
#include <QHBoxLayout>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>

namespace Vitre {

TaskbarWindow::TaskbarWindow()
    : m_startButton(new TaskButton(this))
    , m_menu(new SystemMenu(m_launcher, m_shell, this))
{
    setWindowTitle(QStringLiteral("Taskbar"));
    setFixedHeight(Height);
    setAcceptDrops(true); // for Quick Launch, which has no width while it is empty
    setAttribute(Qt::WA_AlwaysShowToolTips); // a panel is never the active window

    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(3, 3, 3, 1);
    layout->setSpacing(3);

    m_startButton->SetBold(true);
    LoadStartButton();
    connect(&ThemeWatcher::Instance(), &ThemeWatcher::Changed, this, &TaskbarWindow::LoadStartButton);
    m_startButton->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_startButton, &QWidget::customContextMenuRequested, this, [this] {
        auto* menu = new QMenu(this);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        menu->addAction(QIcon::fromTheme(QStringLiteral("preferences-system")), tr("&Customize..."), this,
            [] { Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/TaskbarSettings") }); });
        menu->popup(mapToGlobal(QPoint(m_startButton->x(), 0)) - QPoint(0, menu->sizeHint().height()));
    });
    connect(m_startButton, &QAbstractButton::pressed, this, &TaskbarWindow::OpenSystemMenu);
    connect(m_menu, &QMenu::aboutToHide, this, [this] { m_startButton->setDown(false); });
    connect(&m_shell, &ShellClient::SystemMenuRequested, this, &TaskbarWindow::OpenSystemMenu);
    layout->addWidget(m_startButton);
    connect(&m_shell, &ShellClient::ScreenshotRequested, this, [](int kind) {
        static char const* const kinds[] = { "desktop", "region", "window", "screen" };
        if (kind >= 0 && kind < 4)
            Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/Shot"), QStringLiteral("--show"), QLatin1String(kinds[kind]) });
    });

    m_quickLaunch = new QuickLaunch(m_launcher);
    layout->addWidget(m_quickLaunch);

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
}

void TaskbarWindow::AddTray(QHBoxLayout& layout)
{
    auto* tray = new QFrame;
    tray->setFrameStyle(int(QFrame::Panel) | int(QFrame::Sunken));
    tray->setLineWidth(1);
    tray->setFixedHeight(21);
    auto* row = new QHBoxLayout(tray);
    row->setContentsMargins(3, 0, 3, 0);
    row->setSpacing(3);
    row->addWidget(new WorkspacePicker(m_shell));
    row->addWidget(new TrayWidget);
    auto* volume = new VolumeApplet;
    connect(&m_shell, &ShellClient::VolumeKeyPressed, volume, &VolumeApplet::Step);
    row->addWidget(volume);
    for (auto const& info : m_applets.Applets())
        row->addWidget(new AppletWidget(m_applets.CreateApplet(info.id), 17));
    layout.addWidget(tray);
    layout.addWidget(new ClockWidget);
    auto* desktop = new TaskButton;
    desktop->SetFlat(true);
    desktop->setFixedSize(24, 24);
    desktop->setIcon(QIcon::fromTheme(QStringLiteral("user-desktop")));
    desktop->setToolTip(tr("Show Desktop"));
    connect(desktop, &QAbstractButton::clicked, &m_shell, &ShellClient::ToggleShowDesktop);
    layout.addWidget(desktop);
}

void TaskbarWindow::AddWindow(ShellWindow* window)
{
    auto* button = new TaskButton;
    button->setCheckable(true);
    button->setContextMenuPolicy(Qt::CustomContextMenu);
    button->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    button->setMinimumWidth(24);
    button->setMaximumWidth(140);
    button->setFixedHeight(21);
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
    // As in SerenityOS, and the same as on a titlebar.
    auto const icon = [](char const* name) { return QIcon::fromTheme(QLatin1String(name)); };
    if (window->IsMinimized())
        menu->addAction(icon("window-restore"), tr("&Unminimize"), window, [window] { window->Activate(); });
    else
        menu->addAction(icon("window-minimize"), tr("Mi&nimize"), window, [window] { window->SetMinimized(true); });
    menu->addAction(icon(window->IsMaximized() ? "window-restore" : "window-maximize"), window->IsMaximized() ? tr("&Restore") : tr("Ma&ximize"), window,
        [window] { window->SetMaximized(!window->IsMaximized()); });
    menu->addAction(icon("transform-move"), tr("&Move"), window, [window] { window->Move(); }, Qt::QueuedConnection);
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
    menu->addAction(icon("window-close"), tr("&Close"), window, [window] { window->Close(); });
    menu->popup(QPoint(position.x(), mapToGlobal(QPoint(0, 0)).y() - menu->sizeHint().height()));
}

void TaskbarWindow::OpenSystemMenu()
{
    if (m_menu->isVisible()) {
        m_menu->close();
        return;
    }
    m_startButton->setDown(true);
    // The menu fills itself when shown; its size is needed before that.
    m_menu->ensurePolished();
    auto const corner = m_startButton->mapToGlobal(QPoint(0, 0));
    m_menu->popup(QPoint(corner.x(), mapToGlobal(QPoint(0, 0)).y() - m_menu->sizeHint().height() + 1));
}

void TaskbarWindow::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    auto const& theme = ThemeWatcher::Instance().Current();
    painter.fillRect(rect(), ToQColor(theme[ColorRole::ButtonFace]));
    painter.fillRect(0, 1, width(), 1, ToQColor(theme[ColorRole::ButtonHilight]));
}

}
