// SPDX-License-Identifier: BSD-2-Clause
#include "Places.h"
#include "Windows.h"
#include "WizardFrame.h"

#include <LibVitreBackup/Transfer.h>
#include <LibVitreExplorer/DialogFrame.h>
#include <LibVitreShell/FileDialog.h>
#include <LibVitreShell/Launcher.h>

#include <QAbstractButton>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QFileIconProvider>
#include <QFileInfo>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMessageBox>
#include <QMimeDatabase>
#include <QProgressBar>
#include <QPushButton>
#include <QRadioButton>
#include <QThread>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>

namespace Vitre {

static auto const Tr = BackupText;
using Backup::Store;
using Backup::Version;

namespace {

constexpr QSize s_page(633, 443);

QIcon IconOf(QString const& name, bool isFolder)
{
    if (isFolder)
        return QIcon::fromTheme(QStringLiteral("folder"));
    auto const type = QMimeDatabase().mimeTypeForFile(name, QMimeDatabase::MatchExtension);
    return QIcon::fromTheme(type.iconName(), QIcon::fromTheme(type.genericIconName(), QIcon::fromTheme(QStringLiteral("text-x-generic"))));
}

// What is in the backup, as folders: "Browse the backup for files"
class BrowseWindow final : public QDialog {
public:
    BrowseWindow(Store::Files const& files, bool forFolders, QWidget* parent)
        : QDialog(parent)
        , m_files(files)
        , m_forFolders(forFolders)
        , m_tree(new QTreeWidget)
    {
        setWindowTitle(forFolders ? Tr("Browse the backup for folders or drives") : Tr("Browse the backup for files"));
        resize(560, 420);
        auto* column = new QVBoxLayout(this);
        column->addWidget(m_tree);
        m_tree->setHeaderLabels({ Tr("Name"), Tr("Date modified"), Tr("Size") });
        m_tree->setSelectionMode(QAbstractItemView::ExtendedSelection);
        m_tree->setColumnWidth(0, 290);
        m_tree->setColumnWidth(1, 140);
        auto* buttons = new QDialogButtonBox;
        auto* add = buttons->addButton(forFolders ? Tr("Add f&older") : Tr("Add &files"), QDialogButtonBox::AcceptRole);
        buttons->addButton(Tr("Cancel"), QDialogButtonBox::RejectRole);
        column->addWidget(buttons);
        add->setEnabled(false);
        connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        connect(m_tree, &QTreeWidget::itemSelectionChanged, this, [this, add] { add->setEnabled(!Chosen().isEmpty()); });
        connect(m_tree, &QTreeWidget::itemExpanded, this, [this](QTreeWidgetItem* item) { Fill(item); });
        connect(m_tree, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* item) {
            if (!m_forFolders && !item->data(0, Qt::UserRole + 1).toBool())
                accept();
        });
        Fill(nullptr);
        // Down to the home folder, as long as there is only one way
        auto* item = m_tree->topLevelItem(0);
        while (item && (item->parent() ? item->parent()->childCount() : m_tree->topLevelItemCount()) == 1 && item->data(0, Qt::UserRole + 1).toBool()) {
            item->setExpanded(true);
            item = item->child(0);
        }
    }
    QStringList Chosen() const
    {
        QStringList chosen;
        for (auto const* item : m_tree->selectedItems()) {
            if (item->data(0, Qt::UserRole + 1).toBool() == m_forFolders)
                chosen << item->data(0, Qt::UserRole).toString();
        }
        return chosen;
    }

private:
    void Fill(QTreeWidgetItem* parent)
    {
        if (parent && parent->childCount())
            return;
        auto const start = parent ? parent->data(0, Qt::UserRole).toString().toStdString() + '/' : std::string();
        QList<QTreeWidgetItem*> items;
        for (auto it = m_files.lower_bound(start); it != m_files.end() && it->first.starts_with(start);) {
            auto const end = it->first.find('/', start.size());
            auto const path = it->first.substr(0, end);
            bool const isFolder = end != std::string::npos || it->second.kind == Version::Kind::Folder;
            auto* item = new QTreeWidgetItem({ QString::fromStdString(path.substr(start.size())) });
            item->setIcon(0, IconOf(item->text(0), isFolder));
            item->setData(0, Qt::UserRole, QString::fromStdString(path));
            item->setData(0, Qt::UserRole + 1, isFolder);
            if (isFolder) {
                item->setChildIndicatorPolicy(QTreeWidgetItem::ShowIndicator);
            } else {
                item->setText(1, DateText(it->second.modified));
                item->setText(2, SizeText(qint64(it->second.size)));
            }
            items << item;
            // Past all that is in it: '0' follows '/'
            it = isFolder ? m_files.lower_bound(path + '0') : std::next(it);
            // The folder itself comes before names such as "a-b", which are smaller than "a/".
            if (isFolder && it == m_files.end())
                break;
        }
        // "a", "a-b" and "a/c" in this order would give "a" twice, and skip "a-b".
        AddSkipped(start, items);
        std::ranges::sort(items, [](QTreeWidgetItem const* a, QTreeWidgetItem const* b) {
            bool const aFolder = a->data(0, Qt::UserRole + 1).toBool(), bFolder = b->data(0, Qt::UserRole + 1).toBool();
            return aFolder != bFolder ? aFolder : a->text(0).compare(b->text(0), Qt::CaseInsensitive) < 0;
        });
        if (parent)
            parent->addChildren(items);
        else
            m_tree->addTopLevelItems(items);
    }
    void AddSkipped(std::string const& start, QList<QTreeWidgetItem*>& items)
    {
        for (qsizetype i = 0; i < items.size(); ++i) {
            if (!items[i]->data(0, Qt::UserRole + 1).toBool())
                continue;
            auto const path = items[i]->data(0, Qt::UserRole).toString().toStdString();
            for (auto it = m_files.upper_bound(path); it != m_files.end() && it->first < path + '/';) {
                auto const end = it->first.find('/', start.size());
                auto const name = it->first.substr(0, end);
                bool const isKnown = std::ranges::any_of(items, [&](QTreeWidgetItem const* item) { return item->data(0, Qt::UserRole).toString().toStdString() == name; });
                bool const isFolder = end != std::string::npos || it->second.kind == Version::Kind::Folder;
                if (!isKnown) {
                    auto* item = new QTreeWidgetItem({ QString::fromStdString(name.substr(start.size())) });
                    item->setIcon(0, IconOf(item->text(0), isFolder));
                    item->setData(0, Qt::UserRole, QString::fromStdString(name));
                    item->setData(0, Qt::UserRole + 1, isFolder);
                    if (isFolder)
                        item->setChildIndicatorPolicy(QTreeWidgetItem::ShowIndicator);
                    else
                        item->setText(1, DateText(it->second.modified)), item->setText(2, SizeText(qint64(it->second.size)));
                    items << item;
                }
                it = end != std::string::npos ? m_files.lower_bound(name + '0') : std::next(it);
            }
        }
    }

