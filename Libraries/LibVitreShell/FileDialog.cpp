// SPDX-License-Identifier: BSD-2-Clause
#include "FileDialog.h"

#include "FileClipboard.h"
#include "FileDialogFrame.h"

#include "NaturalOrder.h"
#include "FileModel.h"
#include "Launcher.h"
#include "PathBar.h"
#include "Places.h"
#include "Thumbnails.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/Sound.h>
#include <LibVitreCore/XdgPaths.h>

#include <QApplication>
#include <QClipboard>
#include <QDropEvent>
#include <QMimeData>
#include <QMouseEvent>
#include <QComboBox>
#include <QCompleter>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QMenu>
#include <QMessageBox>
#include <QMimeDatabase>
#include <QPainter>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollBar>
#include <QShortcut>
#include <QSortFilterProxyModel>
#include <QSplitter>
#include <QStackedWidget>
#include <QStandardItemModel>
#include <QStandardPaths>
#include <QStringListModel>
#include <QTextStream>
#include <QThread>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>

namespace Vitre {

static constexpr int s_pathRole = QFileSystemModel::FilePathRole;
static constexpr int s_mostFound = 1000;
static constexpr int s_mostRecent = 50;

// Not in the settings file, which would make every program read it again.
static std::filesystem::path StateFile() { return XdgPaths::SettingsFile().parent_path() / "FileDialog.ini"; }

// Sorts and filters both models: directories first, and "File 2" before
// "File 10".
class FileProxy final : public QSortFilterProxyModel {
public:
    FileProxy(Thumbnails& thumbnails, QObject* parent)
        : QSortFilterProxyModel(parent)
        , m_thumbnails(thumbnails)
    {
    }

    void SetFilter(FileFilter const& filter)
    {
        Change([&] {
            m_mimeTypes = filter.mimeTypes;
            m_patterns.clear();
            for (auto const& pattern : filter.patterns) {
                if (pattern != QLatin1String("*") && pattern != QLatin1String("*.*"))
                    m_patterns << QRegularExpression(QRegularExpression::wildcardToRegularExpression(pattern), QRegularExpression::CaseInsensitiveOption);
                else
                    m_all = true;
            }
            m_all = (m_patterns.isEmpty() && m_mimeTypes.isEmpty()) || filter.patterns.contains(QLatin1String("*")) || filter.patterns.contains(QLatin1String("*.*"));
        });
    }
    void SetDirectory(QString const& path)
    {
        Change([&] { m_directory = path; });
    }
    void SetOnlyDirectories(bool only)
    {
        Change([&] { m_onlyDirectories = only; });
    }
    void SetShowHidden(bool show)
    {
        Change([&] { m_showHidden = show; });
    }
    bool ShowsHidden() const { return m_showHidden; }
    void SetThumbnails(bool use)
    {
        m_useThumbnails = use;
        if (rowCount())
            Q_EMIT dataChanged(index(0, 0), index(rowCount() - 1, 0), { Qt::DecorationRole });
    }

    QVariant data(QModelIndex const& index, int role) const override
    {
        if (role != Qt::DecorationRole || index.column() != 0 || !m_useThumbnails)
            return QSortFilterProxyModel::data(index, role);
        QFileInfo const file(index.data(s_pathRole).toString());
        QPixmap picture;
        if (Thumbnails::IsPicture(file))
            picture = m_thumbnails.For(file);
        bool const isIcon = picture.isNull();
        if (isIcon)
            picture = QSortFilterProxyModel::data(index, role).value<QIcon>().pixmap(QSize(48, 48), 1.0);
        // All of one size, so that the names are below each other.
        QPixmap cell(Thumbnails::Size + 4, Thumbnails::Size + 4);
        cell.fill(Qt::transparent);
        QPainter painter(&cell);
        QPoint const corner((cell.width() - picture.width()) / 2, (cell.height() - picture.height()) / 2);
        painter.drawPixmap(corner, picture);
        if (!isIcon) {
            painter.setPen(QColor(0x808080));
            painter.drawRect(QRect(corner - QPoint(1, 1), picture.size() + QSize(1, 1)));
        }
        return QIcon(cell);
    }

protected:
    bool filterAcceptsRow(int row, QModelIndex const& parent) const override
    {
        auto const index = sourceModel()->index(row, 0, parent);
        auto const path = index.data(s_pathRole).toString();
        auto const* files = qobject_cast<QFileSystemModel const*>(sourceModel());
        // The way to the directory has to stay.
        if (files && files->filePath(parent) != m_directory)
            return true;
        if (path.contains(QLatin1String(":/")) && !path.startsWith(QLatin1Char('/')))
            return true; // a library
        QFileInfo const file(path);
        if (!m_showHidden && file.fileName().startsWith(QLatin1Char('.')))
            return false;
        if (file.isDir())
            return true;
        return !m_onlyDirectories && Matches(file);
    }

    bool lessThan(QModelIndex const& left, QModelIndex const& right) const override
    {
        QFileInfo const a(left.siblingAtColumn(0).data(s_pathRole).toString());
        QFileInfo const b(right.siblingAtColumn(0).data(s_pathRole).toString());
        if (a.isDir() != b.isDir())
            return a.isDir() == (sortOrder() == Qt::AscendingOrder);
        switch (left.column()) {
        case FileModel::Size:
            if (a.size() != b.size())
                return a.size() < b.size();
            break;
        case FileModel::Modified:
            if (a.lastModified() != b.lastModified())
                return a.lastModified() < b.lastModified();
            break;
        case FileModel::Type:
            if (auto const difference = m_order.compare(left.data().toString(), right.data().toString()))
                return difference < 0;
            break;
        default:
            break;
        }
        return m_order.compare(a.fileName(), b.fileName()) < 0;
    }

private:
    template<typename F>
    void Change(F const& change)
    {
        change();
        invalidate();
    }

    bool Matches(QFileInfo const& file) const
    {
        if (m_all)
            return true;
        auto const name = file.fileName();
        for (auto const& pattern : m_patterns) {
            if (pattern.match(name).hasMatch())
                return true;
        }
        if (m_mimeTypes.isEmpty())
            return false;
        auto const type = QMimeDatabase().mimeTypeForFile(file, QMimeDatabase::MatchExtension);
        return std::any_of(m_mimeTypes.begin(), m_mimeTypes.end(), [&](auto const& wanted) {
            return wanted.endsWith(QLatin1String("/*")) ? type.name().startsWith(wanted.chopped(1)) : type.inherits(wanted);
        });
    }

    Thumbnails& m_thumbnails;
    QCollator m_order { NaturalOrder() };
    QList<QRegularExpression> m_patterns;
    QStringList m_mimeTypes;
    QString m_directory;
    bool m_all { true };
    bool m_onlyDirectories { false };
    bool m_showHidden { false };
    bool m_useThumbnails { false };
};

static QString const RecentPlace = QStringLiteral("recent:/");

// The user's favorites and all disks. Directories are read when they are opened.
class PlacesTree final : public QTreeWidget {
public:
    std::function<void(QString const&)> Chosen;

    PlacesTree()
    {
        setHeaderHidden(true);
        setIconSize({ 16, 16 });
        setIndentation(16);
        setTextElideMode(Qt::ElideRight);
        setUniformRowHeights(true);
        setAccessibleName(FileDialog::tr("Places"));
        setExpandsOnDoubleClick(false); // the first click has already gone there
        header()->setStretchLastSection(false);
        header()->setSectionResizeMode(QHeaderView::ResizeToContents);
        connect(this, &QTreeWidget::itemExpanded, this, &PlacesTree::Read);
        connect(this, &QTreeWidget::itemClicked, this, [this](auto* item) { Choose(*item); });
        connect(this, &QTreeWidget::itemActivated, this, [this](auto* item) { Choose(*item); });
    }
    QSize sizeHint() const override { return { 180, 200 }; }

