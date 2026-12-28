// SPDX-License-Identifier: BSD-2-Clause
#include "NineLibrary.h"

#include "NineSkin.h"

#include <LibVitreMedia/MediaFiles.h>
#include <LibVitreShell/Launcher.h>

#include <QAction>
#include <QCoreApplication>
#include <QFileInfo>
#include <QHeaderView>
#include <QInputDialog>
#include <QMap>
#include <QMenu>
#include <QPainter>
#include <QScrollBar>
#include <QStyledItemDelegate>
#include <QToolButton>
#include <QTreeWidget>

namespace Vitre {

// As measured
static constexpr int s_tools = 31, s_tree = 150, s_gap = 4, s_status = 17;

namespace {

// White on blue, and what is chosen in the colors of paper
class LibraryRows final : public QStyledItemDelegate {
public:
    LibraryRows(QTreeWidget& view, bool isTree)
        : QStyledItemDelegate(&view)
        , m_view(view)
        , m_isTree(isTree)
    {
    }
    QSize sizeHint(QStyleOptionViewItem const& option, QModelIndex const& index) const override { return { QStyledItemDelegate::sizeHint(option, index).width(), m_isTree ? 16 : 14 }; }
    void paint(QPainter* painter, QStyleOptionViewItem const& option, QModelIndex const& index) const override
    {
        QRect area = option.rect;
        if (m_isTree) {
            index.data(Qt::DecorationRole).value<QIcon>().paint(painter, area.x() + 3, area.y(), 16, 16);
            area.setLeft(area.left() + 21);
        }
        auto const text = index.data().toString();
        bool const isSelected = m_view.selectionModel()->isSelected(index);
        bool const isPlaying = index.siblingAtColumn(0).data(Qt::UserRole + 1).toBool();
        QColor color = isPlaying ? NineSkin::Bright : QColor(Qt::white);
        if (isSelected) {
            QRect mark = area;
            if (m_isTree)
                mark.setWidth(std::min(area.width(), option.fontMetrics.horizontalAdvance(text) + 7));
            painter->fillRect(mark, m_view.hasFocus() || m_isTree ? QColor(0xeb, 0xea, 0xdb) : NineSkin::Dark);
            if (m_view.hasFocus() || m_isTree)
                color = Qt::black;
        }
        painter->setPen(color);
        painter->setFont(option.font);
        QRect const place = area.adjusted(m_isTree ? 3 : 6, 0, -4, 0);
        painter->drawText(place, int(index.data(Qt::TextAlignmentRole).toInt() & Qt::AlignHorizontal_Mask) | int(Qt::AlignVCenter), option.fontMetrics.elidedText(text, Qt::ElideRight, place.width()));
    }

private:
    QTreeWidget& m_view;
    bool m_isTree;
};

// Its boxes to open something have a color of their own there.
class LibraryTree final : public QTreeWidget {
public:
    explicit LibraryTree(QWidget* parent)
        : QTreeWidget(parent)
    {
    }

protected:
    void drawBranches(QPainter* painter, QRect const& area, QModelIndex const& index) const override
    {
        if (!model()->hasChildren(index))
            return;
        QRect const box(area.right() - 13, area.y() + 4, 9, 9);
        painter->fillRect(box, Qt::white);
        painter->setPen(QColor(0x7b, 0x8c, 0xb0));
        painter->drawRect(box.adjusted(0, 0, -1, -1));
        painter->fillRect(box.x() + 2, box.y() + 4, 5, 1, Qt::black);
        if (!isExpanded(index))
            painter->fillRect(box.x() + 4, box.y() + 2, 1, 5, Qt::black);
    }
};

class LibraryButton final : public QToolButton {
public:
    explicit LibraryButton(QWidget* parent)
        : QToolButton(parent)
    {
        setFocusPolicy(Qt::NoFocus);
        setAttribute(Qt::WA_Hover);
    }
    QSize sizeHint() const override { return { (defaultAction()->text().isEmpty() ? 27 : 28 + fontMetrics().horizontalAdvance(defaultAction()->text().remove(QLatin1Char('&'))) + 7), 22 }; }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        if (isEnabled() && (underMouse() || isDown())) {
            painter.setPen(QColor(255, 255, 255, 90));
            painter.setBrush(QColor(255, 255, 255, isDown() ? 20 : 50));
            painter.drawRect(rect().adjusted(0, 0, -1, -1));
        }
        icon().paint(&painter, 6, 3, 16, 16, Qt::AlignCenter, isEnabled() ? QIcon::Normal : QIcon::Disabled);
        painter.setPen(isEnabled() ? Qt::white : QColor(0x9a, 0xa4, 0xd3));
        painter.drawText(rect().adjusted(26, 0, 0, 0), int(Qt::AlignVCenter) | int(Qt::TextShowMnemonic), defaultAction()->text());
    }
};

}