    Store::Files const& m_files;
    bool m_forFolders;
    QTreeWidget* m_tree;
};

// "Search for files to restore"
class SearchWindow final : public QDialog {
public:
    SearchWindow(Store::Files const& files, QWidget* parent)
        : QDialog(parent)
        , m_files(files)
    {
        setWindowTitle(Tr("Search for files to restore"));
        setFixedSize(520, 380);
        WizardFrame::Text(this, Tr("Type all or part of a filename or folder to search for it."), 16, 14, 480);
        auto* field = new QLineEdit(this);
        field->setGeometry(16, 38, 390, 23);
        field->setAccessibleName(Tr("Search for:"));
        auto* search = WizardFrame::Button(this, Tr("&Search"), 414, 38, 90);
        m_found = new QTreeWidget(this);
        m_found->setGeometry(16, 74, 488, 230);
        m_found->setRootIsDecorated(false);
        m_found->setHeaderLabels({ Tr("Name"), Tr("In Folder"), Tr("Date modified") });
        m_found->setColumnWidth(0, 170);
        m_found->setColumnWidth(1, 180);
        auto* all = WizardFrame::Button(this, Tr("Select a&ll"), 16, 312, 90);
        auto* none = WizardFrame::Button(this, Tr("&Clear all"), 112, 312, 90);
        auto* ok = WizardFrame::Button(this, Tr("OK"), 330, 344, 84);
        auto* cancel = WizardFrame::Button(this, Tr("Cancel"), 420, 344, 84);
        auto const check = [this](Qt::CheckState state) {
            for (int i = 0; i < m_found->topLevelItemCount(); ++i)
                m_found->topLevelItem(i)->setCheckState(0, state);
        };
        connect(all, &QPushButton::clicked, this, [check] { check(Qt::Checked); });
        connect(none, &QPushButton::clicked, this, [check] { check(Qt::Unchecked); });
        connect(ok, &QPushButton::clicked, this, &QDialog::accept);
        connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
        auto const find = [this, field] {
            m_found->clear();
            auto const words = field->text().trimmed().toLower();
            if (words.isEmpty())
                return;
            int count = 0;
            for (auto const& [path, version] : m_files) {
                auto const whole = QString::fromStdString(path);
                auto const name = whole.section(QLatin1Char('/'), -1);
                if (!name.toLower().contains(words))
                    continue;
                auto* item = new QTreeWidgetItem(m_found, { name, QLatin1Char('/') + whole.section(QLatin1Char('/'), 0, -2), version.modified ? DateText(version.modified) : QString() });
                item->setIcon(0, IconOf(name, version.kind == Version::Kind::Folder));
                item->setData(0, Qt::UserRole, whole);
                item->setCheckState(0, Qt::Unchecked);
                if (++count == 2000)
                    break;
            }
            if (!count)
                (new QTreeWidgetItem(m_found, { Tr("No files have been found.") }))->setDisabled(true);
        };
        connect(search, &QPushButton::clicked, this, find);
        connect(field, &QLineEdit::returnPressed, this, find);
        field->setFocus();
    }
    QStringList Chosen() const
    {
        QStringList chosen;
        for (int i = 0; i < m_found->topLevelItemCount(); ++i) {
            auto const* item = m_found->topLevelItem(i);
            if (item->checkState(0) == Qt::Checked && !item->data(0, Qt::UserRole).toString().isEmpty())
                chosen << item->data(0, Qt::UserRole).toString();
        }
        return chosen;
    }

private:
    Store::Files const& m_files;
    QTreeWidget* m_found;
};

class RestoreWindow final : public WizardFrame {
public:
    RestoreWindow(bool asksWhere, Backup::Plan const& plan)
        : WizardFrame(Tr("Restore Files"), "vitre32-restore-files", s_page)
        , m_root(QString::fromStdString(plan.location.Root().string()))
    {
        MakeSelect();
        MakeFiles();
        MakeWhere();
        MakeWork();
        connect(this, &WizardFrame::Entered, this, &RestoreWindow::Enter);
        connect(this, &WizardFrame::NextClicked, this, &RestoreWindow::Next);
        if (asksWhere) {
            Refresh();
            Replace(Select);
        } else {
            Open(m_root, QString::fromStdString(Store::ThisOwner()));
            Replace(Files);
        }
    }
    ~RestoreWindow() override
    {
        m_isCancelled = true;
        if (m_thread)
            m_thread->wait();
    }

private:
    enum Page { Select, Files, Where, Work };