    void Fill(bool withRecent)
    {
        auto* favorites = new QTreeWidgetItem(this, { FileDialog::tr("Favorites") });
        favorites->setIcon(0, QIcon::fromTheme(QStringLiteral("favorites"), QIcon::fromTheme(QStringLiteral("folder"))));
        QStringList known;
        auto const add = [&](QTreeWidgetItem* parent, QIcon const& icon, QString const& name, QString const& path) {
            if (known.contains(path))
                return;
            known << path;
            Add(*parent, icon, name, path);
        };
        if (withRecent)
            add(favorites, QIcon::fromTheme(QStringLiteral("document-open-recent")), FileDialog::tr("Recent"), RecentPlace);
        using S = QStandardPaths;
        for (auto const& [location, name] : { std::pair { S::DesktopLocation, FileDialog::tr("Desktop") }, { S::DocumentsLocation, FileDialog::tr("My Documents") },
                 { S::DownloadLocation, FileDialog::tr("Downloads") }, { S::PicturesLocation, FileDialog::tr("My Pictures") },
                 { S::MusicLocation, FileDialog::tr("My Music") }, { S::MoviesLocation, FileDialog::tr("My Videos") } }) {
            auto const path = S::writableLocation(location);
            if (path != QDir::homePath() && QFileInfo(path).isDir())
                add(favorites, IconOfPlace(path), name, path);
        }
        // Explorer's own, and those that GTK programs and many others share
        auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
        for (int i = 1; auto const place = settings.Get("Favorites", "Place" + std::to_string(i)); ++i) {
            if (auto const path = QString::fromStdString(*place); path.startsWith(QLatin1Char('/')) && QFileInfo(path).isDir())
                add(favorites, IconOfPlace(path), NameOfPlace(path), path);
        }
        QFile bookmarks(S::writableLocation(S::GenericConfigLocation) + QStringLiteral("/gtk-3.0/bookmarks"));
        if (bookmarks.open(QIODevice::ReadOnly)) {
            QTextStream lines(&bookmarks);
            while (!lines.atEnd()) {
                auto const line = lines.readLine();
                auto const name = line.section(QLatin1Char(' '), 1);
                if (auto const path = QUrl(line.section(QLatin1Char(' '), 0, 0)).toLocalFile(); !path.isEmpty() && QFileInfo(path).isDir())
                    add(favorites, IconOfPlace(path), name.isEmpty() ? NameOfPlace(path) : name, path);
            }
        }
        m_computer = new QTreeWidgetItem(this, { NameOfPlace(ComputerPlace) });
        m_computer->setIcon(0, IconOfPlace(ComputerPlace));
        Add(*m_computer, QIcon::fromTheme(QStringLiteral("user-home"), QIcon::fromTheme(QStringLiteral("folder"))), QFileInfo(QDir::homePath()).fileName(), QDir::homePath());
        for (auto const& volume : Volumes())
            Add(*m_computer, volume.icon, volume.name, volume.path);
        favorites->setExpanded(true);
        m_computer->setExpanded(true);
    }

    // Marks this directory, and opens the way to it.
    void Show(QString const& path)
    {
        if (currentItem() && currentItem()->data(0, Qt::UserRole) == path)
            return;
        for (int i = 0; i < topLevelItem(0)->childCount(); ++i) {
            if (auto* item = topLevelItem(0)->child(i); item->data(0, Qt::UserRole) == path) {
                setCurrentItem(item);
                return;
            }
        }
        // From the nearest place
        QTreeWidgetItem* item = nullptr;
        for (int i = 0; i < m_computer->childCount(); ++i) {
            auto* place = m_computer->child(i);
            if (IsWithin(path, PathOf(*place)) && (!item || PathOf(*place).size() > PathOf(*item).size()))
                item = place;
        }
        while (item && PathOf(*item) != path) {
            Read(item);
            QTreeWidgetItem* next = nullptr;
            for (int i = 0; i < item->childCount() && !next; ++i) {
                if (IsWithin(path, PathOf(*item->child(i))))
                    next = item->child(i);
            }
            if (!next) {
                // Hidden ones are only shown when one is in them.
                auto const& base = PathOf(*item);
                auto const name = path.mid(base.size() + (base.endsWith(QLatin1Char('/')) ? 0 : 1)).section(QLatin1Char('/'), 0, 0);
                next = Add(*item, QIcon::fromTheme(QStringLiteral("folder")), name, QDir(base).filePath(name));
            }
            item->setExpanded(true);
            item = next;
        }
        setCurrentItem(item);
        // Once it knows how wide it is
        QTimer::singleShot(0, this, [this] {
            if (!currentItem())
                return;
            scrollToItem(currentItem());
            int depth = 0;
            for (auto* parent = currentItem()->parent(); parent; parent = parent->parent())
                ++depth;
            // Its parent's icon stays in sight.
            horizontalScrollBar()->setValue(depth > 2 ? (depth - 1) * indentation() : 0);
        });
    }

private:
    static QString PathOf(QTreeWidgetItem const& item) { return item.data(0, Qt::UserRole).toString(); }
    static bool IsWithin(QString const& path, QString const& directory)
    {
        return path == directory || path.startsWith(directory.endsWith(QLatin1Char('/')) ? directory : directory + QLatin1Char('/'));
    }

    static QTreeWidgetItem* Add(QTreeWidgetItem& parent, QIcon const& icon, QString const& name, QString const& path)
    {
        auto* item = new QTreeWidgetItem(&parent, { name });
        item->setIcon(0, icon);
        item->setData(0, Qt::UserRole, path);
        item->setToolTip(0, path.startsWith(QLatin1Char('/')) ? path.toHtmlEscaped() : name);
        bool const canOpen = path.startsWith(QLatin1Char('/')) && QDirIterator(path, QDir::Dirs | QDir::NoDotAndDotDot).hasNext();
        item->setChildIndicatorPolicy(canOpen ? QTreeWidgetItem::ShowIndicator : QTreeWidgetItem::DontShowIndicatorWhenChildless);
        return item;
    }

    void Read(QTreeWidgetItem* item)
    {
        if (item->data(0, s_readRole).toBool() || !PathOf(*item).startsWith(QLatin1Char('/')))
            return;
        item->setData(0, s_readRole, true);
        auto names = QDir(PathOf(*item)).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
        auto const order = NaturalOrder();
        std::sort(names.begin(), names.end(), order);
        auto const icon = QIcon::fromTheme(QStringLiteral("folder"));
        for (auto const& name : names)
            Add(*item, icon, name, QDir(PathOf(*item)).filePath(name));
        if (names.isEmpty())
            item->setChildIndicatorPolicy(QTreeWidgetItem::DontShowIndicatorWhenChildless);
    }

    void Choose(QTreeWidgetItem& item)
    {
        if (auto const path = PathOf(item); !path.isEmpty())
            Chosen(path);
        else
            item.setExpanded(!item.isExpanded());
    }