static QString Short(int seconds)
{
    auto const text = MediaFiles::FormatTime(qint64(seconds) * 1000);
    return text.startsWith(QLatin1Char('0')) ? text.mid(1) : text;
}

NineLibrary::NineLibrary(Commands commands)
    : m_commands(std::move(commands))
    , m_tools(new QWidget(this))
    , m_places(new LibraryTree(this))
    , m_files(new QTreeWidget(this))
{
    auto const add = [&](QString const& text, int icon, int x, auto callback) {
        auto* action = new QAction(NineSkin::Tool(icon), text, this);
        connect(action, &QAction::triggered, this, callback);
        auto* button = new LibraryButton(m_tools);
        button->setDefaultAction(action);
        button->setGeometry(QRect({ x + 1, 2 }, button->sizeHint()));
        return action;
    };
    auto* playlists = add(tr("Pl&aylists"), 0, 0, [] { });
    auto* menu = new QMenu(this);
    menu->addAction(tr("&Open..."), this, [this] { m_commands.openFiles(); });
    menu->addAction(tr("&Save Now Playing List As..."), this, [this] { m_commands.savePlaylist(); });
    connect(playlists, &QAction::triggered, this, [this, menu] { menu->popup(m_tools->mapToGlobal(QPoint(1, 25))); });
    m_queue = add(tr("&Queue-It-Up"), 25, 68, [this] { m_commands.queue(Chosen()); });
    add(tr("&Search"), 2, 167, [this] { Search(); });
    add(tr("A&dd"), 4, 231, [this] { m_commands.openFiles(); });
    m_remove = add({}, 5, 282, [this] { Remove(); });
    m_remove->setToolTip(tr("Remove from the list"));
    m_up = add({}, 6, 308, [this] { Move(-1); });
    m_up->setToolTip(tr("Move up"));
    m_down = add({}, 7, 335, [this] { Move(1); });
    m_down->setToolTip(tr("Move down"));
    m_info = add(tr("View Album &Info"), 3, 371, [this] {
        if (auto const files = Chosen(); !files.isEmpty())
            Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/FileManager"), QStringLiteral("--properties"), files.first() }); });

    for (auto* view : { m_places, m_files }) {
        view->setFrameShape(QFrame::NoFrame);
        view->setUniformRowHeights(true);
        auto colors = view->palette();
        colors.setColor(QPalette::Base, NineSkin::Panel);
        colors.setColor(QPalette::Text, Qt::white);
        view->setPalette(colors);
        view->setItemDelegate(new LibraryRows(*view, view == m_places));
        view->header()->setFixedHeight(19);
        view->header()->setHighlightSections(false);
    }
    m_places->setIndentation(20);
    m_places->setAccessibleName(tr("Places"));
    m_files->setRootIsDecorated(false);
    m_files->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_files->setAccessibleName(tr("Files"));
    m_files->setHeaderLabels({ tr("Title"), tr("Artist"), tr("Album"), tr("Genre"), tr("Length") });
    for (int i = 0; int const width : { 137, 200, 72, 70, 60 })
        m_files->header()->resizeSection(i++, width);
    m_files->header()->setStretchLastSection(false);
    m_files->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_places, &QTreeWidget::currentItemChanged, this, &NineLibrary::FillFiles);
    connect(m_files, &QTreeWidget::itemSelectionChanged, this, &NineLibrary::UpdateActions);
    connect(m_files, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem* item) {
        QStringList files;
        for (int i = 0; i < m_files->topLevelItemCount(); ++i)
            files << m_files->topLevelItem(i)->data(0, Qt::UserRole).toString();
        Q_EMIT Wanted(files, m_files->indexOfTopLevelItem(item));
    });
    connect(m_files, &QTreeWidget::customContextMenuRequested, this, [this](QPoint at) {
        if (Chosen().isEmpty())
            return;
        auto* context = new QMenu(this);
        context->setAttribute(Qt::WA_DeleteOnClose);
        context->setDefaultAction(context->addAction(tr("&Play"), this, [this] { Q_EMIT Wanted(Chosen(), 0); }));
        context->addAction(tr("Add to Now &Playing List"), this, [this] { m_commands.queue(Chosen()); });
        context->addSeparator();
        context->addAction(tr("P&roperties"), m_info, &QAction::trigger);
        context->popup(m_files->viewport()->mapToGlobal(at));
    });
    connect(&m_finder, &MusicFinder::Found, this, &NineLibrary::FillPlaces);
    FillPlaces();
    UpdateActions();
}