    void MakeSelect()
    {
        auto* page = AddPage(Tr("Select the backup that you want to restore files from"));
        Text(page, Tr("If the backup location you want is not listed below, connect the drive with the backup to this computer, and then click Refresh."), 38, 58, 545);
        m_backups = new QTreeWidget(page);
        m_backups->setGeometry(38, 98, 560, 270);
        m_backups->setRootIsDecorated(false);
        m_backups->setHeaderLabels({ Tr("Backup Period"), Tr("Computer"), Tr("Backup location") });
        m_backups->setColumnWidth(0, 222);
        m_backups->setColumnWidth(1, 166);
        connect(Button(page, Tr("&Refresh"), 38, 383, 86), &QPushButton::clicked, this, &RestoreWindow::Refresh);
        connect(Button(page, Tr("Browse for a &folder..."), 441, 383, 157), &QPushButton::clicked, this, [this] {
            if (auto const folder = AskFolder(); !folder.isEmpty()) {
                int const before = m_backups->topLevelItemCount();
                AddFrom(folder, folder);
                if (m_backups->topLevelItemCount() == before)
                    QMessageBox::information(this, windowTitle(), Tr("Windows was not able to find any backup sets on %1.\n\nPlease select a different location.").arg(folder));
                else
                    m_backups->setCurrentItem(m_backups->topLevelItem(before));
            }
        });
        connect(m_backups, &QTreeWidget::itemSelectionChanged, this, [this] { SetNextEnabled(m_backups->currentItem()); });
        connect(m_backups, &QTreeWidget::itemDoubleClicked, this, [this] { Next(Select); });
    }
    void AddFrom(QString const& root, QString const& name)
    {
        for (auto const& owner : Store::Owners(root.toStdString())) {
            Store const store(root.toStdString(), owner);
            auto const sets = store.Sets();
            auto* item = new QTreeWidgetItem(m_backups, { Tr("%1 to %2").arg(DateText(sets.front().first), DateText(sets.back().last)), QString::fromStdString(owner), name });
            item->setData(0, Qt::UserRole, root);
        }
    }
    void Refresh()
    {
        m_backups->clear();
        QStringList roots;
        if (!m_root.isEmpty()) {
            AddFrom(m_root, m_root);
            roots << m_root;
        }
        for (auto const& place : Destinations()) {
            if (!roots.contains(place.root))
                AddFrom(place.root, place.name);
        }
        m_backups->setCurrentItem(m_backups->topLevelItem(0));
        SetNextEnabled(m_backups->currentItem());
    }