    static constexpr int s_readRole = Qt::UserRole + 1;
    QTreeWidgetItem* m_computer { nullptr };
};

FileFilter FileDialog::ParseFilter(QString const& text)
{
    auto const open = text.lastIndexOf(QLatin1Char('('));
    auto const close = text.lastIndexOf(QLatin1Char(')'));
    if (open < 0 || close < open)
        return { text, text.contains(QLatin1Char('*')) ? text.split(QLatin1Char(' '), Qt::SkipEmptyParts) : QStringList() };
    static QRegularExpression const separators(QStringLiteral("[\\s;]+"));
    return { text.left(open).trimmed(), text.mid(open + 1, close - open - 1).split(separators, Qt::SkipEmptyParts) };
}

FileDialog::FileDialog(Mode mode, QWidget* parent)
    : QDialog(parent)
    , m_frame(FileDialogFrame::Make() && XdgPaths::IsSince("Vista") ? FileDialogFrame::Make()() : nullptr)
    , m_mode(mode)
    , m_model(new FileModel(this))
    , m_found(new QStandardItemModel(this))
    , m_thumbnails(new Thumbnails(this))
    , m_middle(new QSplitter)
    , m_views(new QStackedWidget)
    , m_icons(m_frame ? m_frame->MakeIcons() : new QListView)
    , m_table(m_frame ? m_frame->MakeTable() : new QTreeView)
    , m_empty(new QLabel(m_views))
    , m_name(new QLineEdit)
    , m_names(new QStringListModel(this))
    , m_filter(new QComboBox)
    , m_accept(new QPushButton)
    , m_extras(new QWidget)
{
    m_proxy = new FileProxy(*m_thumbnails, this);
    setWindowTitle(mode == Mode::Save ? tr("Save As") : mode == Mode::Directory ? tr("Browse for Folder") : tr("Open"));
    setSizeGripEnabled(!m_frame);
    m_model->setFilter(QDir::AllEntries | QDir::AllDirs | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
    m_proxy->setSourceModel(m_model);
    m_proxy->SetOnlyDirectories(mode == Mode::Directory);

    // All views show the same.
    m_allViews = { m_icons, m_table };
    if (m_frame)
        m_allViews << m_frame->MakeOthers();
    for (auto* view : std::as_const(m_allViews))
        view->setModel(m_proxy);
    m_table->setRootIsDecorated(false);
    m_table->setItemsExpandable(false);
    m_table->setUniformRowHeights(true);
    m_table->setSortingEnabled(true);
    m_table->sortByColumn(FileModel::Name, Qt::AscendingOrder);
    if (!m_frame) {
        m_table->setAllColumnsShowFocus(true);
        m_icons->setResizeMode(QListView::Adjust);
        m_icons->setUniformItemSizes(true);
        m_icons->setTextElideMode(Qt::ElideMiddle);
    }
    for (auto* view : std::as_const(m_allViews)) {
        view->setSelectionMode(mode == Mode::OpenSeveral ? QAbstractItemView::ExtendedSelection : QAbstractItemView::SingleSelection);
        view->setSelectionBehavior(QAbstractItemView::SelectRows);
        view->setEditTriggers(QAbstractItemView::EditKeyPressed);
        view->setContextMenuPolicy(Qt::CustomContextMenu);
        view->setAccessibleName(tr("Files"));
        view->installEventFilter(this);
        view->setDragEnabled(true);
        view->viewport()->setAcceptDrops(true);
        view->viewport()->installEventFilter(this);
        m_views->addWidget(view);
        connect(view, &QAbstractItemView::activated, this, &FileDialog::Activated);
        connect(view, &QWidget::customContextMenuRequested, this, &FileDialog::ShowContextMenu);
        connect(view->selectionModel(), &QItemSelectionModel::selectionChanged, this, &FileDialog::SelectionChanged);
    }
    m_empty->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_empty->setMargin(12);
    m_empty->move(2, 20);

    auto* cancel = new QPushButton(tr("Cancel"));
    m_accept->setDefault(true);
    cancel->setAutoDefault(false);
    MakeButtons();
    m_frame ? LayOutFrame(*cancel) : LayOut(*cancel);

    auto* completer = new QCompleter(m_names, m_name);
    completer->setCaseSensitivity(Qt::CaseInsensitive);
    completer->setMaxVisibleItems(10);
    m_name->setCompleter(completer);
    m_name->installEventFilter(this);
    connect(m_name, &QLineEdit::textEdited, this, [this] { m_hasTyped = true; });
    connect(m_accept, &QPushButton::clicked, this, &FileDialog::Accept);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_filter, &QComboBox::currentIndexChanged, this, [this](int index) {
        if (index < 0 || index >= m_filters.size())
            return;
        m_proxy->SetFilter(m_filters[index]);
        // "picture.png" becomes "picture.jpg", as the user wants that kind now.
        if (m_mode == Mode::Save && !m_name->text().isEmpty()) {
            auto const base = QFileInfo(m_name->text()).completeBaseName();
            for (auto const& filter : m_filters) {
                if (!base.isEmpty() && filter.patterns.contains(QStringLiteral("*.") + QFileInfo(m_name->text()).suffix()) && !m_filters[index].patterns.value(0).mid(2).contains(QLatin1Char('*')) && m_filters[index].patterns.value(0).startsWith(QLatin1String("*."))) {
                    if (!m_filters[index].patterns.contains(QStringLiteral("*.") + QFileInfo(m_name->text()).suffix()))
                        m_name->setText(base + m_filters[index].patterns.value(0).mid(1));
                    break;
                }
            }
        }
        Q_EMIT FilterChanged(index);
    });
    connect(m_thumbnails, &Thumbnails::Ready, m_icons, [this] { m_icons->viewport()->update(); });

    auto const relist = [this] {
        auto const root = m_isFound ? QModelIndex() : m_proxy->mapFromSource(m_model->index(m_directory));
        // The views lose it when a directory on the way was read again.
        for (auto* view : std::as_const(m_allViews)) {
            if (view->rootIndex() != root)
                view->setRootIndex(root);
        }
        QStringList names;
        int const count = m_proxy->rowCount(root);
        for (int row = 0; row < std::min(count, 5000); ++row)
            names << m_proxy->index(row, 0, root).data().toString();
        m_names->setStringList(names);
        m_empty->setText(count ? QString() : m_isFound ? tr("Nothing was found.") : tr("This folder is empty."));
        m_empty->adjustSize();
        m_empty->setVisible(count == 0);
        m_empty->raise();
        if (m_newFolder.isEmpty())
            return;
        if (auto const index = m_proxy->mapFromSource(m_model->index(m_newFolder)); index.isValid()) {
            m_newFolder.clear();
            CurrentView()->setCurrentIndex(index);
            CurrentView()->setFocus();
            CurrentView()->edit(index);
        }
    };
    auto* settled = new QTimer(this);
    settled->setSingleShot(true);
    settled->setInterval(50);
    connect(settled, &QTimer::timeout, this, relist);
    for (auto const signal : { &QAbstractItemModel::layoutChanged })
        connect(m_proxy, signal, settled, qOverload<>(&QTimer::start));
    connect(m_proxy, &QAbstractItemModel::rowsInserted, settled, qOverload<>(&QTimer::start));
    connect(m_proxy, &QAbstractItemModel::rowsRemoved, settled, qOverload<>(&QTimer::start));
    connect(m_proxy, &QAbstractItemModel::modelReset, settled, qOverload<>(&QTimer::start));
    connect(m_model, &QFileSystemModel::directoryLoaded, settled, qOverload<>(&QTimer::start));

    auto const shortcut = [this](QKeySequence const& keys, auto action) { connect(new QShortcut(keys, this), &QShortcut::activated, this, action); };
    shortcut(QKeySequence(Qt::ALT | Qt::Key_Left), [this] { GoInHistory(-1); });
    shortcut(QKeySequence(Qt::ALT | Qt::Key_Right), [this] { GoInHistory(1); });
    shortcut(QKeySequence(Qt::ALT | Qt::Key_Up), [this] { m_up->click(); });
    shortcut(QKeySequence(Qt::Key_F5), [this] { Refresh(); });
    shortcut(QKeySequence(Qt::CTRL | Qt::Key_L), [this] {
        if (m_path)
            m_path->Edit();
    });
    shortcut(QKeySequence(Qt::CTRL | Qt::Key_F), [this] {
        if (!m_frame)
            m_search->setFocus();
    });
    shortcut(QKeySequence(Qt::CTRL | Qt::Key_H), [this] { m_proxy->SetShowHidden(!m_proxy->ShowsHidden()); });
    shortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_N), [this] { NewFolder(); });

    auto const state = ConfigFile::Load(StateFile()).value_or(ConfigFile {});
    if (!m_frame)
        resize(std::clamp(state.GetInt("Window", "Width").value_or(660), 460, 4000), std::clamp(state.GetInt("Window", "Height").value_or(430), 320, 4000));
    m_proxy->SetShowHidden(state.GetBool("View", "ShowHidden").value_or(false));
    if (!m_frame)
        SetView(View(std::clamp(state.GetInt("View", "Mode").value_or(int(View::List)), 0, int(View::Details))));
    m_directory = QString::fromStdString(state.Get("Window", "Directory").value_or(""));
    if (!QFileInfo(m_directory).isDir())
        m_directory = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    if (!QFileInfo(m_directory).isDir())
        m_directory = QDir::homePath();
    if (!m_frame)
        m_middle->setSizes({ std::clamp(state.GetInt("Window", "Tree").value_or(180), 80, 1000), 1000 });
    SetAcceptLabel({});
    SetFilters({});
    m_name->setFocus();
}

