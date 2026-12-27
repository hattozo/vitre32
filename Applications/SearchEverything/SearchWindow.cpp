// SPDX-License-Identifier: BSD-2-Clause
#include "SearchWindow.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/HelpMenu.h>
#include <LibVitreShell/HumanSize.h>

#include <QActionGroup>
#include <QApplication>
#include <QClipboard>
#include <QDir>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QStatusBar>
#include <QTimer>
#include <QUrl>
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
    column->addWidget(m_input);
    column->addWidget(m_list, 1);
    setCentralWidget(content);
    statusBar()->addWidget(m_status, 1);
    statusBar()->addPermanentWidget(m_state);
    MakeMenus();
    resize(std::clamp(settings.GetInt(s_section, "Width").value_or(770), 300, 4000), std::clamp(settings.GetInt(s_section, "Height").value_or(500), 200, 4000));
    if (auto const header = settings.Get(s_section, "Header"))
        m_list->RestoreHeader(QByteArray::fromBase64(QByteArray::fromStdString(*header)));

    connect(m_input, &QLineEdit::textChanged, this, [this](QString const& now) {
        setWindowTitle(now.trimmed().isEmpty() ? tr("Search Everything") : tr("%1 - Search Everything").arg(now.trimmed()));
        Search(false);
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
    auto* copy = needing(edit->addAction(tr("&Copy"), QKeySequence(QKeySequence::Copy), this, [this] {
        QList<QUrl> urls;
        for (auto const& path : m_list->Selection())
            urls << QUrl::fromLocalFile(path);
        auto* data = new QMimeData;
        data->setUrls(urls);
        data->setText(m_list->Selection().join(QLatin1Char('\n')));
        QApplication::clipboard()->setMimeData(data);
    }));
    copy->setShortcutContext(Qt::WidgetShortcut);
    m_list->addAction(copy);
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
    connect(m_kinds, &QActionGroup::triggered, this, [this] { Search(false); });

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

void EverythingWindow::ShowMenu(QPoint at)
{
    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    // Open, Open Path, Copy, Copy Full Name, Delete, Rename, Properties
    menu->addActions({ m_needSelection[0], m_needSelection[1] });
    menu->setDefaultAction(m_needSelection[0]);
    menu->addSeparator();
    menu->addActions({ m_needSelection[5], m_needSelection[6] });
    menu->addSeparator();
    menu->addActions({ m_needSelection[2], m_needSelection[3] });
    menu->addSeparator();
    menu->addAction(m_needSelection[4]);
    menu->popup(at);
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