    void MakeFiles()
    {
        auto* page = AddPage(Tr("Browse or search your backup for files and folders to restore"));
        m_version = Text(page, Tr("All files will be restored to their latest version."), 38, 62, 540);
        auto* date = Link(page, Tr("Choose a different date"), 38, 78);
        connect(date, &QAbstractButton::clicked, this, &RestoreWindow::ChooseDate);
        m_list = new QTreeWidget(page);
        m_list->setGeometry(38, 129, 436, 248);
        m_list->setRootIsDecorated(false);
        m_list->setSelectionMode(QAbstractItemView::ExtendedSelection);
        m_list->setHeaderLabels({ Tr("Name"), Tr("In Folder"), Tr("Date modified") });
        m_list->setColumnWidth(0, 142);
        m_list->setColumnWidth(1, 150);
        m_hint = Text(page, Tr("Click Browse for files, Browse for folders, or Search to add files to this list."), 60, 170, 392, true);
        m_hint->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
        connect(Button(page, Tr("&Search..."), 485, 129, 117), &QPushButton::clicked, this, [this] {
            SearchWindow window(m_files, this);
            if (window.exec() == QDialog::Accepted)
                Take(window.Chosen());
        });
        auto const browse = [this](bool forFolders) {
            BrowseWindow window(m_files, forFolders, this);
            if (window.exec() == QDialog::Accepted)
                Take(window.Chosen());
        };
        connect(Button(page, Tr("Browse for f&iles"), 485, 161, 117), &QPushButton::clicked, this, [browse] { browse(false); });
        connect(Button(page, Tr("Browse for f&olders"), 485, 197, 117), &QPushButton::clicked, this, [browse] { browse(true); });
        m_remove = Button(page, Tr("R&emove"), 485, 315, 117);
        m_removeAll = Button(page, Tr("Remove &all"), 485, 351, 117);
        connect(m_remove, &QPushButton::clicked, this, [this] {
            qDeleteAll(m_list->selectedItems());
            Look();
        });
        connect(m_removeAll, &QPushButton::clicked, this, [this] {
            m_list->clear();
            Look();
        });
        connect(m_list, &QTreeWidget::itemSelectionChanged, this, &RestoreWindow::Look);
    }
    void Open(QString const& root, QString const& owner)
    {
        m_store = std::make_unique<Store>(root.toStdString(), owner.toStdString());
        m_upTo = -1;
        m_files = m_store->Read();
        m_list->clear();
    }
    void ChooseDate()
    {
        QDialog dialog(this);
        dialog.setWindowTitle(Tr("Restore Files"));
        dialog.setFixedSize(380, 130);
        Text(&dialog, Tr("All files will be restored to the version they were on the date the backup was made."), 16, 14, 350);
        auto* box = new QComboBox(&dialog);
        box->setGeometry(16, 52, 348, 23);
        box->setAccessibleName(Tr("Date and time"));
        auto const& all = m_store->Backups();
        for (int i = int(all.size()) - 1; i >= 0; --i)
            box->addItem(DateText(Store::TimeOf(all[std::size_t(i)].name)), i);
        box->setCurrentIndex(std::max(0, box->findData(m_upTo < 0 ? int(all.size()) - 1 : m_upTo)));
        auto* ok = Button(&dialog, Tr("OK"), 190, 94, 84);
        connect(ok, &QPushButton::clicked, &dialog, &QDialog::accept);
        connect(Button(&dialog, Tr("Cancel"), 280, 94, 84), &QPushButton::clicked, &dialog, &QDialog::reject);
        if (dialog.exec() != QDialog::Accepted || box->currentIndex() < 0)
            return;
        bool const isLatest = box->currentIndex() == 0;
        m_upTo = isLatest ? -1 : box->currentData().toInt();
        m_files = m_store->Read(m_upTo);
        m_version->setText(isLatest ? Tr("All files will be restored to their latest version.") : Tr("All files will be restored to the version from %1.").arg(box->currentText()));
        m_list->clear();
        Look();
    }
    void Take(QStringList const& paths)
    {
        for (auto const& path : paths) {
            bool isThere = false;
            for (int i = 0; i < m_list->topLevelItemCount(); ++i)
                isThere = isThere || m_list->topLevelItem(i)->data(0, Qt::UserRole).toString() == path;
            if (isThere)
                continue;
            auto const version = m_files.find(path.toStdString());
            bool const isFolder = version == m_files.end() || version->second.kind == Version::Kind::Folder;
            auto* item = new QTreeWidgetItem(m_list, { path.section(QLatin1Char('/'), -1), QLatin1Char('/') + path.section(QLatin1Char('/'), 0, -2), isFolder ? QString() : DateText(version->second.modified) });
            item->setIcon(0, IconOf(item->text(0), isFolder));
            item->setData(0, Qt::UserRole, path);
        }
        Look();
    }
    void Look()
    {
        bool const hasFiles = m_list->topLevelItemCount();
        m_hint->setVisible(!hasFiles);
        m_remove->setEnabled(!m_list->selectedItems().isEmpty());
        m_removeAll->setEnabled(hasFiles);
        if (Current() == Files)
            SetNextEnabled(hasFiles);
    }