void FileDialog::LayOut(QPushButton& cancel)
{
    m_places = new PlacesTree;
    m_places->setMinimumWidth(80);
    m_places->Fill(m_mode == Mode::Open || m_mode == Mode::OpenSeveral);
    m_places->Chosen = [this](QString const& path) {
        if (path == RecentPlace)
            ShowRecent();
        else
            Navigate(path);
    };

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(6, 6, 6, 6);
    layout->setSpacing(6);
    layout->addWidget(MakeBar());
    m_middle->addWidget(m_places);
    m_middle->addWidget(m_views);
    m_middle->setStretchFactor(1, 1);
    m_middle->setChildrenCollapsible(false);
    m_middle->setHandleWidth(4);
    layout->addWidget(m_middle, 1);

    auto* bottom = new QGridLayout;
    bottom->setHorizontalSpacing(8);
    bottom->setVerticalSpacing(5);
    auto* nameLabel = new QLabel(m_mode == Mode::Directory ? tr("Folder:") : tr("File &name:"));
    nameLabel->setBuddy(m_name);
    auto* typeLabel = new QLabel(m_mode == Mode::Save ? tr("Save as &type:") : tr("Files of &type:"));
    typeLabel->setBuddy(m_filter);
    for (auto* button : { m_accept, &cancel })
        button->setFixedSize(75, 23);
    bottom->addWidget(nameLabel, 0, 0);
    bottom->addWidget(m_name, 0, 1);
    bottom->addWidget(m_accept, 0, 2);
    bottom->addWidget(typeLabel, 1, 0);
    bottom->addWidget(m_filter, 1, 1);
    bottom->addWidget(&cancel, 1, 2);
    bottom->setColumnStretch(1, 1);
    bottom->setColumnMinimumWidth(0, 126);
    layout->addLayout(bottom);
    auto* extras = new QVBoxLayout(m_extras);
    extras->setContentsMargins(134, 0, 0, 0);
    m_extras->hide();
    layout->addWidget(m_extras);
    if (m_mode == Mode::Directory) {
        typeLabel->hide();
        m_filter->hide();
    }
}

FileDialogFrame::Maker& FileDialogFrame::Make()
{
    static Maker s_maker;
    return s_maker;
}

void FileDialog::LayOutFrame(QPushButton& cancel)
{
    auto* extras = new QVBoxLayout(m_extras);
    extras->setContentsMargins(0, 0, 0, 0);
    m_extras->hide();
    m_frame->LayOut({ *this, m_mode == Mode::Save ? FileDialogFrame::Kind::Save : m_mode == Mode::Directory ? FileDialogFrame::Kind::Directory : FileDialogFrame::Kind::Open,
        *m_views, *m_name, *m_filter, *m_accept, cancel, *m_extras,
        [this](QString const& place) {
            // What the user has typed may also be a file.
            if (QFileInfo const chosen(place); chosen.isFile() && m_mode != Mode::Directory) {
                Navigate(chosen.absolutePath());
                SetName(chosen.fileName());
            } else if (IsPlace(place) || chosen.isDir()) {
                GoTo(place);
            } else {
                QMessageBox::warning(this, tr("Open"), tr("There is no folder \"%1\".").arg(place));
            }
        },
        [this](int step) { GoInHistory(step); }, [this] { return m_history; }, [this] { return int(m_position); },
        [this](QString const& words) { Search(words); },
        [this] { Refresh(); },
        [this] { NewFolder(); },
        [this] {
            if (auto const index = CurrentView()->currentIndex(); index.isValid() && !m_isFound)
                CurrentView()->edit(index.siblingAtColumn(0));
        },
        [this] { MoveToTrash(); }, [this](bool isCut) { Copy(isCut); }, [this] { Paste(); }, [] { return CanPaste(); },
        m_mode == Mode::OpenSeveral ? std::function<void()>([this] { CurrentView()->selectAll(); }) : nullptr, [this] { ShowProperties(); }, [this] { return Selected(); }, [this] { return m_proxy->ShowsHidden(); }, [this](bool show) { m_proxy->SetShowHidden(show); } });
    connect(m_model, &QFileSystemModel::directoryLoaded, this, [this](QString const& path) {
        if (path == m_directory)
            m_frame->Loaded();
    });
}

bool FileDialog::IsPlace(QString const& path) { return path == RecentPlace || path == ComputerPlace || path == LibrariesPlace || path.startsWith(ControlPlace + QStringLiteral("Library-")); }

void FileDialog::GoTo(QString const& place, bool remember)
{
    if (IsPlace(place) && isVisible() && place != m_place)
        Sound::Play("Navigating");
    if (!IsPlace(place)) {
        Navigate(place, remember);
        return;
    }
    auto const library = Library::FindPage(place.startsWith(ControlPlace) ? place.mid(ControlPlace.size()) : QString());
    if (library && library->Existing().size() == 1) {
        // Its only folder, but the user is still in the library.
        m_library = library;
        m_place = place;
        Navigate(library->SaveFolder(), remember);
        return;
    }
    QStringList paths;
    if (place == RecentPlace) {
        paths = RecentFiles(s_mostRecent);
    } else if (place == ComputerPlace) {
        for (auto const& volume : Volumes())
            paths << volume.path;
    } else if (place == LibrariesPlace) {
        for (auto const& each : Library::All())
            paths << ControlPlace + each.Page();
    } else if (library) {
        // The files of all folders together
        for (auto const& folder : library->Existing()) {
            for (auto const& file : QDir(folder).entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden))
                paths << file.filePath();
        }
    }
    if (remember && m_history.value(m_position) != place) {
        m_history = m_history.mid(0, m_position + 1) << place;
        m_position = m_history.size() - 1;
    }
    m_library = library;
    // New files go there.
    if (library && !library->SaveFolder().isEmpty())
        m_directory = library->SaveFolder();
    ShowPlaces(place, paths);
}

void FileDialog::ShowPlaces(QString const& place, QStringList const& paths)
{
    ShowFound({}, NameOfPlace(place));
    m_place = place;
    Found(paths);
    if (place == RecentPlace)
        m_proxy->sort(FileModel::Modified, Qt::DescendingOrder);
    TellFrame({}, false);
}

void FileDialog::TellFrame(QString const& title, bool isLoading)
{
    if (m_frame)
        m_frame->Show({ m_place.isEmpty() ? m_directory : m_place, title, m_library, isLoading });
}

// The compositor draws no title above an address of glass, except for dialogs, which begin
// theirs with this.
void FileDialog::changeEvent(QEvent* event)
{
    QDialog::changeEvent(event);
    if (event->type() == QEvent::WindowTitleChange && m_frame && !windowTitle().startsWith(QChar(0x2060)))
        setWindowTitle(QChar(0x2060) + windowTitle());
}

FileDialog::~FileDialog()
{
    if (m_stopSearch)
        *m_stopSearch = true;
}