void NineLibrary::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);
    if (!std::exchange(m_isKnown, true))
        m_finder.Start();
}

void NineLibrary::FillPlaces()
{
    // What was open and chosen stays so.
    QStringList open;
    QString chosen = QStringLiteral("1");
    auto const nameOf = [](QTreeWidgetItem const* item) {
        QStringList names;
        for (; item; item = item->parent())
            names.prepend(item->data(0, Qt::UserRole).toString() + QLatin1Char('\t') + item->data(0, Qt::UserRole + 2).toString());
        return names.join(QLatin1Char('\n'));
    };
    auto const each = [this](auto const& self, QTreeWidgetItem* item, auto const& act) -> void {
        act(item);
        for (int i = 0; i < item->childCount(); ++i)
            self(self, item->child(i), act);
    };
    auto const all = [&](auto const& act) {
        for (int i = 0; i < m_places->topLevelItemCount(); ++i)
            each(each, m_places->topLevelItem(i), act);
    };
    all([&](QTreeWidgetItem* item) {
        if (item->isExpanded())
            open << nameOf(item);
    });
    if (m_places->currentItem())
        chosen = nameOf(m_places->currentItem());
    QSignalBlocker const blocker(m_places);
    m_places->clear();
    auto const add = [this](QTreeWidgetItem* parent, QString const& text, QIcon const& icon, Place place, QString const& only = {}) {
        auto* item = parent ? new QTreeWidgetItem(parent) : new QTreeWidgetItem(m_places);
        item->setText(0, text);
        item->setIcon(0, icon);
        item->setData(0, Qt::UserRole, int(place));
        item->setData(0, Qt::UserRole + 2, only);
        return item;
    };
    QPixmap play(16, 16);
    play.fill(Qt::transparent);
    {
        QPainter painter(&play);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(0x3f, 0xc0, 0x20));
        painter.drawPolygon(QPolygonF { { 3, 3 }, { 13, 8 }, { 3, 13 } });
    }
    add(nullptr, tr("Now Playing"), play, Place::Now);
    auto* music = add(nullptr, tr("All Music"), NineSkin::Small(3), Place::Music);
    for (auto const& [title, place, value] : { std::tuple { tr("Artist"), Place::Artist, &Tags::artist }, { tr("Album"), Place::Album, &Tags::album }, { tr("Genre"), Place::Genre, &Tags::genre } }) {
        QMap<QString, bool> names;
        for (auto const& track : std::as_const(m_finder.music)) {
            if (!MediaFiles::IsPlaylist(track.path) && !(track.tags.*value).isEmpty())
                names.insert(track.tags.*value, true);
        }
        auto* group = add(music, title, NineSkin::Small(place == Place::Album ? 6 : 4), Place::Music);
        for (auto const& name : names.keys())
            add(group, name, NineSkin::Small(place == Place::Album ? 6 : 4), place, name);
    }
    add(nullptr, tr("All Video"), NineSkin::Small(8), Place::Video);
    auto* lists = add(nullptr, tr("My Playlists"), NineSkin::Small(0), Place::Now);
    lists->setData(0, Qt::UserRole, -1);
    for (auto const& track : std::as_const(m_finder.music)) {
        if (MediaFiles::IsPlaylist(track.path))
            add(lists, track.tags.title, NineSkin::Small(0), Place::Playlist, track.path);
    }
    m_places->setCurrentItem(music);
    all([&](QTreeWidgetItem* item) {
        auto const name = nameOf(item);
        if (open.contains(name))
            item->setExpanded(true);
        if (name == chosen)
            m_places->setCurrentItem(item);
    });
    FillFiles();
}

