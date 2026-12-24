// SPDX-License-Identifier: BSD-2-Clause
#include "TaskbarWindow.h"

#include "ClockWidget.h"
#include "Logo.h"
#include "WorkspacePicker.h"

#include <LibSereneCore/XdgPaths.h>
#include <LibSereneQtTheme/QtCanvas.h>
#include <LibSereneQtTheme/ThemeWatcher.h>
#include <LibSereneTheme/BevelPainter.h>

#include <QFrame>
#include <QHBoxLayout>
#include <QPainter>
#include <QPointer>

namespace Serene {

TaskbarWindow::TaskbarWindow()
    : m_startButton(new TaskButton(this))
    , m_menu(new SystemMenu(m_launcher, m_shell, this))
{
    setWindowTitle(QStringLiteral("Taskbar"));
    setFixedHeight(Height);

    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(3, 3, 3, 1);
    layout->setSpacing(3);

    m_startButton->setIcon(LogoIcon());
    m_startButton->setText(QStringLiteral("Serene"));
    m_startButton->SetBold(true);
    m_startButton->setFixedSize(m_startButton->sizeHint());
    connect(m_startButton, &QAbstractButton::pressed, this, &TaskbarWindow::OpenSystemMenu);
    connect(m_menu, &QMenu::aboutToHide, this, [this] { m_startButton->setDown(false); });
    connect(&m_shell, &ShellClient::SystemMenuRequested, this, &TaskbarWindow::OpenSystemMenu);
    layout->addWidget(m_startButton);

    AddQuickLaunch(*layout);

    m_windowLayout = new QHBoxLayout;
    m_windowLayout->setSpacing(3);
    layout->addLayout(m_windowLayout, 1);
    m_windowLayout->addStretch(1);
    for (auto* window : m_shell.Windows())
        AddWindow(window);
    connect(&m_shell, &ShellClient::WindowAdded, this, &TaskbarWindow::AddWindow);
    connect(&m_shell, &ShellClient::WindowRemoved, this, &TaskbarWindow::RemoveWindow);

    AddTray(*layout);
}

void TaskbarWindow::AddQuickLaunch(QHBoxLayout& layout)
{
    // [Taskbar] QuickLaunch=a.desktop,b.desktop; else a few common programs.
    std::vector<DesktopEntry> entries;
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    if (auto const list = settings.Get("Taskbar", "QuickLaunch")) {
        for (auto const& id : QString::fromStdString(*list).split(QLatin1Char(','), Qt::SkipEmptyParts)) {
            if (auto const* entry = m_launcher.Find(id.trimmed()))
                entries.push_back(*entry);
        }
    } else {
        for (auto const* category : { "TerminalEmulator", "FileManager", "WebBrowser", "TextEditor" }) {
            if (auto const* entry = m_launcher.FirstInCategory(category))
                entries.push_back(*entry);
        }
    }
    auto* row = new QHBoxLayout;
    row->setSpacing(0);
    for (auto const& entry : entries) {
        auto* button = new TaskButton;
        button->SetFlat(true);
        button->setFixedSize(24, 24);
        button->setIcon(Launcher::IconFor(&entry));
        button->setToolTip(QString::fromStdString(entry.name));
        connect(button, &QAbstractButton::clicked, this, [this, entry] { m_launcher.Launch(entry); });
        row->addWidget(button);
    }
    layout.addLayout(row);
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
    for (auto const& info : m_applets.Applets())
        row->addWidget(new AppletWidget(m_applets.CreateApplet(info.id), 17));
    layout.addWidget(tray);
    layout.addWidget(new ClockWidget);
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
    if (window->IsMinimized())
        menu->addAction(tr("&Restore"), window, [window] { window->Activate(); });
    else
        menu->addAction(tr("Mi&nimize"), window, [window] { window->SetMinimized(true); });
    menu->addAction(window->IsMaximized() ? tr("Unma&ximize") : tr("Ma&ximize"), window, [window] { window->SetMaximized(!window->IsMaximized()); });
    if (int const count = m_shell.WorkspaceCount(); count > 1) {
        auto* workspaces = menu->addMenu(tr("Move to &Workspace"));
        for (int i = 0; i < count; ++i)
            workspaces->addAction(QStringLiteral("&%1").arg(i + 1), window, [window, i] { window->MoveToWorkspace(i); });
    }
    menu->addSeparator();
    menu->addAction(tr("&Close"), window, [window] { window->Close(); });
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
    painter.fillRect(rect(), ToQColor(theme[ColorRole::Button]));
    painter.fillRect(0, 1, width(), 1, ToQColor(theme[ColorRole::ThreedHighlight]));
}

}