// A frame has others, and only asks what these can do.
void FileDialog::MakeButtons()
{
    m_back = new QToolButton(this);
    m_forward = new QToolButton(this);
    m_up = new QToolButton(this);
    m_search = new QLineEdit(this);
    for (auto* widget : { static_cast<QWidget*>(m_back), static_cast<QWidget*>(m_forward), static_cast<QWidget*>(m_up), static_cast<QWidget*>(m_search) })
        widget->setVisible(!m_frame);
    connect(m_back, &QToolButton::clicked, this, [this] { GoInHistory(-1); });
    qApp->installEventFilter(this); // for the side buttons of the mouse
    connect(m_forward, &QToolButton::clicked, this, [this] { GoInHistory(1); });
    connect(m_up, &QToolButton::clicked, this, [this] { Navigate(m_isFound ? m_directory : QFileInfo(m_directory).absolutePath()); });
}

QWidget* FileDialog::MakeBar()
{
    auto* bar = new QWidget;
    auto* row = new QHBoxLayout(bar);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(2);
    auto const dress = [&](QToolButton* button, char const* icon, char const* fallback, QString const& name) {
        button->setAutoRaise(true);
        button->setIcon(Launcher::ToolbarIcon(icon, fallback));
        button->setIconSize({ 16, 16 });
        button->setFixedSize(23, 22);
        button->setToolTip(name);
        button->setAccessibleName(name);
        button->setFocusPolicy(Qt::TabFocus);
        row->addWidget(button);
    };
    auto const add = [&](char const* icon, char const* fallback, QString const& name) {
        auto* button = new QToolButton;
        dress(button, icon, fallback, name);
        return button;
    };
    for (auto const& [button, icon, fallback, name] : { std::tuple { m_back, "back", "go-previous", tr("Back") }, { m_forward, "forward", "go-next", tr("Forward") }, { m_up, "up", "go-up", tr("Up One Level") } })
        dress(button, icon, fallback, name);

    m_path = new PathBar;
    row->addWidget(m_path, 1);
    connect(m_path, &PathBar::Chosen, this, [this](QString const& path) {
        QFileInfo const chosen(path);
        if (chosen.isFile() && m_mode != Mode::Directory) {
            Navigate(chosen.absolutePath());
            SetName(chosen.fileName());
        } else if (chosen.isDir()) {
            Navigate(path);
        } else {
            QMessageBox::warning(this, windowTitle(), tr("There is no folder \"%1\".").arg(path));
        }
    });
    row->addSpacing(4);
    m_search->setFixedWidth(130);
    m_search->setPlaceholderText(tr("Search"));
    m_search->setAccessibleName(tr("Search"));
    m_search->setClearButtonEnabled(true);
    row->addWidget(m_search);
    // Not after every letter
    auto* pause = new QTimer(this);
    pause->setSingleShot(true);
    pause->setInterval(250);
    connect(m_search, &QLineEdit::textChanged, pause, qOverload<>(&QTimer::start));
    connect(pause, &QTimer::timeout, this, [this] { Search(m_search->text().trimmed()); });
    row->addSpacing(4);

    auto* create = add("newfolder", "folder-new", tr("New Folder"));
    if (create->icon().isNull())
        create->setIcon(QIcon::fromTheme(QStringLiteral("folder")));
    connect(create, &QToolButton::clicked, this, &FileDialog::NewFolder);
    auto* views = add("views", "view-list-icons", tr("Views"));
    views->setFixedWidth(34);
    views->setPopupMode(QToolButton::InstantPopup);
    auto* menu = new QMenu(views);
    connect(menu, &QMenu::aboutToShow, this, [this, menu] {
        menu->clear();
        int view = 0;
        for (auto const& name : { tr("T&humbnails"), tr("Lar&ge Icons"), tr("&List"), tr("&Details") }) {
            auto* action = menu->addAction(name, this, [this, view] { SetView(View(view)); });
            action->setCheckable(true);
            action->setChecked(int(m_view) == view++);
        }
        menu->addSeparator();
        auto* hidden = menu->addAction(tr("Show Hidden &Files"), this, [this] { m_proxy->SetShowHidden(!m_proxy->ShowsHidden()); });
        hidden->setCheckable(true);
        hidden->setChecked(m_proxy->ShowsHidden());
    });
    views->setMenu(menu);
    return bar;
}

void FileDialog::SetDirectory(QString const& path)
{
    if (QFileInfo(path).isDir())
        m_directory = QDir(path).absolutePath();
    if (isVisible() || m_position >= 0)
        Navigate(m_directory);
}

void FileDialog::showEvent(QShowEvent* event)
{
    if (m_position < 0)
        Navigate(m_directory);
    QDialog::showEvent(event);
}

void FileDialog::Navigate(QString const& path, bool remember)
{
    QFileInfo const directory(path);
    if (!directory.isDir())
        return;
    if (!directory.isReadable() || !directory.isExecutable()) {
        QMessageBox::warning(this, windowTitle(), tr("You are not allowed to look into \"%1\".").arg(directory.fileName()));
        return;
    }
    if (m_stopSearch)
        *m_stopSearch = true;
    bool const isFirst = m_position < 0;
    // As in Explorer. The place of a library was heard already.
    if (auto const wanted = QDir(path).absolutePath(); isVisible() && (wanted != m_directory || (m_place.isEmpty() && m_isFound)) && !IsPlace(m_place.isEmpty() ? QString() : m_library && m_library->SaveFolder() == wanted ? m_place : QString()))
        Sound::Play("Navigating");
    m_directory = QDir(path).absolutePath();
    // Still in the library?
    if (m_library && std::ranges::none_of(m_library->folders, [&](auto const& folder) { return m_directory == folder || m_directory.startsWith(folder + QLatin1Char('/')); }))
        m_library.reset();
    if (!m_library || m_directory != m_library->SaveFolder())
        m_place.clear();
    auto const here = m_place.isEmpty() ? m_directory : m_place;
    {
        QSignalBlocker const blocker(m_search);
        m_search->clear();
    }
    if (remember && m_history.value(m_position) != here) {
        m_history = m_history.mid(0, m_position + 1) << here;
        m_position = m_history.size() - 1;
    }
    m_back->setEnabled(m_position > 0);
    m_forward->setEnabled(m_position + 1 < m_history.size());
    m_up->setEnabled(!directory.isRoot());
    bool const isKnown = !m_model->canFetchMore(m_model->index(m_directory));
    m_model->setRootPath(m_directory);
    m_proxy->SetDirectory(m_directory);
    SetModel(false);
    TellFrame({}, !isKnown);
    if (!m_frame) {
        m_path->SetPath(m_directory);
        m_places->Show(m_directory);
    }
    if (m_mode == Mode::Directory)
        m_name->setText(m_directory);
    else if (m_mode != Mode::Save && !m_hasTyped && remember && !isFirst)
        m_name->clear();
    Q_EMIT DirectoryChanged(m_directory);
}

void FileDialog::GoInHistory(int step)
{
    if (m_position + step < 0 || m_position + step >= m_history.size())
        return;
    m_position += step;
    GoTo(m_history[m_position], false);
}

void FileDialog::SetModel(bool found)
{
    m_isFound = found;
    if (auto* wanted = found ? static_cast<QAbstractItemModel*>(m_found) : m_model; m_proxy->sourceModel() != wanted)
        m_proxy->setSourceModel(wanted);
    auto const root = found ? QModelIndex() : m_proxy->mapFromSource(m_model->index(m_directory));
    for (auto* view : std::as_const(m_allViews))
        view->setRootIndex(root);
    if (!m_frame)
        m_table->header()->resizeSection(FileModel::Name, 200);
    m_empty->hide();
}

void FileDialog::ShowFound(QIcon const& icon, QString const& title)
{
    if (m_stopSearch)
        *m_stopSearch = true;
    m_found->clear();
    m_found->setHorizontalHeaderLabels({ tr("Name"), tr("Size"), tr("Type"), tr("Modified") });
    m_place.clear();
    if (m_path)
        m_path->SetTitle(icon, title);
    SetModel(true);
}