void NineLibrary::Show(QString const& place)
{
    for (int i = 0; i < m_places->topLevelItemCount(); ++i) {
        if (m_places->topLevelItem(i)->text(0) == place)
            m_places->setCurrentItem(m_places->topLevelItem(i));
    }
}

void NineLibrary::NowChanged()
{
    auto const* item = m_places->currentItem();
    if (item && item->data(0, Qt::UserRole).toInt() == int(Place::Now))
        FillFiles();
}

void NineLibrary::Search()
{
    bool isWanted = false;
    auto const words = QInputDialog::getText(this, tr("Search Media Library"), tr("Search &for:"), QLineEdit::Normal, m_words, &isWanted);
    if (!isWanted)
        return;
    m_words = words.simplified();
    FillFiles();
}

void NineLibrary::FillFiles()
{
    m_files->clear();
    auto* item = m_places->currentItem();
    if (!item)
        return;
    m_places->setHeaderLabel(item->text(0));
    int const kind = item->data(0, Qt::UserRole).toInt();
    auto const only = item->data(0, Qt::UserRole + 2).toString();
    auto const words = m_words.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    int seconds = 0;
    qint64 bytes = 0;
    auto const add = [&](MusicTrack const& track, bool isPlaying = false) {
        auto const& tags = track.tags;
        auto const all = QStringList { tags.title, tags.artist, tags.album, tags.genre }.join(QLatin1Char(' '));
        if (!std::ranges::all_of(words, [&](auto const& word) { return all.contains(word, Qt::CaseInsensitive); }))
            return;
        auto* row = new QTreeWidgetItem(m_files, { tags.title.isEmpty() ? QFileInfo(track.path).completeBaseName() : tags.title, tags.artist, tags.album, tags.genre, tags.seconds > 0 ? Short(tags.seconds) : QString() });
        row->setTextAlignment(4, Qt::AlignRight | Qt::AlignVCenter);
        row->setData(0, Qt::UserRole, track.path);
        row->setData(0, Qt::UserRole + 1, isPlaying);
        seconds += tags.seconds;
        bytes += QFileInfo(track.path).size();
    };
    auto const files = [&](QStringList const& paths, int current) {
        for (int i = 0; i < paths.size(); ++i)
            add({ paths[i], paths.size() < 1000 ? ReadTags(paths[i]) : Tags {} }, i == current);
    };
    if (kind == int(Place::Now)) {
        files(m_commands.nowPlaying(), m_commands.current());
    } else if (kind == int(Place::Playlist)) {
        files(MediaFiles::ReadPlaylist(only), -1);
    } else if (kind >= 0) {
        for (auto const& track : std::as_const(kind == int(Place::Video) ? m_finder.videos : m_finder.music)) {
            if (MediaFiles::IsPlaylist(track.path) || (kind == int(Place::Artist) && track.tags.artist != only) || (kind == int(Place::Album) && track.tags.album != only) || (kind == int(Place::Genre) && track.tags.genre != only))
                continue;
            add(track);
        }
    }
    m_count = m_files->topLevelItemCount() == 1 ? tr("1 Item") : tr("%1 Items").arg(m_files->topLevelItemCount());
    if (!m_words.isEmpty())
        m_count += tr(" with \"%1\"").arg(m_words);
    m_total = tr("Total Time: %1 / %2MB").arg(Short(seconds)).arg(double(bytes) / 1048576, 0, 'f', 2);
    UpdateActions();
    update();
}