    void MakeWhere()
    {
        auto* page = AddPage(Tr("Where do you want to restore your files?"));
        m_original = new QRadioButton(Tr("In the &original location"), page);
        m_original->setGeometry(38, 66, 400, 18);
        m_original->setChecked(true);
        m_other = new QRadioButton(Tr("In the &following location:"), page);
        m_other->setGeometry(38, 94, 400, 18);
        m_folder = new QLineEdit(page);
        m_folder->setGeometry(56, 118, 400, 23);
        m_folder->setAccessibleName(Tr("In the following location:"));
        auto* browse = Button(page, Tr("Bro&wse..."), 464, 118, 90);
        m_keeps = new QCheckBox(Tr("Restore the files to their original &subfolders"), page);
        m_keeps->setGeometry(56, 150, 460, 18);
        m_keeps->setChecked(true);
        connect(browse, &QPushButton::clicked, this, [this] {
            if (auto const folder = AskFolder(); !folder.isEmpty())
                m_folder->setText(folder);
        });
        auto const look = [this, browse] {
            bool const isOther = m_other->isChecked();
            for (QWidget* widget : { static_cast<QWidget*>(m_folder), static_cast<QWidget*>(browse), static_cast<QWidget*>(m_keeps) })
                widget->setEnabled(isOther);
            if (Current() == Where)
                SetNextEnabled(!isOther || m_folder->text().startsWith(QLatin1Char('/')));
        };
        connect(m_other, &QRadioButton::toggled, this, look);
        connect(m_folder, &QLineEdit::textChanged, this, look);
        look();
    }
    QString AskFolder()
    {
        UseExplorerDialogs();
        FileDialog dialog(FileDialog::Mode::Directory, this);
        return dialog.exec() == QDialog::Accepted && !dialog.Files().isEmpty() ? dialog.Files().first() : QString();
    }