void FileDialog::Found(QStringList const& paths)
{
    for (auto const& path : paths) {
        if (m_found->rowCount() >= s_mostFound)
            return;
        QFileInfo const file(path);
        QList<QStandardItem*> row;
        // Libraries and drives have names of their own.
        if (IsPlace(path) || m_place == ComputerPlace) {
            for (auto const& text : { NameOfPlace(path), QString(), IsPlace(path) ? tr("Library") : tr("Local Disk"), QString() }) {
                row << new QStandardItem(text);
                row.last()->setEditable(false);
                row.last()->setData(path, s_pathRole);
            }
            row.first()->setIcon(IconOfPlace(path));
            m_found->appendRow(row);
            continue;
        }
        row << new QStandardItem(Launcher::IconForFile(file), file.fileName());
        row << new QStandardItem(file.isDir() ? QString() : tr("%1 KB").arg(QLocale().toString((file.size() + 1023) / 1024)));
        row << new QStandardItem(QMimeDatabase().mimeTypeForFile(file, QMimeDatabase::MatchExtension).comment());
        row << new QStandardItem(QLocale().toString(file.lastModified(), QLocale::ShortFormat));
        for (auto* item : row) {
            item->setEditable(false);
            item->setData(path, s_pathRole);
            item->setToolTip(path.toHtmlEscaped()); // says where it is
        }
        m_found->appendRow(row);
    }
}

void FileDialog::ShowRecent()
{
    ShowFound(QIcon::fromTheme(QStringLiteral("document-open-recent")), tr("Recent"));
    m_proxy->sort(FileModel::Modified, Qt::DescendingOrder);
    Found(RecentFiles(s_mostRecent));
}

// Everything below this directory whose name has all of the words
void FileDialog::Search(QString const& words)
{
    if (words.isEmpty()) {
        if (m_isFound)
            GoTo(m_history.value(m_position, m_directory), false);
        return;
    }
    ShowFound(QIcon::fromTheme(QStringLiteral("system-search")), tr("Search Results in %1").arg(NameOfPlace(m_directory)));
    m_stopSearch = std::make_shared<std::atomic<bool>>(false);
    TellFrame(NameOfPlace(m_directory), true);
    auto* thread = QThread::create([self = QPointer<FileDialog>(this), stop = m_stopSearch, directory = m_directory, words = words.split(QLatin1Char(' '), Qt::SkipEmptyParts), hidden = m_proxy->ShowsHidden()] {
        QStringList batch;
        int count = 0;
        auto const send = [&] {
            QMetaObject::invokeMethod(qApp, [self, stop, paths = std::exchange(batch, {})] {
                if (self && !*stop)
                    self->Found(paths);
            }, Qt::QueuedConnection);
        };
        // The nearest ones first
        QStringList directories { directory };
        while (!directories.isEmpty() && !*stop && count < s_mostFound) {
            QDirIterator it(directories.takeFirst(), QDir::AllEntries | QDir::NoDotAndDotDot | (hidden ? QDir::Hidden : QDir::Filters()));
            while (it.hasNext() && !*stop && count < s_mostFound) {
                auto const file = it.nextFileInfo();
                if (file.isDir() && !file.isSymLink())
                    directories << file.filePath();
                auto const name = file.fileName();
                if (!std::all_of(words.begin(), words.end(), [&](auto const& word) { return name.contains(word, Qt::CaseInsensitive); }))
                    continue;
                batch << file.filePath();
                if (++count % 50 == 0)
                    send();
            }
            if (!batch.isEmpty())
                send();
        }
        QMetaObject::invokeMethod(qApp, [self, stop] {
            if (self && self->m_frame && !*stop)
                self->m_frame->Loaded();
        }, Qt::QueuedConnection);
    });
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->start(QThread::LowPriority);
}

QAbstractItemView* FileDialog::CurrentView() const { return static_cast<QAbstractItemView*>(m_views->currentWidget()); }

void FileDialog::SetView(View view)
{
    auto const current = CurrentView()->currentIndex();
    m_view = view;
    m_proxy->SetThumbnails(view == View::Thumbnails);
    bool const large = view == View::Thumbnails || view == View::Icons;
    m_icons->setViewMode(large ? QListView::IconMode : QListView::ListMode);
    m_icons->setMovement(QListView::Static);
    m_icons->setFlow(large ? QListView::LeftToRight : QListView::TopToBottom);
    m_icons->setWrapping(true);
    m_icons->setWordWrap(large);
    m_icons->setSpacing(0);
    int const size = view == View::Thumbnails ? Thumbnails::Size + 4 : large ? 32 : 16;
    m_icons->setIconSize({ size, size });
    m_icons->setGridSize(large ? QSize(std::max(size + 16, 84), size + 36) : QSize(200, 17));
    m_table->setIconSize({ 16, 16 });
    m_views->setCurrentWidget(view == View::Details ? static_cast<QWidget*>(m_table) : m_icons);
    if (current.isValid())
        CurrentView()->setCurrentIndex(current);
}

QString FileDialog::PathOf(QModelIndex const& index) const { return index.siblingAtColumn(0).data(s_pathRole).toString(); }

QStringList FileDialog::Selected() const
{
    QStringList paths;
    for (auto const& index : CurrentView()->selectionModel()->selectedIndexes()) {
        if (index.column() == 0)
            paths << PathOf(index);
    }
    return paths;
}

void FileDialog::SelectionChanged()
{
    auto paths = Selected();
    if (m_frame)
        m_frame->SelectionChanged();
    paths.removeIf(IsPlace);
    if (!paths.isEmpty())
        Q_EMIT CurrentChanged(paths.first());
    if (m_mode == Mode::Directory) {
        m_name->setText(paths.isEmpty() ? m_directory : paths.first());
        return;
    }
    // A directory is only on the way.
    paths.removeIf([](auto const& path) { return QFileInfo(path).isDir(); });
    if (paths.isEmpty())
        return;
    m_hasTyped = false;
    if (m_isFound) {
        for (auto& path : paths)
            path = paths.size() == 1 ? path : QLatin1Char('"') + path + QLatin1Char('"');
        m_name->setText(paths.join(QLatin1Char(' ')));
        return;
    }
    for (auto& path : paths) {
        auto const name = QFileInfo(path).fileName();
        path = paths.size() == 1 ? name : QLatin1Char('"') + name + QLatin1Char('"');
    }
    m_name->setText(paths.join(QLatin1Char(' ')));
}

void FileDialog::Activated(QModelIndex const& index)
{
    auto const path = PathOf(index);
    if (IsPlace(path) || QFileInfo(path).isDir())
        GoTo(path);
    else
        Accept();
}

