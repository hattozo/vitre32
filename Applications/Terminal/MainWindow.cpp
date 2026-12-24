// SPDX-License-Identifier: BSD-2-Clause
#include "MainWindow.h"

#include "SettingsTabs.h"

#include <LibVitre32QtTheme/ThemeWatcher.h>

#include <QApplication>
#include <QBoxLayout>
#include <QCheckBox>
#include <QCloseEvent>
#include <QLineEdit>
#include <QMenuBar>
#include <QMessageBox>
#include <QProcess>
#include <QTabWidget>
#include <QToolButton>

namespace Vitre32 {

MainWindow::MainWindow()
    : m_tabs(new QTabWidget)
    , m_contextMenu(new QMenu(this))
{
    setWindowIcon(QIcon::fromTheme(QStringLiteral("utilities-terminal")));
    m_tabs->setDocumentMode(true);
    m_tabs->setTabBarAutoHide(true);
    m_tabs->setTabsClosable(true);
    m_tabs->setMovable(true);
    m_tabs->setFocusPolicy(Qt::NoFocus);
    setCentralWidget(m_tabs);
    connect(m_tabs, &QTabWidget::currentChanged, this, [this] {
        Update();
        if (auto* terminal = Current())
            terminal->setFocus();
    });
    connect(m_tabs, &QTabWidget::tabCloseRequested, this, &MainWindow::CloseTab);
    AddMenus();
}

TerminalView* MainWindow::Current() const { return static_cast<TerminalView*>(m_tabs->currentWidget()); }

void MainWindow::AddMenus()
{
    auto const icon = [](char const* name) { return QIcon::fromTheme(QLatin1String(name)); };
    auto const settings = [this, icon](QMenu* menu) { menu->addAction(icon("preferences-system"), tr("Terminal &Settings"), this, &MainWindow::ShowSettings); };
    auto const onCurrent = [this](auto action) {
        return [this, action] {
            if (auto* terminal = Current())
                action(*terminal);
        };
    };

    auto* file = menuBar()->addMenu(tr("&File"));
    file->addAction(icon("utilities-terminal"), tr("Open New &Terminal"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_N), this, [this] {
        auto const* terminal = Current();
        QProcess::startDetached(QCoreApplication::applicationFilePath(), {}, terminal ? terminal->WorkingDirectory() : QString());
    });
    file->addAction(icon("tab-new"), tr("New T&ab"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_T), this, &MainWindow::OpenTab);
    file->addAction(icon("window-close"), tr("&Close Tab"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_W), this, [this] { CloseTab(m_tabs->currentIndex()); });
    settings(file);
    file->addSeparator();
    file->addAction(icon("application-exit"), tr("&Quit"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Q), this, &QWidget::close);

    auto* edit = menuBar()->addMenu(tr("&Edit"));
    m_copy = edit->addAction(icon("edit-copy"), tr("&Copy"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_C), this, onCurrent([](TerminalView& t) { t.Copy(); }));
    auto* paste = edit->addAction(icon("edit-paste"), tr("&Paste"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_V), this, onCurrent([](TerminalView& t) { t.Paste(); }));
    edit->addAction(icon("edit-select-all"), tr("Select &All"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_A), this, onCurrent([](TerminalView& t) { t.SelectAll(); }));
    edit->addSeparator();
    edit->addAction(icon("edit-find"), tr("&Find..."), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_F), this, &MainWindow::ShowFind);