    void MakeWork()
    {
        auto* page = AddPage(Tr("Restoring files..."));
        m_what = Text(page, {}, 38, 66, 556);
        m_bar = new QProgressBar(page);
        m_bar->setTextVisible(false);
        m_bar->setGeometry(38, 92, 556, 16);
        m_view = Link(page, Tr("View restored files"), 38, 128);
        connect(m_view, &QAbstractButton::clicked, this, [this] {
            auto const& path = m_request.folder.empty() ? "/" + m_request.paths.front().substr(0, m_request.paths.front().rfind('/')) : m_request.folder.string();
            Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/FileManager"), QString::fromStdString(path) });
        });
        m_result = Text(page, {}, 38, 156, 556);
        m_result->setTextInteractionFlags(Qt::TextSelectableByMouse);
    }

    void Enter(int page)
    {
        if (page == Files) {
            Look();
        } else if (page == Where) {
            SetNext(Tr("&Restore"), m_original->isChecked() || m_folder->text().startsWith(QLatin1Char('/')));
        } else if (page == Work) {
            SetBackEnabled(false);
            SetNext({});
            SetCancel(Tr("&Stop"));
            m_view->hide();
            Begin();
        }
    }
    void Next(int page)
    {
        if (page == Select) {
            auto const* item = m_backups->currentItem();
            if (!item)
                return;
            Open(item->data(0, Qt::UserRole).toString(), item->text(1));
            Go(Files);
        } else if (page == Files) {
            Go(Where);
        } else if (page == Where) {
            Go(Work);
        }
    }

