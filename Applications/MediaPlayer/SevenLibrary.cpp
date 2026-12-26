// SPDX-License-Identifier: BSD-2-Clause
#include "SevenLibrary.h"

#include "MusicView.h"

#include <LibVitreMedia/MediaFiles.h>
#include <LibVitreShell/Launcher.h>

#include <LibVitreShell/Banner.h>

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QStandardPaths>
#include <QTreeWidget>

#include <algorithm>

namespace Vitre {

// All places are measured in the real one.
static constexpr int s_navigation = 36;
static constexpr int s_top = 68; // with the commands
static constexpr int s_tree = 153;
static constexpr int s_paneWidth = 260;
static constexpr int s_paneTop = 144; // where the list begins in it
static constexpr int s_most = 20000;
static constexpr QColor s_ink { 0, 32, 92 };

namespace {

// The tree at the left, in which only the name and its icon are marked
class PlacesTree final : public QTreeWidget {
public:
    explicit PlacesTree(QWidget* parent)
        : QTreeWidget(parent)
    {
        setMouseTracking(true);
        viewport()->setAttribute(Qt::WA_Hover);
    }

protected:
    void drawRow(QPainter* painter, QStyleOptionViewItem const& option, QModelIndex const& index) const override
    {
        bool const isChild = index.parent().isValid();
        int const left = isChild ? 33 : 14;
        auto const text = index.data().toString();
        bool const isEnabled = index.data(Qt::UserRole).isValid();
        QRect const mark(left - 3, option.rect.y(), 27 + option.fontMetrics.horizontalAdvance(text), option.rect.height());
        bool const isSelected = selectionModel()->isSelected(index);
        bool const isHot = isEnabled && option.rect.contains(viewport()->mapFromGlobal(QCursor::pos())) && underMouse();
        if (isSelected || isHot) {
            bool const isActive = !isSelected || hasFocus();
            painter->save();
            painter->setRenderHint(QPainter::Antialiasing);
            QLinearGradient light(mark.topLeft(), mark.bottomLeft());
            light.setColorAt(0, isActive ? QColor(222, 237, 253, isSelected ? 220 : 120) : QColor(248, 248, 249, 220));
            light.setColorAt(1, isActive ? QColor(188, 214, 247, isSelected ? 220 : 120) : QColor(229, 229, 231, 220));
            painter->setBrush(light);
            painter->setPen(isActive ? QColor(125, 162, 206, isSelected ? 255 : 150) : QColor(200, 204, 210));
            painter->drawRoundedRect(QRectF(mark).adjusted(0.5, 0.5, -0.5, -0.5), 2, 2);
            painter->restore();
        }
        // A black triangle before what is open
        if (model()->hasChildren(index)) {
            for (int row = 0; row < 6; ++row)
                painter->fillRect(6 - row, option.rect.y() + 7 + row, row + 1, 1, QColor(50, 50, 50));
        }
        index.data(Qt::DecorationRole).value<QIcon>().paint(painter, left, option.rect.y() + 2, 16, 16);
        painter->setPen(isEnabled ? QColor(Qt::black) : QColor(80, 100, 130));
        painter->drawText(QRect(left + 20, option.rect.y(), option.rect.width(), option.rect.height() - 1), Qt::AlignLeft | Qt::AlignVCenter, text);
    }
};

}

SevenLibrary::SevenLibrary(QWidget& playlist, Commands commands)
    : m_commands(std::move(commands))
    , m_playlist(playlist)
    , m_search(new QLineEdit(this))
    , m_places(new PlacesTree(this))
    , m_files(new QTreeWidget(this))
    , m_tracks(new MusicView(m_covers, this))
    , m_pane(new QWidget(this))
    , m_paneText(new QLabel(m_pane))
    , m_empty(new QLabel(this))
{
    setMouseTracking(true);
    m_search->setPlaceholderText(tr("Search"));
    m_search->setClearButtonEnabled(true);
    m_search->addAction(QIcon::fromTheme(QStringLiteral("system-search")), QLineEdit::TrailingPosition);
    // What is painted behind the lists shines through.
    auto clear = palette();
    clear.setColor(QPalette::Base, Qt::transparent);
    clear.setColor(QPalette::Window, Qt::transparent);
    for (auto* list : { m_places, m_files }) {
        list->setFrameShape(QFrame::NoFrame);
        list->setPalette(clear);
        list->viewport()->setAutoFillBackground(false);
        list->setProperty("vitreExplorer", true);
        list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    }
    m_places->setHeaderHidden(true);
    m_places->setIndentation(18);
    m_places->setRootIsDecorated(false);
    m_places->setIconSize({ 16, 16 });
    m_places->setAccessibleName(tr("Library"));
    auto const add = [](auto* parent, QString const& name, char const* icon, char const* fallback, Place place) {
        auto* item = new QTreeWidgetItem(parent, { name });
        item->setIcon(0, QIcon::fromTheme(QStringLiteral("player-") + QLatin1String(icon), QIcon::fromTheme(QLatin1String(fallback))));
        item->setData(0, Qt::UserRole, int(place));
        item->setSizeHint(0, { 60, 20 });
        return item;
    };
    auto* top = add(m_places, tr("Library"), "library", "folder-music", Place::Music);
    top->setData(0, Qt::UserRole, {});
    top->setFlags(Qt::ItemIsEnabled);
    add(m_places, tr("Playlists"), "playlists", "audio-x-generic", Place::Playlists);
    auto* music = add(m_places, tr("Music"), "music", "audio-x-generic", Place::Music);
    add(music, tr("Artist"), "artist", "system-users", Place::Artists);
    add(music, tr("Album"), "album", "media-optical", Place::Albums);
    add(music, tr("Genre"), "genre", "folder-music", Place::Genres);
    music->setExpanded(true);
    add(m_places, tr("Videos"), "videos", "video-x-generic", Place::Videos);
    auto* pictures = add(m_places, tr("Pictures"), "pictures", "image-x-generic", Place::Videos);
    pictures->setData(0, Qt::UserRole, -1);
    m_places->setCurrentItem(music);
    connect(m_places, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* item) {
        auto const place = item->data(0, Qt::UserRole);
        if (!place.isValid())
            return;
        // Pictures have a program of their own.
        if (place.toInt() < 0)
            Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/ImageViewer") });
        else
            Go({ Place(place.toInt()), {} });
    });