    auto* view = menuBar()->addMenu(tr("&View"));
    auto* fullScreen = view->addAction(icon("view-fullscreen"), tr("&Fullscreen"), QKeySequence(Qt::Key_F11), this, [this] {
        setWindowState(windowState() ^ Qt::WindowFullScreen);
        menuBar()->setVisible(!isFullScreen());
    });
    addAction(fullScreen); // works while the menus are hidden
    auto* clear = view->addAction(tr("Clear Including &History"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_K), this, onCurrent([](TerminalView& t) { t.ClearIncludingHistory(); }));
    view->addSeparator();
    auto* larger = view->addAction(icon("zoom-in"), tr("Zoom &In"), this, onCurrent([](TerminalView& t) { t.ZoomBy(1); }));
    larger->setShortcuts({ QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Plus), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Equal) });
    auto* smaller = view->addAction(icon("zoom-out"), tr("Zoom &Out"), this, onCurrent([](TerminalView& t) { t.ZoomBy(-1); }));
    smaller->setShortcuts({ QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Underscore), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Minus) });
    view->addAction(icon("zoom-original"), tr("&Reset Zoom"), this, onCurrent([](TerminalView& t) { t.ZoomBy(0); }));
    view->addSeparator();
    auto const go = [this](int step) { m_tabs->setCurrentIndex((m_tabs->currentIndex() + step + m_tabs->count()) % std::max(1, m_tabs->count())); };
    view->addAction(tr("&Previous Tab"), QKeySequence(Qt::CTRL | Qt::Key_PageUp), this, [go] { go(-1); });
    view->addAction(tr("&Next Tab"), QKeySequence(Qt::CTRL | Qt::Key_PageDown), this, [go] { go(1); });

    auto* help = menuBar()->addMenu(tr("&Help"));
    help->addAction(icon("utilities-terminal"), tr("&About Terminal"), this,
        [this] { QMessageBox::about(this, tr("About Terminal"), tr("Terminal\n\nPart of Vitre32 %1").arg(QStringLiteral(VITRE32_VERSION))); });

    m_contextMenu->addAction(m_copy);
    m_contextMenu->addAction(paste);
    m_contextMenu->addSeparator();
    m_contextMenu->addAction(clear);
    m_contextMenu->addSeparator();
    settings(m_contextMenu);
}

QString MainWindow::AddTerminal(QStringList const& command, QString const& directory, bool keepOpen)
{
    auto* terminal = new TerminalView;
    terminal->SetContextMenu(m_contextMenu);
    terminal->SetKeepOpen(keepOpen);
    if (m_tabs->count() == 0) {
        // As SerenityOS's, before the program learns its size.
        terminal->resize(terminal->SizeFor(80, 25));
    } else {
        terminal->resize(Current()->size());
    }
    if (auto const error = terminal->Start(command, directory); !error.isEmpty()) {
        delete terminal;
        return error;
    }
    connect(terminal, &TerminalView::TitleChanged, this, &MainWindow::Update);
    connect(terminal, &TerminalView::SelectionChanged, this, &MainWindow::Update);
    connect(terminal, &TerminalView::Exited, this, [this, terminal] {
        delete terminal;
        if (m_tabs->count() == 0)
            close();
    });
    bool const first = m_tabs->count() == 0;
    m_tabs->setCurrentIndex(m_tabs->insertTab(m_tabs->currentIndex() + 1, terminal, terminal->Title()));
    if (first) {
        // Let the layout find out what the menus need.
        ensurePolished();
        menuBar()->ensurePolished();
        terminal->setMinimumSize(terminal->SizeFor(80, 25));
        layout()->activate();
        resize(layout()->totalMinimumSize());
        terminal->setMinimumSize(terminal->SizeFor(10, 2));
    }
    terminal->setFocus();
    Update();
    return {};
}

void MainWindow::OpenTab()
{
    auto const* current = Current();
    if (auto const error = AddTerminal({}, current ? current->WorkingDirectory() : QString(), false); !error.isEmpty())
        QMessageBox::warning(this, tr("Terminal"), error);
}

void MainWindow::CloseTab(int index)
{
    auto* terminal = static_cast<TerminalView*>(m_tabs->widget(index));
    if (!terminal || !MayClose({ terminal }))
        return;
    delete terminal;
    if (m_tabs->count() == 0)
        close();
}