void FileDialog::ShowContextMenu(QPoint position)
{
    auto* view = CurrentView();
    auto const index = view->indexAt(position);
    QMenu menu;
    if (index.isValid()) {
        menu.setDefaultAction(menu.addAction(QFileInfo(PathOf(index)).isDir() ? tr("&Open") : tr("&Select"), this, [this, index] { Activated(index); }));
        auto const path = PathOf(index);
        bool const isPlace = IsPlace(path);
        if (auto const explorer = OwnProgram(QStringLiteral("FileManager")); !explorer.isEmpty() && !isPlace && QFileInfo(path).isDir())
            menu.addAction(tr("Open in New &Window"), this, [explorer, path] { Launcher::Run({ explorer, path }); });
        menu.addSeparator();
        for (auto* action : { menu.addAction(tr("Cu&t"), this, [this] { Copy(true); }), menu.addAction(tr("&Copy"), this, [this] { Copy(false); }) })
            action->setEnabled(!isPlace);
        if (!isPlace && QFileInfo(path).isDir() && CanPaste()) {
            menu.addAction(tr("&Paste"), this, [this, path] {
                auto const* data = QApplication::clipboard()->mimeData();
                PasteInto(path, FileClipboard::FilesOf(data), data && FileClipboard::IsCut(*data));
            });
        }
        menu.addAction(tr("Copy as P&ath"), this, [this] { QApplication::clipboard()->setText(Selected().join(QLatin1Char('\n'))); })->setEnabled(!isPlace);
        menu.addSeparator();
        menu.addAction(tr("&Delete"), this, &FileDialog::MoveToTrash)->setEnabled(!isPlace);
        menu.addAction(tr("Rena&me"), this, [view, index] { view->edit(index.siblingAtColumn(0)); })->setEnabled(!m_isFound);
        menu.addSeparator();
        menu.addAction(tr("P&roperties"), this, &FileDialog::ShowProperties)->setEnabled(!isPlace);
    } else {
        menu.addAction(tr("R&efresh"), this, &FileDialog::Refresh);
        menu.addSeparator();
        menu.addAction(tr("&Paste"), this, &FileDialog::Paste)->setEnabled(CanPaste());
        if (m_mode == Mode::OpenSeveral)
            menu.addAction(tr("Select &All"), view, &QAbstractItemView::selectAll);
        menu.addSeparator();
        menu.addAction(tr("&New Folder"), this, &FileDialog::NewFolder);
        auto* sorting = menu.addMenu(tr("S&ort By"));
        for (auto const& [name, column] : { std::pair { tr("&Name"), FileModel::Name }, { tr("&Size"), FileModel::Size }, { tr("&Type"), FileModel::Type }, { tr("&Date Modified"), FileModel::Modified } }) {
            auto* action = sorting->addAction(name, this, [this, column] { m_table->sortByColumn(column, m_proxy->sortColumn() == column && m_proxy->sortOrder() == Qt::AscendingOrder ? Qt::DescendingOrder : Qt::AscendingOrder); });
            action->setCheckable(true);
            action->setChecked(m_proxy->sortColumn() == column);
        }
        menu.addSeparator();
        auto* hidden = menu.addAction(tr("Show Hidden &Files"), this, [this] { m_proxy->SetShowHidden(!m_proxy->ShowsHidden()); });
        hidden->setCheckable(true);
        hidden->setChecked(m_proxy->ShowsHidden());
        menu.addSeparator();
        menu.addAction(tr("P&roperties"), this, &FileDialog::ShowProperties);
    }
    menu.exec(view->viewport()->mapToGlobal(position));
}

void FileDialog::Refresh()
{
    m_model->setRootPath(QString());
    GoTo(m_place.isEmpty() ? m_directory : m_place, false);
}

// Of what is selected, or else of the folder
void FileDialog::ShowProperties()
{
    auto paths = Selected();
    paths.removeIf(IsPlace);
    auto const explorer = OwnProgram(QStringLiteral("FileManager"));
    if (!explorer.isEmpty())
        Launcher::Run({ explorer, QStringLiteral("--properties"), paths.isEmpty() ? m_directory : paths.first() });
}

void FileDialog::Copy(bool isCut)
{
    auto files = Selected();
    files.removeIf(IsPlace);
    FileClipboard::Set(files, isCut);
}

bool FileDialog::CanPaste() { return !FileClipboard::FilesOf(QApplication::clipboard()->mimeData()).isEmpty(); }

void FileDialog::Paste()
{
    auto const* data = QApplication::clipboard()->mimeData();
    PasteInto(m_directory, FileClipboard::FilesOf(data), data && FileClipboard::IsCut(*data));
    if (data && FileClipboard::IsCut(*data))
        QApplication::clipboard()->clear(); // they will be gone from there
}

void FileDialog::PasteInto(QString const& directory, QStringList const& files, bool isMove)
{
    if (files.isEmpty())
        return;
    if (!TransferFiles(files, directory, isMove)) {
        QMessageBox::warning(this, windowTitle(), tr("The files could not be copied, as Explorer is not installed."));
        return;
    }
    // A folder tells of its new files by itself, unlike the list of a library.
    if (m_isFound)
        QTimer::singleShot(1500, this, &FileDialog::Refresh);
}

// Files from elsewhere, and from here into a folder
bool FileDialog::HandleDrop(QAbstractItemView& view, QEvent& event)
{
    if (event.type() != QEvent::DragEnter && event.type() != QEvent::DragMove && event.type() != QEvent::Drop)
        return false;
    auto& drop = static_cast<QDropEvent&>(event);
    auto files = FileClipboard::FilesOf(drop.mimeData());
    if (files.isEmpty())
        return false;
    auto const index = view.indexAt(drop.position().toPoint());
    auto const path = index.isValid() ? PathOf(index) : QString();
    bool const isOnFolder = !path.isEmpty() && !IsPlace(path) && QFileInfo(path).isDir() && !files.contains(path);
    auto const target = isOnFolder ? path : m_directory;
    // What is there already stays.
    files.removeIf([&](auto const& file) { return QFileInfo(file).absolutePath() == target; });
    if (files.isEmpty()) {
        event.type() == QEvent::DragEnter ? drop.acceptProposedAction() : drop.ignore();
        return true;
    }
    drop.acceptProposedAction();
    if (event.type() == QEvent::Drop)
        PasteInto(target, files, drop.dropAction() == Qt::MoveAction);
    return true;
}

void FileDialog::NewFolder()
{
    if (m_isFound)
        Navigate(m_directory, false);
    QDir const directory(m_directory);
    auto name = tr("New Folder");
    for (int i = 2; QFileInfo::exists(directory.filePath(name)); ++i)
        name = tr("New Folder (%1)").arg(i);
    if (!directory.mkdir(name)) {
        QMessageBox::warning(this, windowTitle(), tr("The folder could not be created here."));
        return;
    }
    m_newFolder = directory.filePath(name);
}

void FileDialog::MoveToTrash()
{
    auto const paths = Selected();
    if (paths.isEmpty())
        return;
    auto const question = paths.size() == 1 ? tr("Do you want to send \"%1\" to the Recycle Bin?").arg(QFileInfo(paths.first()).fileName())
                                            : tr("Do you want to send these %1 items to the Recycle Bin?").arg(paths.size());
    if (QMessageBox::question(this, tr("Confirm File Delete"), question) != QMessageBox::Yes)
        return;
    for (auto const& path : paths) {
        if (!QFile::moveToTrash(path))
            QMessageBox::warning(this, windowTitle(), tr("\"%1\" could not be deleted.").arg(QFileInfo(path).fileName()));
    }
}

void FileDialog::SetName(QString const& name)
{
    m_name->setText(name);
    m_hasTyped = false;
    // Typing replaces it, but keeps the ending.
    if (auto const base = QFileInfo(name).completeBaseName(); m_mode == Mode::Save && !base.isEmpty())
        m_name->setSelection(0, int(base.size()));
}

void FileDialog::SetFilters(QList<FileFilter> filters, int current)
{
    if (filters.isEmpty())
        filters << FileFilter { tr("All Files"), { QStringLiteral("*") } };
    m_filters = std::move(filters);
    QSignalBlocker const blocker(m_filter);
    m_filter->clear();
    for (auto const& filter : m_filters) {
        auto const patterns = filter.patterns.join(QStringLiteral("; "));
        // Some have dozens.
        bool const show = !patterns.isEmpty() && patterns.size() < 60 && !filter.name.contains(QLatin1Char('*'));
        m_filter->addItem(show ? QStringLiteral("%1 (%2)").arg(filter.name, patterns) : filter.name);
    }
    m_filter->setCurrentIndex(std::clamp(current, 0, int(m_filters.size()) - 1));
    m_proxy->SetFilter(m_filters[m_filter->currentIndex()]);
}

int FileDialog::CurrentFilter() const { return m_filter->currentIndex(); }
void FileDialog::SetFilter(int index) { m_filter->setCurrentIndex(index); }