    m_files->setRootIsDecorated(false);
    m_files->setUniformRowHeights(true);
    m_files->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_files->setAccessibleName(tr("Files"));
    connect(m_files, &QTreeWidget::itemActivated, this, &SevenLibrary::Activate);
    connect(m_tracks, &MusicView::Wanted, this, &SevenLibrary::Wanted);
    connect(m_tracks, &MusicView::Chosen, this, [this](QString const& name) { Go({ m_view.place, name }); });
    m_pane->installEventFilter(this);
    connect(&m_covers, &Covers::Ready, m_pane, qOverload<>(&QWidget::update));
    connect(m_search, &QLineEdit::textChanged, this, &SevenLibrary::Fill);
    m_empty->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
    m_empty->setWordWrap(true);
    m_empty->setAttribute(Qt::WA_TransparentForMouseEvents);

    m_playlist.setParent(m_pane);
    m_paneText->setWordWrap(true);
    m_paneText->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    m_paneText->setTextFormat(Qt::PlainText);
    m_pane->hide();

    m_timer.setInterval(0);
    connect(&m_timer, &QTimer::timeout, this, &SevenLibrary::LookFurther);
    Arrange();
}

QString SevenLibrary::NameOf(Place place) const
{
    switch (place) {
    case Place::Playlists:
        return tr("Playlists");
    case Place::Music:
        return tr("All music");
    case Place::Artists:
        return tr("Artist");
    case Place::Albums:
        return tr("Album");
    case Place::Genres:
        return tr("Genre");
    case Place::Videos:
        return tr("Videos");
    }
    return {};
}