void MainWindow::Update()
{
    for (int i = 0; i < m_tabs->count(); ++i) {
        auto title = static_cast<TerminalView*>(m_tabs->widget(i))->Title();
        m_tabs->setTabToolTip(i, title.toHtmlEscaped());
        if (title.size() > 24)
            title = title.left(23) + QChar(0x2026);
        m_tabs->setTabText(i, title.replace(QLatin1Char('&'), QLatin1String("&&")));
    }
    auto const* terminal = Current();
    setWindowTitle(terminal ? terminal->Title() : tr("Terminal"));
    m_copy->setEnabled(terminal && terminal->HasSelection());
}

bool MainWindow::MayClose(QList<TerminalView*> const& terminals)
{
    if (!TerminalSettings::Load().confirmClose)
        return true;
    auto const busy = std::count_if(terminals.begin(), terminals.end(), [](auto const* terminal) { return terminal->IsBusy(); });
    if (busy == 0)
        return true;
    auto const text = busy == 1 ? tr("Close Terminal and kill its foreground process?") : tr("Close Terminal and kill its %1 foreground processes?").arg(busy);
    return QMessageBox::warning(this, tr("Running Process"), text, QMessageBox::Ok | QMessageBox::Cancel, QMessageBox::Cancel) == QMessageBox::Ok;
}

void MainWindow::closeEvent(QCloseEvent* event)
{
    QList<TerminalView*> terminals;
    for (int i = 0; i < m_tabs->count(); ++i)
        terminals << static_cast<TerminalView*>(m_tabs->widget(i));
    if (MayClose(terminals))
        event->accept();
    else
        event->ignore();
}

void MainWindow::ShowFind()
{
    if (!m_find) {
        m_find = new QDialog(this);
        m_find->setWindowTitle(tr("Find in Terminal"));
        m_find->setFixedSize(300, 90);
        auto* layout = new QVBoxLayout(m_find);
        layout->setContentsMargins(4, 4, 4, 4);
        auto* row = new QHBoxLayout;
        auto* text = new QLineEdit;
        text->setObjectName(QStringLiteral("text"));
        auto* up = new QToolButton;
        up->setArrowType(Qt::UpArrow);
        up->setToolTip(tr("Find the one before"));
        auto* down = new QToolButton;
        down->setArrowType(Qt::DownArrow);
        down->setToolTip(tr("Find the next one"));
        for (auto* button : { up, down })
            button->setFixedSize(25, 22);
        row->addWidget(text, 1);
        row->addWidget(up);
        row->addWidget(down);
        layout->addLayout(row);
        auto* matchCase = new QCheckBox(tr("&Case sensitive"));
        auto* wrap = new QCheckBox(tr("&Wrap around"));
        wrap->setChecked(true);
        layout->addWidget(matchCase);
        layout->addWidget(wrap);
        auto const find = [this, text, matchCase, wrap](bool forward) {
            if (auto* terminal = Current(); terminal && !text->text().isEmpty() && !terminal->Find(text->text(), forward, matchCase->isChecked(), wrap->isChecked()))
                QApplication::beep();
        };
        // Return looks upwards, where the older text is.
        connect(text, &QLineEdit::returnPressed, this, [find] { find(QApplication::keyboardModifiers() & Qt::ShiftModifier); });
        connect(up, &QToolButton::clicked, this, [find] { find(false); });
        connect(down, &QToolButton::clicked, this, [find] { find(true); });
    }
    auto* text = m_find->findChild<QLineEdit*>(QStringLiteral("text"));
    if (auto const* terminal = Current(); terminal && terminal->HasSelection())
        text->setText(terminal->SelectedText().simplified());
    text->selectAll();
    text->setFocus();
    m_find->show();
    m_find->activateWindow();
}

void MainWindow::ShowSettings()
{
    if (!m_settings) {
        m_settings = MakeSettingsWindow(this);
        m_settings->setAttribute(Qt::WA_DeleteOnClose);
        connect(m_settings, &QObject::destroyed, this, [this] { m_settings = nullptr; });
    }
    m_settings->show();
    m_settings->activateWindow();
}

}