    void Begin()
    {
        m_request.paths.clear();
        for (int i = 0; i < m_list->topLevelItemCount(); ++i)
            m_request.paths.push_back(m_list->topLevelItem(i)->data(0, Qt::UserRole).toString().toStdString());
        m_request.upTo = m_upTo;
        m_request.folder = m_other->isChecked() ? std::filesystem::path(m_folder->text().toStdString()) : std::filesystem::path();
        m_request.keepsFolders = m_keeps->isChecked();
        m_thread.reset(QThread::create([this] {
            Backup::Watcher watcher;
            watcher.isCancelled = &m_isCancelled;
            watcher.progress = [this](std::string const& what, std::uint64_t done, std::uint64_t all) {
                QMetaObject::invokeMethod(this, [this, what, percent = all ? int(100 * done / all) : 0] {
                    m_what->setText(m_what->fontMetrics().elidedText(QString::fromStdString(what), Qt::ElideMiddle, m_what->width()));
                    m_bar->setValue(percent);
                }, Qt::QueuedConnection);
            };
            auto const decide = [this](Backup::Conflict const& conflict) {
                if (m_forAll)
                    return *m_forAll;
                auto decision = Backup::Decision::Cancel;
                if (!m_isCancelled)
                    QMetaObject::invokeMethod(this, [&] { decision = Ask(conflict); }, Qt::BlockingQueuedConnection);
                return decision;
            };
            auto const result = Backup::Restore(*m_store, m_request, decide, watcher);
            QMetaObject::invokeMethod(this, [this, result] { End(result); }, Qt::QueuedConnection);
        }));
        m_thread->start();
    }
    // As when copying
    Backup::Decision Ask(Backup::Conflict const& conflict)
    {
        QFileInfo const there(QString::fromStdString(conflict.path.string()));
        QMessageBox box(QMessageBox::Question, Tr("Restore Files"), Tr("There is already a file with the same name in this location."), QMessageBox::NoButton, this);
        box.setInformativeText(Tr("%1\n\nIn the backup: %2, %3\nIn the folder: %4, %5").arg(there.absoluteFilePath(), SizeText(qint64(conflict.saved.size)), DateText(conflict.saved.modified), SizeText(there.size()), QLocale().toString(there.lastModified(), QLocale::ShortFormat)));
        auto* replace = box.addButton(Tr("Copy and Replace"), QMessageBox::AcceptRole);
        auto* skip = box.addButton(Tr("Don't copy"), QMessageBox::AcceptRole);
        auto* both = box.addButton(Tr("Copy, but keep both files"), QMessageBox::AcceptRole);
        auto* cancel = box.addButton(Tr("Cancel"), QMessageBox::RejectRole);
        box.setDefaultButton(skip);
        box.setEscapeButton(cancel);
        auto* all = new QCheckBox(Tr("Do this for all conflicts"));
        box.setCheckBox(all);
        box.exec();
        auto const decision = box.clickedButton() == replace ? Backup::Decision::Replace : box.clickedButton() == skip ? Backup::Decision::Skip : box.clickedButton() == both ? Backup::Decision::KeepBoth : Backup::Decision::Cancel;
        if (all->isChecked() && decision != Backup::Decision::Cancel)
            m_forAll = decision;
        return decision;
    }
    void End(Backup::Restored const& result)
    {
        m_bar->setValue(result.isCancelled || !result.error.empty() ? 0 : 100);
        m_what->setText(result.isCancelled ? Tr("The restore was stopped. %1 file(s) were restored.").arg(result.files) : result.error.empty() ? Tr("Your files have been restored. (%1)").arg(result.files) : Said(result.error));
        m_view->setVisible(result.files > 0);
        QStringList problems;
        for (auto const& problem : result.problems) {
            auto const colon = problem.find(": ");
            problems << (colon == std::string::npos ? Said(problem) : QString::fromStdString(problem.substr(0, colon + 2)) + Said(problem.substr(colon + 2)));
            if (problems.size() == 10)
                break;
        }
        if (!problems.isEmpty())
            m_result->setText(Tr("These files could not be restored:") + QLatin1Char('\n') + problems.join(QLatin1Char('\n')));
        m_result->setFixedHeight(260);
        SetNext(Tr("&Finish"));
        SetCancel({});
        disconnect(this, &WizardFrame::NextClicked, nullptr, nullptr);
        connect(this, &WizardFrame::NextClicked, this, &QDialog::accept);
    }
    void reject() override
    {
        if (Current() == Work && m_thread && m_thread->isRunning()) {
            if (QMessageBox::question(this, windowTitle(), Tr("Are you sure you want to cancel restore?")) == QMessageBox::Yes)
                m_isCancelled = true;
            return;
        }
        WizardFrame::reject();
    }

    QString m_root;
    std::unique_ptr<Store> m_store;
    Store::Files m_files;
    int m_upTo { -1 };
    Backup::RestoreRequest m_request;
    std::unique_ptr<QThread> m_thread;
    std::atomic<bool> m_isCancelled { false };
    std::optional<Backup::Decision> m_forAll;
    QTreeWidget* m_backups;
    QLabel* m_version;
    QTreeWidget* m_list;
    QLabel* m_hint;
    QPushButton* m_remove;
    QPushButton* m_removeAll;
    QRadioButton* m_original;
    QRadioButton* m_other;
    QLineEdit* m_folder;
    QCheckBox* m_keeps;
    QLabel* m_what;
    QProgressBar* m_bar;
    QAbstractButton* m_view;
    QLabel* m_result;
};

}

void RestoreFiles(bool asksWhere)
{
    auto const plan = Backup::Plan::Load();
    auto const root = plan.location.Root();
    bool const hasBackup = !root.empty() && !Store(root).Backups().empty();
    RestoreWindow window(asksWhere || !hasBackup, plan);
    window.exec();
}

}