// Where the mouse can click above the lists
void SevenLibrary::Arrange()
{
    m_hots.clear();
    m_hots << Hot { { 9, 5, 27, 27 }, {}, [this] { Travel(true); } } << Hot { { 36, 5, 27, 27 }, {}, [this] { Travel(false); } };
    int x = 85;
    auto const crumb = [&](QString const& text, View view) {
        int const width = fontMetrics().horizontalAdvance(text);
        m_hots << Hot { { x, 7, width + 8, 21 }, text, [this, view] { Go(view); } };
        x += width + 21;
    };
    bool const isMusic = m_view.place != Place::Videos && m_view.place != Place::Playlists;
    crumb(tr("Library"), {});
    if (isMusic)
        crumb(tr("Music"), {});
    crumb(NameOf(m_view.place), { m_view.place, {} });
    if (!m_view.only.isEmpty())
        crumb(fontMetrics().elidedText(m_view.only, Qt::ElideRight, 200), m_view);
    for (int i = 0; auto const& name : { tr("Play"), tr("Burn"), tr("Sync") }) {
        m_hots << Hot { { width() - 258 + i * 84, 8, 80, 28 }, name, [this, i] { ShowPane(i == m_shownPane ? -1 : i); } };
        ++i;
    }
    x = 5;
    auto const command = [&](QString const& text, QList<std::pair<QString, std::function<void()>>> const& entries, QMenu* own = nullptr) {
        int const width = fontMetrics().horizontalAdvance(text) + 28;
        QRect const area(x, 39, width, 24);
        m_hots << Hot { area, text, [this, entries, own, area] {
                           auto const at = mapToGlobal(area.bottomLeft() + QPoint(0, 1));
                           if (own) {
                               own->exec(at);
                               return;
                           }
                           QMenu menu(this);
                           for (auto const& [name, act] : entries)
                               menu.addAction(name, this, act);
                           menu.exec(at);
                       }, true };
        x += width + 8;
    };
    command(tr("Organize"), {}, m_commands.organize);
    command(tr("Stream"), { { tr("&Open a file or an address..."), m_commands.openFile } });
    command(tr("Create playlist"), { { tr("&Save what is played as a playlist..."), m_commands.savePlaylist }, { tr("&Clear the list"), m_commands.clearPlaylist } });
}