void FileDialog::SetAcceptLabel(QString const& text)
{
    m_accept->setText(!text.isEmpty() ? text : m_mode == Mode::Save ? tr("&Save") : m_mode == Mode::Directory ? (m_frame ? tr("Select Folder") : tr("OK")) : tr("&Open"));
    m_frame ? m_frame->AcceptLabelChanged() : m_accept->setFixedWidth(std::max(75, m_accept->sizeHint().width()));
}

void FileDialog::AddExtra(QWidget* widget)
{
    m_extras->layout()->addWidget(widget);
    m_extras->show();
    if (m_frame)
        m_frame->ExtrasChanged();
}

QStringList FileDialog::Files() const
{
    if (!m_chosen.isEmpty())
        return m_chosen;
    auto const text = m_name->text().trimmed();
    if (text.isEmpty())
        return {};
    QStringList names;
    if (text.startsWith(QLatin1Char('"')) && text.endsWith(QLatin1Char('"')) && text.size() > 2) {
        // "a" "b"; where a file has such a name itself, it is not split.
        names = QFileInfo::exists(QDir(m_directory).filePath(text)) ? QStringList { text } : text.mid(1, text.size() - 2).split(QStringLiteral("\" \""));
    } else {
        names << text;
    }
    for (auto& name : names) {
        if (name == QLatin1String("~") || name.startsWith(QLatin1String("~/")))
            name.replace(0, 1, QDir::homePath());
        name = QDir::cleanPath(QDir(m_directory).absoluteFilePath(name));
    }
    return names;
}

QString FileDialog::WithSuffix(QString const& path) const
{
    if (!QFileInfo(path).suffix().isEmpty() || QFileInfo::exists(path))
        return path;
    auto suffix = m_suffix;
    if (auto const pattern = m_filters.value(m_filter->currentIndex()).patterns.value(0); suffix.isEmpty() && pattern.startsWith(QLatin1String("*.")) && !pattern.mid(2).contains(QRegularExpression(QStringLiteral("[*?\\[]"))))
        suffix = pattern.mid(2);
    while (suffix.startsWith(QLatin1Char('.')))
        suffix.remove(0, 1);
    return suffix.isEmpty() ? path : path + QLatin1Char('.') + suffix;
}

void FileDialog::Accept()
{
    auto const text = m_name->text().trimmed();
    auto files = Files();
    if (files.isEmpty()) {
        // Where the user has marked a directory, the button opens it.
        if (auto const selected = Selected(); !selected.isEmpty() && QFileInfo(selected.first()).isDir())
            Navigate(selected.first());
        return;
    }
    if (m_mode == Mode::Directory) {
        if (!QFileInfo(files.first()).isDir()) {
            QMessageBox::warning(this, windowTitle(), tr("There is no folder \"%1\".").arg(files.first()));
            return;
        }
        Finish({ files.first() });
        return;
    }
    if (files.size() == 1 && QFileInfo(files.first()).isDir()) {
        m_name->clear();
        m_hasTyped = false;
        Navigate(files.first());
        return;
    }
    // "*.txt" shows only those.
    if (text.contains(QLatin1Char('*')) && !text.contains(QLatin1Char('/')) && !QFileInfo::exists(files.first())) {
        m_proxy->SetFilter({ text, text.split(QLatin1Char(' '), Qt::SkipEmptyParts) });
        return;
    }
    if (m_mode == Mode::Save) {
        auto const path = WithSuffix(files.first());
        QFileInfo const file(path);
        if (!QFileInfo(file.absolutePath()).isDir()) {
            QMessageBox::warning(this, windowTitle(), tr("There is no folder \"%1\".").arg(file.absolutePath()));
            return;
        }
        if (file.exists() && m_confirmOverwrite
            && QMessageBox::warning(this, windowTitle(), tr("%1 already exists.\nDo you want to replace it?").arg(file.fileName()), QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
            return;
        Finish({ path });
        return;
    }
    for (auto const& path : files) {
        if (!QFileInfo::exists(path)) {
            QMessageBox::warning(this, windowTitle(), tr("%1\nFile not found.\nPlease verify the correct file name was given.").arg(QFileInfo(path).fileName()));
            return;
        }
    }
    Finish(m_mode == Mode::Open ? files.mid(0, 1) : files);
}

void FileDialog::Finish(QStringList const& files)
{
    m_chosen = files;
    accept();
}

void FileDialog::done(int result)
{
    auto state = ConfigFile::Load(StateFile()).value_or(ConfigFile {});
    if (!m_frame) {
        state.Set("Window", "Width", std::to_string(width()));
        state.Set("Window", "Height", std::to_string(height()));
        state.Set("Window", "Tree", std::to_string(m_places->width()));
        state.Set("View", "Mode", std::to_string(int(m_view)));
    }
    state.Set("View", "ShowHidden", m_proxy->ShowsHidden() ? "true" : "false");
    if (result == Accepted)
        state.Set("Window", "Directory", m_directory.toStdString());
    state.Save(StateFile());
    if (m_frame)
        m_frame->Save();
    if (m_stopSearch)
        *m_stopSearch = true;
    QDialog::done(result);
}

void FileDialog::keyPressEvent(QKeyEvent* event)
{
    if (event->key() == Qt::Key_F5) {
        // It watches the directory, but not all file systems tell.
        m_model->setRootPath(QString());
        Navigate(m_directory, false);
        return;
    }
    QDialog::keyPressEvent(event);
}

bool FileDialog::eventFilter(QObject* object, QEvent* event)
{
    if (event->type() == QEvent::DragEnter || event->type() == QEvent::DragMove || event->type() == QEvent::Drop) {
        for (auto* view : std::as_const(m_allViews)) {
            if (object == view->viewport() && HandleDrop(*view, *event))
                return true;
        }
    }
    // The side buttons of a mouse, wherever in the dialog the pointer is.
    // Pressing one twice quickly counts as two.
    if (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseButtonDblClick) {
        auto const button = static_cast<QMouseEvent*>(event)->button();
        auto const* widget = qobject_cast<QWidget*>(object);
        if ((button == Qt::BackButton || button == Qt::ForwardButton) && widget && widget->window() == this) {
            (button == Qt::BackButton ? m_back : m_forward)->click(); // nothing if there is nowhere to go
            return true;
        }
    }
    if (event->type() == QEvent::KeyPress) {
        int const key = static_cast<QKeyEvent*>(event)->key();
        if (object == m_name && key == Qt::Key_Down && !m_name->completer()->popup()->isVisible() && m_name->text().isEmpty()) {
            CurrentView()->setFocus();
            return true;
        }
        if (object == CurrentView() && CurrentView()->hasFocus()) {
            if (key == Qt::Key_Backspace) {
                m_up->click();
                return true;
            }
            if (key == Qt::Key_Delete) {
                MoveToTrash();
                return true;
            }
            auto const* pressed = static_cast<QKeyEvent*>(event);
            if (pressed->matches(QKeySequence::Copy) || pressed->matches(QKeySequence::Cut)) {
                Copy(pressed->matches(QKeySequence::Cut));
                return true;
            }
            if (pressed->matches(QKeySequence::Paste)) {
                Paste();
                return true;
            }
            if ((key == Qt::Key_Return || key == Qt::Key_Enter) && pressed->modifiers() == Qt::AltModifier) {
                ShowProperties();
                return true;
            }
            // The style may want something else for it, and the default button
            // would close the dialog.
            if ((key == Qt::Key_Return || key == Qt::Key_Enter) && CurrentView()->currentIndex().isValid() && !Selected().isEmpty()) {
                if (Selected().size() == 1)
                    Activated(CurrentView()->currentIndex());
                else
                    Accept();
                return true;
            }
        }
    }
    return QDialog::eventFilter(object, event);
}

}
