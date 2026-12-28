// SPDX-License-Identifier: BSD-2-Clause
#include "SearchWindow.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreExplorer/VistaBars.h>
#include <LibVitreShell/FileClipboard.h>
#include <LibVitreShell/HelpMenu.h>
#include <LibVitreShell/HumanSize.h>

#include <QActionGroup>
#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QDir>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QSplitter>
#include <QStatusBar>
#include <QTimer>
#include <QVBoxLayout>

namespace Vitre {

static constexpr char const* s_section = "SearchEverything";

EverythingWindow::EverythingWindow(QString const& text)
    : m_input(new QLineEdit)
    , m_list(new ResultList)
    , m_status(new QLabel)
    , m_state(new QLabel)
    , m_kinds(new QActionGroup(this))
{
    setWindowTitle(tr("Search Everything"));
    setWindowIcon(QIcon::fromTheme(QStringLiteral("system-search")));
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    auto* content = new QWidget;
    auto* column = new QVBoxLayout(content);
    column->setContentsMargins(0, 2, 0, 0);
    column->setSpacing(2);
    m_input->setAccessibleName(tr("Search"));
    m_input->setMaxLength(1000);
    m_input->installEventFilter(this);
    auto* top = new QHBoxLayout;
    top->setSpacing(2);
    m_filters = new QComboBox;
    m_filters->setAccessibleName(tr("Filter"));
    m_filters->setFocusPolicy(Qt::TabFocus);
    top->addWidget(m_input, 1);
    top->addWidget(m_filters);
    column->addLayout(top);
    m_middle = new QSplitter;
    m_middle->setChildrenCollapsible(false);
    m_preview = new PreviewPane;
    m_middle->addWidget(m_list);
    m_middle->addWidget(m_preview);
    m_middle->setStretchFactor(0, 1);
    m_middle->setSizes({ 500, 250 });
    column->addWidget(m_middle, 1);
    m_settled = new QTimer(this);
    m_settled->setSingleShot(true);
    m_settled->setInterval(1000);
    connect(m_settled, &QTimer::timeout, this, &EverythingWindow::KeepInHistory);
    setCentralWidget(content);
    statusBar()->addWidget(m_status, 1);
    statusBar()->addPermanentWidget(m_state);
    MakeMenus();
    MakeViewMenu();
    connect(&m_shell, &ShellClient::WindowAdded, this, [this](ShellWindow* window) {
        connect(window, &ShellWindow::Changed, this, &EverythingWindow::FindOwnWindow);
        FindOwnWindow();
    });
    connect(&m_shell, &ShellClient::WindowRemoved, this, [this](ShellWindow* window) {
        if (window == m_window)
            m_window = nullptr;
    });
    resize(std::clamp(settings.GetInt(s_section, "Width").value_or(770), 300, 4000), std::clamp(settings.GetInt(s_section, "Height").value_or(500), 200, 4000));
    if (auto const header = settings.Get(s_section, "Header"))
        m_list->RestoreHeader(QByteArray::fromBase64(QByteArray::fromStdString(*header)));

    connect(m_input, &QLineEdit::textChanged, this, [this](QString const& now) {
        setWindowTitle(now.trimmed().isEmpty() ? tr("Search Everything") : tr("%1 - Search Everything").arg(now.trimmed()));
        Search(false);
        m_settled->start();
        SetOnTop();
    });
    connect(m_input, &QLineEdit::returnPressed, m_list, [this] {
        m_list->setFocus();
        QKeyEvent first(QEvent::KeyPress, Qt::Key_Home, Qt::NoModifier);
        if (!m_list->SelectedCount())
            QApplication::sendEvent(m_list, &first);
    });
    connect(m_list, &ResultList::RowsWanted, &m_index, &FileIndex::AskForRows);
    connect(m_list, &ResultList::SortChanged, this, [this] { Search(false); });
    connect(m_list, &ResultList::SelectionChanged, this, &EverythingWindow::ShowStatus);
    connect(m_list, &ResultList::Opened, this, &EverythingWindow::Open);
    connect(m_list, &ResultList::MenuWanted, this, &EverythingWindow::ShowMenu);
    connect(&m_index, &FileIndex::Found, this, [this](FileIndex::Result const& result) {
        m_milliseconds = result.milliseconds;
        m_list->SetResult(result, std::exchange(m_keepsPlace, false));
        ShowStatus();
    });
    connect(&m_index, &FileIndex::RowsCame, m_list, &ResultList::SetRows);
    connect(&m_index, &FileIndex::StatusChanged, this, &EverythingWindow::ShowStatus);
    connect(&m_index, &FileIndex::Changed, this, [this] { Search(true); });
    connect(&m_index, &FileIndex::Failed, this, [this] {
        m_isPossible = false;
        ShowStatus();
    });
    m_isPossible = FileIndex::IsPossible();
    m_input->setText(text);
    m_input->setFocus();
    if (text.isEmpty())
        Search(false);
    ShowStatus();
}

void EverythingWindow::SearchFor(QString const& text)
{
    if (!text.isEmpty())
        m_input->setText(text);
    m_input->setFocus();
    m_input->selectAll();
}

void EverythingWindow::Search(bool keepsPlace)
{
    if (!m_isPossible)
        return;
    using Options = FileIndex::Options;
    auto text = m_input->text().trimmed();
    std::uint32_t options = 0;
    for (auto const& [action, option] : { std::pair { m_matchCase, Options::MatchCase }, { m_wholeWord, Options::WholeWord }, { m_matchPath, Options::MatchPath }, { m_regex, Options::Regex } })
        options |= action->isChecked() ? std::uint32_t(option) : 0u;
    if (auto const kind = m_kinds->checkedAction()->data().toString(); !kind.isEmpty() && !m_regex->isChecked())
        text.prepend(kind + QLatin1Char(' '));
    m_keepsPlace = keepsPlace;
    m_index.Search({ text, options, m_list->SortedBy(), m_list->IsDescending(), {} });
}

void EverythingWindow::ShowStatus()
{
    if (!m_isPossible) {
        m_status->setText(tr("The file index is turned off or not installed."));
        return;
    }
    QLocale const locale;
    if (auto const selected = m_list->SelectedCount(); selected == 1 && m_list->CurrentRow()) {
        auto const row = *m_list->CurrentRow();
        auto const path = QFile::decodeName(row.path.c_str());
        m_status->setText(row.isDirectory ? path : tr("%1 (%2)").arg(path, HumanSize(qint64(row.size))));
    } else if (selected > 1) {
        m_status->setText(tr("%1 objects selected").arg(locale.toString(selected)));
    } else {
        m_status->setText(tr("%1 objects").arg(locale.toString(m_list->Count())));
    }
    m_state->setText(!m_index.IsReady() ? tr("Reading the disks: %1 files so far...").arg(locale.toString(m_index.Files() + m_index.Folders())) : tr("%1 ms").arg(locale.toString(m_milliseconds, 'f', m_milliseconds < 10 ? 1 : 0)));
    if (m_preview->isVisibleTo(this))
        m_preview->Set(m_list->SelectedCount() == 1 && m_list->CurrentRow() ? QFile::decodeName(m_list->CurrentRow()->path.c_str()) : QString());
    for (auto* action : m_needSelection)
        action->setEnabled(m_list->SelectedCount() > 0);
}

void EverythingWindow::MakeMenus()
{
    auto* file = menuBar()->addMenu(tr("&File"));
    auto const needing = [this](QAction* action) {
        m_needSelection << action;
        return action;
    };
    needing(file->addAction(tr("&Open"), this, [this] {
        for (auto const& path : m_list->Selection().mid(0, 20))
            Open(path);
    }));
    needing(file->addAction(tr("Open &Path"), QKeySequence(Qt::CTRL | Qt::Key_Return), this, &EverythingWindow::OpenFolders));
    file->addSeparator();
    needing(file->addAction(tr("&Delete"), QKeySequence(Qt::Key_Delete), this, &EverythingWindow::MoveToTrash))->setShortcutContext(Qt::WidgetShortcut);
    needing(file->addAction(tr("&Rename"), QKeySequence(Qt::Key_F2), this, &EverythingWindow::Rename));
    needing(file->addAction(tr("P&roperties"), QKeySequence(Qt::ALT | Qt::Key_Return), this, [this] {
        for (auto const& path : m_list->Selection().mid(0, 5))
            Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/FileManager"), QStringLiteral("--properties"), path });
    }));
    file->addSeparator();
    file->addAction(tr("&Close"), QKeySequence(Qt::CTRL | Qt::Key_W), this, &QWidget::close);
    // Delete is for the text while one types.
    m_list->addAction(m_needSelection[2]);

    auto* edit = menuBar()->addMenu(tr("&Edit"));
    // Both are for the text while one types.
    for (bool const isCut : { true, false }) {
        auto* action = needing(edit->addAction(isCut ? tr("Cu&t") : tr("&Copy"), QKeySequence(isCut ? QKeySequence::Cut : QKeySequence::Copy), this, [this, isCut] { FileClipboard::Set(m_list->Selection(), isCut); }));
        action->setShortcutContext(Qt::WidgetShortcut);
        m_list->addAction(action);
    }
    needing(edit->addAction(tr("Copy &Full Name"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_C), this, [this] { QApplication::clipboard()->setText(m_list->Selection().join(QLatin1Char('\n'))); }));
    edit->addSeparator();
    edit->addAction(tr("Select &All"), m_list, &ResultList::SelectAll);

    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    auto* search = menuBar()->addMenu(tr("&Search"));
    auto const option = [&](QString const& text, char const* key, QKeySequence const& shortcut) {
        auto* action = search->addAction(text);
        action->setShortcut(shortcut);
        action->setCheckable(true);
        action->setChecked(settings.GetBool(s_section, key).value_or(false));
        action->setData(QLatin1String(key));
        connect(action, &QAction::toggled, this, [this] { Search(false); });
        return action;
    };
    m_matchCase = option(tr("Match &Case"), "MatchCase", QKeySequence(Qt::CTRL | Qt::Key_I));
    m_wholeWord = option(tr("Match &Whole Word"), "WholeWord", QKeySequence(Qt::CTRL | Qt::Key_B));
    m_matchPath = option(tr("Match &Path"), "MatchPath", QKeySequence(Qt::CTRL | Qt::Key_U));
    m_regex = option(tr("Enable &Regex"), "Regex", QKeySequence(Qt::CTRL | Qt::Key_R));
    search->addSeparator();
    for (auto const& [text, prefix] : { std::pair { tr("&Everything"), "" }, { tr("&Files"), "file:" }, { tr("F&olders"), "folder:" }, { tr("&Audio"), "ext:mp3;flac;ogg;opus;wav;m4a;wma;mid;aac" }, { tr("Co&mpressed"), "ext:zip;7z;rar;gz;xz;zst;bz2;tar;tgz;iso;cab" },
             { tr("&Document"), "ext:pdf;doc;docx;odt;txt;rtf;xls;xlsx;ods;ppt;pptx;odp;md;epub;csv" }, { tr("&Picture"), "ext:png;jpg;jpeg;gif;bmp;svg;webp;tif;tiff;ico;heic;avif" }, { tr("&Video"), "ext:mp4;mkv;avi;webm;mov;wmv;flv;mpg;mpeg;m4v" } }) {
        auto* action = m_kinds->addAction(text);
        action->setCheckable(true);
        action->setData(QLatin1String(prefix));
        search->addAction(action);
    }
    m_kinds->actions().first()->setChecked(true);
    for (auto const* kind : m_kinds->actions())
        m_filters->addItem(QString(kind->text()).remove(QLatin1Char('&')));
    connect(m_kinds, &QActionGroup::triggered, this, [this](QAction* kind) {
        m_filters->setCurrentIndex(int(m_kinds->actions().indexOf(kind)));
        Search(false);
    });
    connect(m_filters, &QComboBox::activated, this, [this](int number) { m_kinds->actions().at(number)->trigger(); });

    AddHelpMenu(*this, tr("Search Everything"));
    auto* help = menuBar()->actions().last()->menu();
    auto* syntax = new QAction(tr("&Search Syntax"), this);
    connect(syntax, &QAction::triggered, this, [this] {
        QMessageBox::information(this, tr("Search Syntax"),
            tr("Words can be in any order, and all have to be in the name.\n\n"
               "\"two words\"\tboth together\n"
               "a | b\teither of them\n"
               "!a\tnot this\n"
               "*.txt\t* stands for anything, ? for one letter\n"
               "folder/name\twith a slash, all of the path counts\n"
               "ext:jpg;png\tfiles with one of these endings\n"
               "file:  folder:\tonly files, or only folders\n"
               "path:music\tanywhere in the path\n"
               "size:>10mb\talso <, >= and <="));
    });
    help->insertAction(help->actions().first(), syntax);
    help->insertSeparator(help->actions().at(1));
}

void EverythingWindow::Remember(char const* key, std::string const& value)
{
    auto settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    settings.Set(s_section, key, value);
    settings.Save(XdgPaths::SettingsFile());
}

// In the order of the program that this is modeled on
void EverythingWindow::MakeViewMenu()
{
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    auto* view = new QMenu(tr("&View"), this);
    menuBar()->insertMenu(menuBar()->actions().at(2), view); // before Search
    auto const toggle = [&](QString const& text, char const* key, bool usually, QKeySequence const& shortcut, QWidget* widget) {
        auto* action = view->addAction(text);
        action->setShortcut(shortcut);
        action->setCheckable(true);
        action->setChecked(settings.GetBool(s_section, key).value_or(usually));
        widget->setVisible(action->isChecked());
        connect(action, &QAction::toggled, this, [this, widget, key](bool isShown) {
            widget->setVisible(isShown);
            Remember(key, isShown ? "true" : "false");
            ShowStatus();
        });
    };
    toggle(tr("F&ilters"), "ShowFilters", false, {}, m_filters);
    toggle(tr("&Preview"), "ShowPreview", false, QKeySequence(Qt::ALT | Qt::Key_P), m_preview);
    toggle(tr("Status &Bar"), "ShowStatusBar", true, {}, statusBar());
    view->addSeparator();

    // One of several, of which each has a name in the settings
    auto const choose = [this](QMenu* menu, QActionGroup* group, QString const& text, QKeySequence const& shortcut, bool isChosen, std::function<void()> act) {
        auto* action = menu->addAction(text, this, std::move(act));
        action->setShortcut(shortcut);
        action->setCheckable(true);
        action->setChecked(isChosen);
        group->addAction(action);
        return action;
    };
    using View = ResultList::View;
    auto const wanted = View(std::clamp(settings.GetInt(s_section, "View").value_or(0), 0, 3));
    auto* views = new QActionGroup(this);
    for (auto const& [text, each, key] : { std::tuple { tr("E&xtra Large Thumbnails"), View::ExtraLarge, Qt::Key_1 }, { tr("&Large Thumbnails"), View::Large, Qt::Key_2 }, { tr("&Medium Thumbnails"), View::Medium, Qt::Key_3 }, { tr("&Details"), View::Details, Qt::Key_6 } }) {
        // With Shift, the key is what the layout has there.
        auto* action = choose(view, views, text, QKeySequence(Qt::CTRL | Qt::SHIFT | key), each == wanted, [this, each] {
            m_list->SetView(each);
            Remember("View", std::to_string(int(each)));
        });
        action->setShortcuts({ QKeySequence(Qt::CTRL | Qt::SHIFT | key), QKeySequence(Qt::CTRL | Qt::ALT | key) });
    }
    if (wanted != View::Details)
        m_list->SetView(wanted);
    view->addSeparator();

    auto* sizes = view->addMenu(tr("&Window Size"));
    for (auto const& [text, size, key] : { std::tuple { tr("&Small"), QSize(520, 340), Qt::Key_1 }, { tr("&Medium"), QSize(770, 500), Qt::Key_2 }, { tr("&Large"), QSize(1100, 720), Qt::Key_3 } }) {
        sizes->addAction(text, QKeySequence(Qt::ALT | key), this, [this, size] {
            if (isMaximized())
                showNormal();
            resize(size);
        });
    }
    auto* zoom = view->addMenu(tr("&Zoom"));
    auto* closer = zoom->addAction(tr("Zoom &In"), this, [this] { SetZoom(m_zoom + 10); });
    closer->setShortcuts({ QKeySequence(Qt::CTRL | Qt::Key_Plus), QKeySequence(Qt::CTRL | Qt::Key_Equal) });
    zoom->addAction(tr("Zoom &Out"), QKeySequence(Qt::CTRL | Qt::Key_Minus), this, [this] { SetZoom(m_zoom - 10); });
    zoom->addSeparator();
    zoom->addAction(tr("&Reset"), QKeySequence(Qt::CTRL | Qt::Key_0), this, [this] { SetZoom(100); });
    if (int const percent = settings.GetInt(s_section, "Zoom").value_or(100); percent != 100)
        SetZoom(percent);

    auto* sorts = view->addMenu(tr("S&ort by"));
    auto* bySort = new QActionGroup(this);
    auto* byOrder = new QActionGroup(this);
    using Sort = Index::Sort;
    for (auto const& [text, sort, key] : { std::tuple { tr("&Name"), Sort::Name, Qt::Key_1 }, { tr("&Path"), Sort::Path, Qt::Key_2 }, { tr("&Size"), Sort::Size, Qt::Key_3 }, { tr("&Extension"), Sort::Extension, Qt::Key_4 }, { tr("Date &Modified"), Sort::Modified, Qt::Key_6 } }) {
        choose(sorts, bySort, text, QKeySequence(Qt::CTRL | key), sort == m_list->SortedBy(), [this, sort] {
            m_list->SortBy(sort, sort == Sort::Size || sort == Sort::Modified);
            Search(false);
        })->setData(int(sort));
    }
    sorts->addSeparator();
    for (auto const& [text, isDescending] : { std::pair { tr("&Ascending"), false }, { tr("&Descending"), true } }) {
        choose(sorts, byOrder, text, {}, isDescending == m_list->IsDescending(), [this, isDescending] {
            m_list->SortBy(m_list->SortedBy(), isDescending);
            Search(false);
        })->setData(isDescending);
    }
    // The headers sort, too.
    connect(sorts, &QMenu::aboutToShow, this, [this, bySort, byOrder] {
        for (auto* action : bySort->actions())
            action->setChecked(action->data().toInt() == int(m_list->SortedBy()));
        for (auto* action : byOrder->actions())
            action->setChecked(action->data().toBool() == m_list->IsDescending());
    });

    auto* places = view->addMenu(tr("&Go To"));
    auto* back = places->addAction(tr("&Back"), QKeySequence(Qt::ALT | Qt::Key_Left), this, [this] { GoInHistory(-1); });
    auto* forward = places->addAction(tr("&Forward"), QKeySequence(Qt::ALT | Qt::Key_Right), this, [this] { GoInHistory(1); });
    auto* line = places->addSeparator();
    connect(places, &QMenu::aboutToShow, this, [this, places, back, forward, line] {
        KeepInHistory();
        back->setEnabled(m_place > 0);
        forward->setEnabled(m_place + 1 < m_history.size());
        auto const all = places->actions();
        for (auto* action : all.mid(all.indexOf(line) + 1))
            delete action;
        for (qsizetype i = m_history.size() - 1; i >= std::max<qsizetype>(0, m_history.size() - 12); --i) {
            auto* action = places->addAction(QString(m_history[i]).replace(QLatin1Char('&'), QLatin1String("&&")), this, [this, i] { GoInHistory(int(i - m_place)); });
            action->setCheckable(true);
            action->setChecked(i == m_place);
        }
    });
    // They stay enabled for their keys once the menu is closed.
    connect(places, &QMenu::aboutToHide, this, [back, forward] {
        QTimer::singleShot(0, back, [back, forward] {
            back->setEnabled(true);
            forward->setEnabled(true);
        });
    });
    view->addAction(tr("&Refresh"), QKeySequence(Qt::Key_F5), this, [this] { Search(true); });
    view->addSeparator();

    auto* tops = view->addMenu(tr("On &Top"));
    auto* group = new QActionGroup(this);
    m_onTop = OnTop(std::clamp(settings.GetInt(s_section, "OnTop").value_or(0), 0, 2));
    for (auto const& [text, when] : { std::pair { tr("&Never"), OnTop::Never }, { tr("&Always"), OnTop::Always }, { tr("&While Searching"), OnTop::WhileSearching } }) {
        choose(tops, group, text, {}, when == m_onTop, [this, when] {
            m_onTop = when;
            Remember("OnTop", std::to_string(int(when)));
            SetOnTop();
        });
    }
}

void EverythingWindow::SetZoom(int percent)
{
    m_zoom = std::clamp(percent, 50, 400);
    m_list->SetZoom(m_zoom);
    Remember("Zoom", std::to_string(m_zoom));
}

// The searches since the start, without what was only typed on the way
void EverythingWindow::KeepInHistory()
{
    m_settled->stop();
    auto const now = m_input->text().trimmed();
    if (now.isEmpty() || m_history.value(m_place) == now)
        return;
    m_history = m_history.mid(0, m_place + 1) << now;
    while (m_history.size() > 100)
        m_history.removeFirst();
    m_place = m_history.size() - 1;
}

void EverythingWindow::GoInHistory(int step)
{
    KeepInHistory();
    auto const wanted = m_place + step;
    if (wanted < 0 || wanted >= m_history.size())
        return;
    m_place = wanted;
    m_input->setText(m_history[wanted]);
    m_settled->stop();
}

void EverythingWindow::FindOwnWindow()
{
    if (m_window)
        return;
    for (auto* window : m_shell.Windows()) {
        if (window->AppId() == QGuiApplication::desktopFileName() && window->Title() == windowTitle())
            m_window = window;
    }
    SetOnTop();
}

void EverythingWindow::SetOnTop()
{
    if (!m_window)
        return;
    bool const isWanted = m_onTop == OnTop::Always || (m_onTop == OnTop::WhileSearching && !m_input->text().trimmed().isEmpty());
    if (m_window->IsAlwaysOnTop() != isWanted)
        m_window->SetAlwaysOnTop(isWanted);
}

void EverythingWindow::ShowMenu(QPoint at)
{
    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    // Open, Open Path, Cut, Copy, Copy Full Name, Delete, Rename, Properties
    menu->addActions({ m_needSelection[0], m_needSelection[1] });
    menu->setDefaultAction(m_needSelection[0]);
    AddOpenWith(*menu);
    menu->addSeparator();
    menu->addActions({ m_needSelection[5], m_needSelection[6], m_needSelection[7] });
    menu->addSeparator();
    menu->addActions({ m_needSelection[2], m_needSelection[3] });
    menu->addSeparator();
    menu->addAction(m_needSelection[4]);
    menu->popup(at);
}

// The same as in Explorer
void EverythingWindow::AddOpenWith(QMenu& menu)
{
    auto const row = m_list->CurrentRow();
    QStringList files;
    for (auto const& path : m_list->Selection().mid(0, 20)) {
        if (QFileInfo(path).isFile())
            files << path;
    }
    if (!row || files.isEmpty())
        return;
    auto const current = QFile::decodeName(row->path.c_str());
    QFileInfo const file(files.contains(current) ? current : files.first());
    if (Launcher::IsLauncher(file))
        return;
    auto* with = menu.addMenu(tr("Open &With"));
    for (auto const& program : m_launcher.ProgramsFor(file))
        with->addAction(Launcher::IconFor(&program), QString::fromStdString(program.name).replace(QLatin1Char('&'), QLatin1String("&&")), this, [this, program, files] { m_launcher.Launch(program, files); });
    with->addSeparator();
    with->addAction(tr("&Choose Program..."), this, [this, file] { m_launcher.AskAndOpen(file, this); });
}

void EverythingWindow::Open(QString const& path)
{
    if (!QFileInfo::exists(path)) {
        QMessageBox::warning(this, tr("Search Everything"), tr("\"%1\" is no longer there.").arg(path));
        return;
    }
    m_launcher.OpenFile(QFileInfo(path));
}

void EverythingWindow::OpenFolders()
{
    QStringList folders;
    for (auto const& path : m_list->Selection()) {
        if (auto const folder = QFileInfo(path).path(); !folders.contains(folder))
            folders << folder;
    }
    for (auto const& folder : folders.mid(0, 10))
        m_launcher.OpenFile(QFileInfo(folder));
}

void EverythingWindow::MoveToTrash()
{
    auto const paths = m_list->Selection();
    if (paths.isEmpty())
        return;
    auto const question = paths.size() == 1 ? tr("Are you sure you want to send \"%1\" to the Recycle Bin?").arg(paths.first()) : tr("Are you sure you want to send these %1 items to the Recycle Bin?").arg(paths.size());
    if (QMessageBox::question(this, tr("Confirm Delete"), question, QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return;
    QStringList kept;
    for (auto const& path : paths) {
        if (!QFile::moveToTrash(path))
            kept << path;
    }
    if (!kept.isEmpty())
        QMessageBox::warning(this, tr("Search Everything"), tr("These could not be deleted:\n\n%1").arg(kept.mid(0, 10).join(QLatin1Char('\n'))));
    QTimer::singleShot(300, this, [this] { Search(true); });
}

void EverythingWindow::Rename()
{
    auto const row = m_list->CurrentRow();
    if (!row)
        return;
    QFileInfo const file(QFile::decodeName(row->path.c_str()));
    bool isOk = false;
    auto const name = QInputDialog::getText(this, tr("Rename"), tr("New name:"), QLineEdit::Normal, file.fileName(), &isOk);
    if (!isOk || name.isEmpty() || name == file.fileName())
        return;
    if (name.contains(QLatin1Char('/')) || QFileInfo::exists(file.dir().filePath(name)) || !QFile::rename(file.filePath(), file.dir().filePath(name)))
        QMessageBox::warning(this, tr("Rename"), tr("\"%1\" can't be renamed to \"%2\".").arg(file.fileName(), name));
    QTimer::singleShot(300, this, [this] { Search(true); });
}

// From the text down into the list, and back up
bool EverythingWindow::eventFilter(QObject* object, QEvent* event)
{
    if (object == m_input && event->type() == QEvent::KeyPress) {
        auto const* key = static_cast<QKeyEvent*>(event);
        if (key->key() == Qt::Key_Down || key->key() == Qt::Key_PageDown) {
            m_list->setFocus();
            QApplication::sendEvent(m_list, event);
            return true;
        }
        if (key->key() == Qt::Key_Escape) {
            m_input->text().isEmpty() ? void(close()) : m_input->clear();
            return true;
        }
    }
    return QMainWindow::eventFilter(object, event);
}

void EverythingWindow::closeEvent(QCloseEvent* event)
{
    auto settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    settings.Set(s_section, "Width", std::to_string(width()));
    settings.Set(s_section, "Height", std::to_string(height()));
    settings.Set(s_section, "Header", m_list->HeaderState().toBase64().toStdString());
    for (auto const* action : { m_matchCase, m_wholeWord, m_matchPath, m_regex })
        settings.Set(s_section, action->data().toString().toStdString(), action->isChecked() ? "true" : "false");
    settings.Save(XdgPaths::SettingsFile());
    QMainWindow::closeEvent(event);
}

}