void SevenLibrary::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    // Light that falls in from the upper left
    QLinearGradient back(0, s_top, 0, height());
    back.setColorAt(0, QColor(238, 243, 251));
    back.setColorAt(0.45, QColor(215, 228, 240));
    back.setColorAt(0.75, QColor(212, 227, 238));
    back.setColorAt(1, QColor(230, 237, 247));
    painter.fillRect(0, s_top, width(), height() - s_top, back);
    painter.setClipRect(0, s_top, width(), height() - s_top);
    painter.setRenderHint(QPainter::Antialiasing);
    for (auto const& [at, wide, strength] : { std::tuple { 0.12, 150.0, 60 }, { 0.42, 190.0, 95 }, { 0.62, 60.0, 50 } }) {
        painter.save();
        painter.translate(width() * at, s_top);
        painter.shear(0.75, 0);
        QLinearGradient beam(0, 0, wide, 0);
        beam.setColorAt(0, QColor(255, 255, 255, 0));
        beam.setColorAt(0.6, QColor(255, 255, 255, strength));
        beam.setColorAt(1, QColor(255, 255, 255, 0));
        painter.fillRect(QRectF(0, 0, wide, height()), beam);
        painter.restore();
    }
    painter.setRenderHint(QPainter::Antialiasing, false);
    painter.setClipping(false);
    QLinearGradient upper(0, 0, 0, s_navigation);
    upper.setColorAt(0, QColor(222, 232, 245));
    upper.setColorAt(1, QColor(232, 239, 249));
    painter.fillRect(0, 0, width(), s_navigation, upper);
    painter.fillRect(0, s_navigation - 1, width(), 1, QColor(182, 196, 214));
    QLinearGradient bar(0, s_navigation, 0, s_top);
    bar.setColorAt(0, QColor(252, 254, 255));
    bar.setColorAt(0.5, QColor(234, 241, 250));
    bar.setColorAt(1, QColor(219, 230, 244));
    painter.fillRect(0, s_navigation, width(), s_top - s_navigation, bar);
    painter.fillRect(0, s_top - 1, width(), 1, QColor(160, 175, 195));

    for (int i = 0; i < m_hots.size(); ++i) {
        auto const& hot = m_hots[i];
        bool const isHot = i == m_hot;
        if (i < 2) {
            // Back and forward
            bool const isUseful = i == 0 ? !m_back.isEmpty() : !m_forward.isEmpty();
            if (auto const below = ImportedBitmap("PlayerWaysBelow"); !below.isNull()) {
                if (i == 0)
                    painter.drawPixmap(8, 4, below);
                auto const both = ImportedBitmap(!isUseful ? "PlayerWaysOff" : isHot && m_isPressed ? "PlayerWaysPressed" : isHot ? "PlayerWaysHot" : "PlayerWays");
                painter.drawPixmap(QPoint(9 + 27 * i, 5), both, QRect(27 * i, 0, 27, 27));
                continue;
            }
            painter.setRenderHint(QPainter::Antialiasing);
            QLinearGradient light(hot.area.topLeft(), hot.area.bottomLeft());
            light.setColorAt(0, isUseful ? QColor(170, 200, 238) : QColor(236, 240, 245));
            light.setColorAt(0.5, isUseful ? isHot ? QColor(80, 146, 224) : QColor(66, 122, 200) : QColor(214, 221, 230));
            light.setColorAt(1, isUseful ? QColor(120, 190, 245) : QColor(232, 237, 243));
            painter.setBrush(light);
            painter.setPen(isUseful ? QColor(40, 70, 120) : QColor(120, 130, 142));
            painter.drawEllipse(QRectF(hot.area).adjusted(1, 1, -1, -1));
            painter.setPen(QPen(QColor(255, 255, 255, isUseful ? 255 : 150), 2.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            auto const middle = QRectF(hot.area).center();
            double const way = i == 0 ? -1 : 1;
            painter.drawLine(middle - QPointF(5, 0), middle + QPointF(5, 0));
            painter.drawPolyline(QPolygonF({ middle + QPointF(way, -4), middle + QPointF(way * 5, 0), middle + QPointF(way, 4) }));
            painter.setRenderHint(QPainter::Antialiasing, false);
            continue;
        }
        bool const isTab = hot.area.y() == 8 && hot.area.height() == 28;
        if (isTab) {
            int const number = int(i - (m_hots.size() - 6));
            bool const isOpen = number == m_shownPane;
            QLinearGradient light(hot.area.topLeft(), hot.area.bottomLeft());
            light.setColorAt(0, isOpen ? QColor(255, 255, 255) : isHot ? QColor(235, 243, 253) : QColor(214, 224, 236));
            light.setColorAt(1, isOpen ? QColor(252, 254, 255) : QColor(233, 240, 249));
            painter.fillRect(hot.area, light);
            painter.fillRect(hot.area.x(), hot.area.y(), hot.area.width(), 1, QColor(164, 178, 198));
            painter.fillRect(hot.area.x(), hot.area.y(), 1, hot.area.height(), QColor(164, 178, 198));
            painter.fillRect(hot.area.right(), hot.area.y(), 1, hot.area.height(), QColor(164, 178, 198));
            painter.fillRect(hot.area.x() + 1, hot.area.y() + 1, hot.area.width() - 2, 1, QColor(255, 255, 255, 180));
            painter.setPen(s_ink);
            painter.drawText(hot.area, Qt::AlignCenter, hot.text);
            continue;
        }
        if (hot.isMenu) {
            if (isHot) {
                painter.setPen(QColor(174, 200, 230));
                painter.setBrush(QColor(255, 255, 255, 140));
                painter.drawRoundedRect(hot.area.adjusted(0, 0, -1, -1), 2, 2);
            }
            painter.setPen(QColor(30, 57, 91));
            painter.drawText(hot.area.adjusted(4, 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter, hot.text);
            for (int row = 0; row < 4; ++row)
                painter.fillRect(hot.area.right() - 12 + row, hot.area.center().y() + row - 1, 7 - 2 * row, 1, QColor(30, 57, 91));
            continue;
        }
        // Places, with an arrow before each
        for (int column = 0; column < 4; ++column)
            painter.fillRect(hot.area.x() - 7 + column, hot.area.center().y() - 3 + column, 1, 7 - 2 * column, s_ink);
        auto used = font();
        used.setUnderline(isHot);
        painter.setFont(used);
        painter.setPen(s_ink);
        painter.drawText(hot.area.adjusted(4, 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter, hot.text);
        painter.setFont(font());
    }
    if (m_shownPane >= 0) {
        painter.fillRect(width() - s_paneWidth, s_top, s_paneWidth, height() - s_top, QColor(250, 252, 255, 220));
        painter.fillRect(width() - s_paneWidth, s_top, 1, height() - s_top, QColor(182, 196, 214));
    }
}

void SevenLibrary::resizeEvent(QResizeEvent*)
{
    Arrange();
    int const pane = m_shownPane >= 0 ? s_paneWidth : 0;
    m_search->setGeometry(width() - 268 - (pane ? pane - 20 : 0), 41, 240, 22);
    m_places->setGeometry(9, s_top + 18, s_tree - 9, height() - s_top - 22);
    m_files->setGeometry(s_tree, s_top, width() - s_tree - pane, height() - s_top - 4);
    m_tracks->setGeometry(m_files->geometry());
    m_empty->setGeometry(s_tree + 40, s_top + 92, std::max(100, width() - s_tree - pane - 80), 60);
    m_pane->setGeometry(width() - s_paneWidth + 1, s_top, s_paneWidth - 1, height() - s_top);
    m_paneText->setGeometry(12, 10, s_paneWidth - 24, 90);
    m_playlist.setGeometry(4, s_paneTop, s_paneWidth - 9, std::max(20, m_pane->height() - s_paneTop - 4));
}

void SevenLibrary::mouseMoveEvent(QMouseEvent* event)
{
    int hot = -1;
    for (int i = 0; i < m_hots.size(); ++i) {
        if (m_hots[i].area.contains(event->position().toPoint()))
            hot = i;
    }
    if (hot != m_hot) {
        m_hot = hot;
        update(0, 0, width(), s_top);
    }
}

void SevenLibrary::leaveEvent(QEvent*)
{
    m_hot = -1;
    update(0, 0, width(), s_top);
}

void SevenLibrary::mousePressEvent(QMouseEvent* event)
{
    mouseMoveEvent(event);
    if (event->button() != Qt::LeftButton || m_hot < 0)
        return;
    m_isPressed = true;
    update(0, 0, width(), s_top);
    auto const act = m_hots[m_hot].act;
    act();
}

void SevenLibrary::mouseReleaseEvent(QMouseEvent* event)
{
    m_isPressed = false;
    update(0, 0, width(), s_top);
    QWidget::mouseReleaseEvent(event);
}

void SevenLibrary::ShowPane(int pane)
{
    m_shownPane = pane;
    m_pane->setVisible(pane >= 0);
    m_playlist.setVisible(pane == 0);
    if (pane == 1)
        m_paneText->setText(tr("This player can't burn discs. A program such as K3b or Brasero does that."));
    else if (pane == 2)
        m_paneText->setText(tr("This player can't copy files to a device. A phone or a player appears in Computer when you connect it."));
    else
        SetPlaying(Played(m_played));
    resizeEvent(nullptr);
    update();
}

void SevenLibrary::SetPlaying(Played const& played)
{
    m_played = played;
    m_tracks->SetPlaying(played.path);
    m_paneText->setText(m_shownPane == 0 && played.path.isEmpty() ? tr("Double-click something in your library to play it.") : m_shownPane == 0 ? QString() : m_paneText->text());
    m_pane->update();
}

// What is played, above the list
void SevenLibrary::PaintPane(QPainter& painter)
{
    painter.fillRect(m_pane->rect(), QColor(247, 250, 254));
    painter.fillRect(0, 0, 1, m_pane->height(), QColor(190, 206, 226));
    if (m_shownPane != 0)
        return;
    auto const line = [&](int left, int y, QString const& text, QColor const& color, bool isItalic = false) {
        auto used = font();
        used.setItalic(isItalic);
        painter.setFont(used);
        painter.setPen(color);
        int const width = m_pane->width() - left - 8;
        painter.drawText(QRect(left, y - 9, width, 18), Qt::AlignLeft | Qt::AlignVCenter, painter.fontMetrics().elidedText(text, Qt::ElideRight, width));
    };
    if (!m_played.path.isEmpty()) {
        MusicView::DrawCover(painter, { 11, 18, 68, 68 }, m_covers.Of(m_played.path));
        line(91, 25, m_played.title, QColor(43, 112, 222));
        line(91, 45, m_played.album, QColor(70, 78, 92));
        line(91, 65, m_played.artist, QColor(70, 78, 92), true);
    }
    QLinearGradient light(0, 0, m_pane->width(), 0);
    light.setColorAt(0, QColor(190, 206, 226, 0));
    light.setColorAt(0.5, QColor(190, 206, 226));
    light.setColorAt(1, QColor(190, 206, 226, 0));
    painter.fillRect(8, 114, m_pane->width() - 16, 1, light);
    auto used = font();
    used.setItalic(true);
    painter.setFont(used);
    painter.setPen(QColor(30, 40, 60));
    painter.drawText(QRect(0, 122, m_pane->width(), 20), Qt::AlignCenter, tr("Unsaved list"));
}

bool SevenLibrary::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_pane && event->type() == QEvent::Paint) {
        QPainter painter(m_pane);
        PaintPane(painter);
        return true;
    }
    return QWidget::eventFilter(watched, event);
}

void SevenLibrary::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);
    if (!std::exchange(m_isKnown, true))
        Look();
}