QStringList NineLibrary::Chosen() const
{
    QStringList files;
    for (auto const* item : m_files->selectedItems())
        files << item->data(0, Qt::UserRole).toString();
    return files;
}

void NineLibrary::UpdateActions()
{
    bool const hasFiles = !m_files->selectedItems().isEmpty();
    m_queue->setEnabled(hasFiles);
    m_info->setEnabled(hasFiles);
    m_remove->setEnabled(hasFiles && IsNow());
    m_up->setEnabled(hasFiles && IsNow());
    m_down->setEnabled(hasFiles && IsNow());
}

bool NineLibrary::IsNow() const { return m_places->currentItem() && m_places->currentItem()->data(0, Qt::UserRole).toInt() == int(Place::Now) && m_words.isEmpty(); }

void NineLibrary::Remove()
{
    auto files = m_commands.nowPlaying();
    int current = m_commands.current();
    for (int i = m_files->topLevelItemCount() - 1; i >= 0; --i) {
        if (!m_files->topLevelItem(i)->isSelected() || i == current)
            continue; // what is played stays
        files.removeAt(i);
        current -= i < current;
    }
    m_commands.arrange(files, current);
}

void NineLibrary::Move(int by)
{
    auto files = m_commands.nowPlaying();
    int const from = m_files->indexOfTopLevelItem(m_files->selectedItems().value(0)), to = from + by;
    if (from < 0 || to < 0 || to >= files.size())
        return;
    int const current = m_commands.current();
    files.swapItemsAt(from, to);
    m_commands.arrange(files, current == from ? to : current == to ? from : current);
    if (auto* item = m_files->topLevelItem(to))
        m_files->setCurrentItem(item);
}

void NineLibrary::resizeEvent(QResizeEvent*)
{
    m_tools->setGeometry(0, 0, width(), 28);
    int const under = height() - s_tools;
    m_places->setGeometry(0, s_tools, s_tree, under);
    m_places->header()->resizeSection(0, s_tree);
    m_files->setGeometry(s_tree + s_gap, s_tools, width() - s_tree - s_gap, under - s_status);
}

void NineLibrary::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.fillRect(0, 0, width(), 29, NineSkin::Header);
    painter.fillRect(0, 29, width(), 2, NineSkin::Stripe);
    for (int const x : { 165, 369 }) {
        painter.fillRect(x, 5, 1, 17, NineSkin::Panel);
        painter.fillRect(x + 1, 5, 1, 17, NineSkin::Stripe);
    }
    painter.fillRect(s_tree, s_tools, s_gap, height() - s_tools, QColor(0xec, 0xe9, 0xd8));
    QRect const status(s_tree + s_gap, height() - s_status, width() - s_tree - s_gap, s_status);
    painter.fillRect(status, NineSkin::Dark);
    painter.setPen(Qt::white);
    painter.drawText(status.adjusted(3, 0, 0, 0), Qt::AlignVCenter | Qt::AlignLeft, m_count);
    painter.drawText(status.adjusted(0, 0, -3, 0), Qt::AlignVCenter | Qt::AlignRight, m_total);
}

}