void SevenLibrary::Go(View view, bool remember)
{
    if (view == m_view)
        return;
    if (remember) {
        m_back << m_view;
        m_forward.clear();
    }
    m_view = view;
    m_search->clear();
    for (QTreeWidgetItemIterator it(m_places); *it; ++it) {
        if (auto const place = (*it)->data(0, Qt::UserRole); place.isValid() && place.toInt() == int(view.place))
            m_places->setCurrentItem(*it);
    }
    Arrange();
    Fill();
    update();
}

void SevenLibrary::Travel(bool back)
{
    auto& from = back ? m_back : m_forward;
    if (from.isEmpty())
        return;
    (back ? m_forward : m_back) << m_view;
    Go(from.takeLast(), false);
}

// A few files at a time, so that nothing stands still.
void SevenLibrary::Look()
{
    static constexpr std::initializer_list<char const*> music { "mp3", "ogg", "oga", "opus", "flac", "wav", "m4a", "aac", "wma", "aiff", "mka", "mid", "midi", "m3u", "m3u8", "pls" };
    static constexpr std::initializer_list<char const*> videos { "mp4", "mkv", "webm", "avi", "mov", "m4v", "mpg", "mpeg", "ogv", "wmv", "flv" };
    QStringList patterns;
    for (auto const* ending : m_isLookingForVideos ? videos : music)
        patterns << QStringLiteral("*.") + QLatin1String(ending);
    // Links could lead in a circle.
    m_iterator = std::make_unique<QDirIterator>(QStandardPaths::writableLocation(m_isLookingForVideos ? QStandardPaths::MoviesLocation : QStandardPaths::MusicLocation), patterns, QDir::Files | QDir::Readable, QDirIterator::Subdirectories);
    m_timer.start();
}

void SevenLibrary::LookFurther()
{
    auto& found = m_isLookingForVideos ? m_videos : m_music;
    QElapsedTimer time;
    time.start();
    while (m_iterator->hasNext() && found.size() < s_most) {
        QFileInfo const file(m_iterator->next());
        Track track { file.absoluteFilePath(), ReadTags(file.absoluteFilePath()) };
        if (track.tags.title.isEmpty())
            track.tags.title = file.completeBaseName();
        // The folder often says what the file does not.
        if (track.tags.album.isEmpty() && file.absolutePath() != QStandardPaths::writableLocation(m_isLookingForVideos ? QStandardPaths::MoviesLocation : QStandardPaths::MusicLocation))
            track.tags.album = file.dir().dirName();
        found << track;
        if (time.elapsed() > 15)
            return;
    }
    m_timer.stop();
    Fill();
    if (!std::exchange(m_isLookingForVideos, true))
        Look();
}

void SevenLibrary::Fill()
{
    auto const words = m_search->text().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    auto const fits = [&](QString const& text) { return std::ranges::all_of(words, [&](auto const& word) { return text.contains(word, Qt::CaseInsensitive); }); };
    auto const isPlaylist = [](Track const& track) { return MediaFiles::IsPlaylist(track.path); };
    m_files->clear();
    bool const isList = !m_view.only.isEmpty() || m_view.place == Place::Music;
    auto const columns = [this](std::initializer_list<std::pair<QString, int>> names) {
        QStringList titles;
        for (auto const& [name, width] : names)
            titles << name;
        m_files->setColumnCount(int(titles.size()));
        m_files->setHeaderLabels(titles);
        for (int i = 0; auto const& [name, width] : names)
            m_files->header()->resizeSection(i++, width);
    };
    bool const isMusic = m_view.place != Place::Videos && m_view.place != Place::Playlists;
    m_tracks->setVisible(isMusic);
    m_files->setVisible(!isMusic);
    if (isMusic) {
        auto const kind = m_view.place == Place::Artists ? MusicView::Kind::Artists : m_view.place == Place::Genres ? MusicView::Kind::Genres : MusicView::Kind::Albums;
        QList<Track> tracks;
        for (auto const& track : std::as_const(m_music)) {
            auto const& tags = track.tags;
            if (!isPlaylist(track) && (m_view.only.isEmpty() || m_view.only == MusicView::NameOf(kind, tags)) && fits(QStringList { tags.title, tags.album, tags.artist, tags.genre }.join(QLatin1Char(' '))))
                tracks << track;
        }
        m_tracks->Set(isList ? MusicView::Kind::Songs : kind, tracks);
        m_empty->setText(tr("There are no items in your Music library.\nPut music into your Music folder to see it here."));
    } else {
        bool const isVideo = m_view.place == Place::Videos;
        columns({ { tr("Title"), 320 }, { isVideo ? tr("Folder") : tr("Type"), 180 } });
        for (auto const& track : std::as_const(isVideo ? m_videos : m_music)) {
            if ((!isVideo && !isPlaylist(track)) || !fits(track.tags.title))
                continue;
            auto* item = new QTreeWidgetItem(m_files, { track.tags.title, isVideo ? track.tags.album : tr("Playlist") });
            item->setIcon(0, QIcon::fromTheme(isVideo ? QStringLiteral("video-x-generic") : QStringLiteral("audio-x-generic")));
            item->setData(0, Qt::UserRole, track.path);
        }
        m_empty->setText(isVideo ? tr("There are no items in your Videos library.\nPut videos into your Videos folder to see them here.") : tr("There are no playlists in your Music folder."));
    }
    if (!words.isEmpty())
        m_empty->setText(tr("No items match your search."));
    m_empty->setVisible((isMusic ? m_tracks->IsEmpty() : m_files->topLevelItemCount() == 0) && (!m_timer.isActive() || m_isLookingForVideos));
    m_empty->raise();
}

void SevenLibrary::Activate(QTreeWidgetItem* wanted)
{
    if (!wanted)
        return;
    auto const path = wanted->data(0, Qt::UserRole).toString();
    if (m_view.place == Place::Playlists) {
        Q_EMIT Wanted({ path }, 0);
        return;
    }
    QStringList files;
    int first = 0;
    for (int i = 0; i < m_files->topLevelItemCount(); ++i) {
        auto const* item = m_files->topLevelItem(i);
        if (item == wanted)
            first = int(files.size());
        files << item->data(0, Qt::UserRole).toString();
    }
    Q_EMIT Wanted(files, first);
}

}
