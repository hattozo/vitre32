// SPDX-License-Identifier: BSD-2-Clause
#include "MusicView.h"

#include <LibVitreShell/Banner.h>

#include <QCollator>
#include <QFileInfo>
#include <QIcon>
#include <QKeyEvent>
#include <QPainter>
#include <QRegularExpression>
#include <QScrollBar>

#include <algorithm>
#include <map>
#include <ranges>

namespace Vitre {

static constexpr int s_header = 22;
static constexpr int s_row = 20;
static constexpr int s_heading = 23; // the name of an artist above the albums
static constexpr QColor s_line { 190, 215, 238 };
static constexpr QColor s_gray { 121, 126, 134 };
static constexpr QColor s_blue { 21, 66, 139 };
static constexpr QColor s_played { 43, 112, 222 };

static QString Length(int seconds) { return seconds <= 0 ? QString() : QStringLiteral("%1:%2").arg(seconds / 60).arg(seconds % 60, 2, 10, QLatin1Char('0')); }

MusicView::MusicView(Covers& covers, QWidget* parent)
    : QAbstractScrollArea(parent)
    , m_covers(covers)
    , m_header(new QWidget(this))
{
    setFrameShape(QFrame::NoFrame);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setFocusPolicy(Qt::StrongFocus);
    setAccessibleName(tr("Music"));
    setViewportMargins(0, s_header, 0, 0);
    // What is painted behind it shines through.
    viewport()->setAutoFillBackground(false);
    m_header->installEventFilter(this);
    verticalScrollBar()->setSingleStep(s_row);
    connect(&covers, &Covers::Ready, viewport(), qOverload<>(&QWidget::update));
}

QString MusicView::NameOf(Kind kind, Tags const& tags)
{
    auto const& name = kind == Kind::Artists ? tags.artist : kind == Kind::Genres ? tags.genre : tags.album;
    if (!name.isEmpty())
        return name;
    return kind == Kind::Artists ? tr("Unknown artist") : kind == Kind::Genres ? tr("Unknown genre") : tr("Unknown album");
}

void MusicView::Set(Kind kind, QList<MusicTrack> tracks)
{
    QCollator collator;
    collator.setNumericMode(true);
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    // What belongs to one album is in one directory. Several artists on it are named
    // together.
    struct Group {
        QString name;
        QString artist;
        QList<MusicTrack> tracks;
    };
    std::map<QString, Group> groups;
    for (auto& track : tracks) {
        auto const name = NameOf(Kind::Songs, track.tags);
        auto const artist = NameOf(Kind::Artists, track.tags);
        auto& group = groups[name + QChar(0) + (track.tags.album.isEmpty() ? artist : QFileInfo(track.path).path())];
        if (group.tracks.isEmpty()) {
            group.name = name;
            group.artist = artist;
        } else if (group.artist != artist) {
            group.artist = tr("Various artists");
        }
        group.tracks << std::move(track);
    }
    QList<Group> sorted;
    for (auto& [key, group] : groups) {
        std::ranges::stable_sort(group.tracks, [&](auto const& a, auto const& b) { return a.tags.number != b.tags.number ? a.tags.number < b.tags.number : collator.compare(a.tags.title, b.tags.title) < 0; });
        sorted << std::move(group);
    }
    bool const isByAlbum = kind == Kind::Albums;
    // As in the original, an article at the beginning doesn't count.
    static QRegularExpression const s_article(QStringLiteral("^(the|an|a)\\s+(?=\\S)"), QRegularExpression::CaseInsensitiveOption);
    auto const compare = [&](QString a, QString b) { return collator.compare(a.remove(s_article), b.remove(s_article)); };
    std::ranges::stable_sort(sorted, [&](auto const& a, auto const& b) {
        int const artists = compare(a.artist, b.artist);
        int const names = compare(a.name, b.name);
        return isByAlbum || artists == 0 ? names < 0 : artists < 0;
    });

    m_kind = kind;
    m_tracks.clear();
    m_albums.clear();
    m_tiles.clear();
    for (auto const& group : std::as_const(sorted)) {
        Album album { group.name, group.artist, {}, 0 };
        for (auto const& track : group.tracks) {
            album.tracks << int(m_tracks.size());
            m_tracks << track;
        }
        m_albums << album;
    }
    if (kind == Kind::Albums) {
        for (auto const& album : std::as_const(m_albums))
            m_tiles << Tile { album.name, album.artist, { m_tracks[album.tracks.first()].path }, int(album.tracks.size()), 0 };
    } else if (kind != Kind::Songs) {
        std::map<QString, Tile> found;
        for (auto const& album : std::as_const(m_albums)) {
            QSet<QString> named; // those that this album has shown already
            for (int const number : album.tracks) {
                auto const& track = m_tracks[number];
                auto const name = NameOf(kind, track.tags);
                auto& tile = found[name];
                tile.name = name;
                ++tile.songs;
                tile.seconds += track.tags.seconds;
                if (!named.contains(name) && tile.covers.size() < 4)
                    tile.covers << track.path;
                named << name;
            }
        }
        for (auto const& [name, tile] : found)
            m_tiles << tile;
        std::ranges::stable_sort(m_tiles, [&](auto const& a, auto const& b) { return compare(a.name, b.name) < 0; });
    }
    m_selected.clear();
    m_current = m_anchor = -1;
    verticalScrollBar()->setValue(0);
    Arrange();
}

void MusicView::SetPlaying(QString const& path)
{
    if (std::exchange(m_playing, path) != path)
        viewport()->update();
}

QList<MusicView::Column> MusicView::Columns() const
{
    switch (m_kind) {
    case Kind::Songs:
        if (IsSmall())
            return { { 0, tr("Album") }, { 200, tr("Title") } };
        return { { 0, tr("Album") }, { 240, tr("#") }, { 280, tr("Title") }, { 430, tr("Length") }, { 490, tr("Contributing artist") } };
    case Kind::Albums:
        return { { 0, tr("Album") }, { 143, tr("Album artist") }, { 248, tr("Count") } };
    case Kind::Artists:
        return { { 0, tr("Album artist") }, { 137, tr("Count") }, { 210, tr("Length") } };
    case Kind::Genres:
        return { { 0, tr("Genre") }, { 137, tr("Count") }, { 210, tr("Length") } };
    }
    return {};
}

QSize MusicView::TileSize() const { return m_kind == Kind::Albums ? QSize(143, 158) : QSize(259, 136); }
int MusicView::PerRow() const { return std::max(1, (viewport()->width() - 6) / TileSize().width()); }

void MusicView::Arrange()
{
    m_tops.clear();
    if (m_kind == Kind::Songs) {
        int y = 0;
        QString artist;
        for (auto& album : m_albums) {
            if (album.artist != artist || y == 0) {
                artist = album.artist;
                y += s_heading;
            }
            album.top = y;
            for (qsizetype i = 0; i < album.tracks.size(); ++i)
                m_tops << y - 1 + int(i) * s_row;
            // The cover with some space, and four lines beside a small one
            y += std::max(int(album.tracks.size()) * s_row + 4, IsSmall() ? 4 * s_row : 6 * s_row);
        }
        m_height = y;
    } else {
        int const rows = (int(m_tiles.size()) + PerRow() - 1) / PerRow();
        m_height = rows * TileSize().height() + 8;
    }
    verticalScrollBar()->setRange(0, std::max(0, m_height - viewport()->height()));
    verticalScrollBar()->setPageStep(viewport()->height());
    m_header->setGeometry(0, 0, viewport()->width(), s_header);
    m_header->update();
    viewport()->update();
}

void MusicView::resizeEvent(QResizeEvent*) { Arrange(); }

QRect MusicView::PlaceOf(int item) const
{
    if (m_kind == Kind::Songs)
        return { Columns()[1].left, m_tops.value(item), viewport()->width() - Columns()[1].left - 4, s_row };
    auto const size = TileSize();
    return { QPoint(4 + item % PerRow() * size.width(), 2 + item / PerRow() * size.height()), size - QSize(4, 4) };
}

int MusicView::At(QPoint at) const
{
    at.ry() += verticalScrollBar()->value();
    for (int i = 0; i < Count(); ++i) {
        if (PlaceOf(i).contains(at))
            return i;
    }
    return -1;
}

// The soft shadow at the right and below, as measured
static void DrawShadow(QPainter& painter, QRect const& place)
{
    static constexpr double fades[] { 0.45, 0.24, 0.1, 0.03 };
    static constexpr double begins[] { 0, 0.15, 0.5, 0.85 };
    int const count = int(std::size(fades));
    auto const dot = [&](int x, int y, double strength) { painter.fillRect(x, y, 1, 1, QColor(0, 0, 0, qRound(255 * strength))); };
    for (int out = 0; out < count; ++out) {
        painter.fillRect(place.right() + 1 + out, place.y() + count, 1, place.height() - count, QColor(0, 0, 0, qRound(255 * fades[out])));
        painter.fillRect(place.x() + count, place.bottom() + 1 + out, place.width() - count, 1, QColor(0, 0, 0, qRound(255 * fades[out])));
        for (int along = 0; along < count; ++along) {
            dot(place.right() + 1 + out, place.y() + along, fades[out] * begins[along]);
            dot(place.x() + along, place.bottom() + 1 + out, fades[out] * begins[along]);
            dot(place.right() + 1 + out, place.bottom() + 1 + along, fades[out] * fades[along]);
        }
    }
}

void MusicView::DrawCover(QPainter& painter, QRect const& place, QPixmap const& cover)
{
    // That one has a shadow of its own.
    if (auto const none = cover.isNull() ? ImportedBitmap("PlayerNoCover") : QPixmap(); !none.isNull()) {
        painter.save();
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.drawPixmap(place, none);
        painter.restore();
        return;
    }
    DrawShadow(painter, place);
    painter.fillRect(place, QColor(19, 20, 21));
    auto const inside = place.adjusted(1, 1, -1, -1);
    if (cover.isNull()) {
        QLinearGradient light(inside.topLeft(), inside.bottomRight());
        light.setColorAt(0, QColor(250, 252, 255));
        light.setColorAt(1, QColor(196, 211, 229));
        painter.fillRect(inside, light);
        int const side = inside.width() >= 64 ? 48 : inside.width() >= 40 ? 32 : 16;
        QRect icon(0, 0, side, side);
        icon.moveCenter(inside.center());
        QIcon::fromTheme(QStringLiteral("audio-x-generic")).paint(&painter, icon);
        return;
    }
    // One that isn't square is cut.
    int const side = std::min(cover.width(), cover.height());
    painter.save();
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    double const ratio = painter.device()->devicePixelRatioF();
    auto const small = cover.copy((cover.width() - side) / 2, (cover.height() - side) / 2, side, side).scaled(inside.size() * ratio, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    painter.drawPixmap(inside, small);
    painter.restore();
}

static void DrawSelection(QPainter& painter, QRect const& place, bool isActive)
{
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    QLinearGradient light(place.topLeft(), place.bottomLeft());
    light.setColorAt(0, isActive ? QColor(222, 237, 253, 220) : QColor(248, 248, 249, 220));
    light.setColorAt(1, isActive ? QColor(188, 214, 247, 220) : QColor(229, 229, 231, 220));
    painter.setBrush(light);
    painter.setPen(isActive ? QColor(125, 162, 206) : QColor(200, 204, 210));
    painter.drawRoundedRect(QRectF(place).adjusted(0.5, 0.5, -0.5, -0.5), 2, 2);
    painter.restore();
}

void MusicView::PaintSongs(QPainter& painter, QRect const& shown)
{
    auto const columns = Columns();
    bool const isSmall = IsSmall();
    int const side = CoverSide();
    auto const write = [&](int column, int y, QString const& text) {
        int const left = columns[column].left + 6;
        int const right = column + 1 < columns.size() ? columns[column + 1].left : viewport()->width();
        QRect const area(left, y, right - left - 4, s_row);
        painter.drawText(area, Qt::AlignLeft | Qt::AlignVCenter, painter.fontMetrics().elidedText(text, Qt::ElideRight, area.width()));
    };
    for (qsizetype i = 0; i < m_albums.size(); ++i) {
        auto const& album = m_albums[i];
        int const below = i + 1 < m_albums.size() ? m_albums[i + 1].top : m_height;
        if (below < shown.top() || album.top - s_heading > shown.bottom())
            continue;
        if (i == 0 || m_albums[i - 1].artist != album.artist) {
            int const y = album.top - s_heading;
            painter.setPen(s_blue);
            painter.drawText(QRect(12, y, viewport()->width() - 40, s_heading - 2), Qt::AlignLeft | Qt::AlignVCenter, album.artist);
            int const from = 18 + painter.fontMetrics().horizontalAdvance(album.artist);
            painter.fillRect(from, y + 11, std::max(0, viewport()->width() - 12 - from), 1, QColor(122, 153, 202));
        }
        auto const& first = m_tracks[album.tracks.first()];
        QRect const cover(4, album.top, side, side);
        DrawCover(painter, cover, m_covers.Of(first.path));
        painter.setPen(Qt::black);
        QStringList lines { album.name, album.artist, first.tags.genre, first.tags.year ? QString::number(first.tags.year) : QString() };
        lines.removeAll(QString());
        int const left = cover.right() + (isSmall ? 6 : 8);
        for (int line = 0; line < lines.size(); ++line) {
            QRect const area(left, album.top - 3 + line * s_row, columns[1].left - left - 4, s_row);
            painter.drawText(area, Qt::AlignLeft | Qt::AlignVCenter, painter.fontMetrics().elidedText(lines[line], Qt::ElideRight, area.width()));
        }
        for (int const number : album.tracks) {
            int const y = m_tops[number];
            if (y + s_row < shown.top() || y > shown.bottom())
                continue;
            auto const& track = m_tracks[number];
            if (m_selected.contains(number))
                DrawSelection(painter, PlaceOf(number), hasFocus());
            painter.setPen(track.path == m_playing ? s_played : QColor(Qt::black));
            if (isSmall) {
                write(1, y, track.tags.title);
                continue;
            }
            if (track.tags.number)
                write(1, y, QString::number(track.tags.number));
            write(2, y, track.tags.title);
            write(3, y, Length(track.tags.seconds));
            if (track.path != m_playing)
                painter.setPen(s_gray);
            write(4, y, track.tags.artist);
        }
    }
}

void MusicView::PaintTiles(QPainter& painter, QRect const& shown)
{
    for (int i = 0; i < m_tiles.size(); ++i) {
        auto const place = PlaceOf(i);
        if (!place.intersects(shown))
            continue;
        auto const& tile = m_tiles[i];
        if (m_selected.contains(i))
            DrawSelection(painter, place, hasFocus());
        auto const& metrics = painter.fontMetrics();
        if (m_kind == Kind::Albums) {
            DrawCover(painter, { place.x() + 17, place.y() + 2, 96, 96 }, m_covers.Of(tile.covers.first()));
            auto const line = [&](int y, QString const& text, QColor const& color) {
                painter.setPen(color);
                painter.drawText(QRect(place.x() + 4, place.y() + y, place.width() - 8, 16), Qt::AlignCenter, metrics.elidedText(text, Qt::ElideRight, place.width() - 8));
            };
            line(105, tile.name, Qt::black);
            line(121, tile.artist, s_gray);
            continue;
        }
        // The covers of all albums, each turned a little further
        static constexpr double turns[] { 0, -13, 14, -28 };
        QRect const front(place.x() + 16, place.y() + 20, 85, 85);
        for (int cover = int(tile.covers.size()) - 1; cover >= 0; --cover) {
            painter.save();
            painter.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform, cover > 0);
            painter.translate(QRectF(front).center());
            painter.rotate(turns[cover]);
            painter.translate(-QRectF(front).center());
            DrawCover(painter, front, m_covers.Of(tile.covers[cover]));
            painter.restore();
        }
        int const left = place.x() + 127;
        int const width = place.right() - left - 4;
        int const minutes = (tile.seconds + 30) / 60;
        QStringList const lines { tile.name, tile.songs == 1 ? tr("1 Song") : tr("%1 Songs").arg(tile.songs), minutes == 1 ? tr("1 minute") : minutes ? tr("%1 minutes").arg(minutes) : QString() };
        for (int line = 0; line < lines.size(); ++line) {
            painter.setPen(line == 0 ? QColor(Qt::black) : s_gray);
            painter.drawText(QRect(left, place.y() + 31 + line * 15 + (line ? 1 : 0), width, 16), Qt::AlignLeft | Qt::AlignVCenter, metrics.elidedText(lines[line], Qt::ElideRight, width));
        }
    }
}

void MusicView::paintEvent(QPaintEvent* event)
{
    QPainter painter(viewport());
    int const scrolled = verticalScrollBar()->value();
    if (m_kind == Kind::Songs) {
        for (auto const& column : Columns()) {
            if (column.left)
                painter.fillRect(column.left, 0, 1, viewport()->height(), s_line);
        }
    }
    painter.translate(0, -scrolled);
    auto const shown = event->rect().translated(0, scrolled);
    m_kind == Kind::Songs ? PaintSongs(painter, shown) : PaintTiles(painter, shown);
}

bool MusicView::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_header && event->type() == QEvent::Paint) {
        QPainter painter(m_header);
        QLinearGradient light(0, 0, 0, s_header);
        light.setColorAt(0, QColor(255, 255, 255, 150));
        light.setColorAt(1, QColor(255, 255, 255, 60));
        painter.fillRect(m_header->rect(), light);
        painter.fillRect(0, s_header - 1, m_header->width(), 1, QColor(205, 222, 240));
        for (auto const& column : Columns()) {
            if (column.left)
                painter.fillRect(column.left, 0, 1, s_header, s_line);
            painter.setPen(QColor(104, 112, 126));
            painter.drawText(QRect(column.left + 6, 0, 300, s_header - 1), Qt::AlignLeft | Qt::AlignVCenter, column.name);
        }
        return true;
    }
    return QAbstractScrollArea::eventFilter(watched, event);
}

void MusicView::Select(int item, Qt::KeyboardModifiers modifiers)
{
    if (item < 0) {
        if (!(modifiers & (Qt::ControlModifier | Qt::ShiftModifier)))
            m_selected.clear();
        viewport()->update();
        return;
    }
    if (modifiers & Qt::ShiftModifier && m_anchor >= 0) {
        m_selected.clear();
        for (int i = std::min(m_anchor, item); i <= std::max(m_anchor, item); ++i)
            m_selected << i;
    } else {
        if (!(modifiers & Qt::ControlModifier))
            m_selected.clear();
        if (!m_selected.remove(item))
            m_selected << item;
        m_anchor = item;
    }
    m_current = item;
    auto const place = PlaceOf(item);
    auto* bar = verticalScrollBar();
    if (place.top() < bar->value())
        bar->setValue(place.top() - (m_kind == Kind::Songs && item == 0 ? s_heading : 0));
    else if (place.bottom() > bar->value() + viewport()->height())
        bar->setValue(place.bottom() - viewport()->height());
    viewport()->update();
}

void MusicView::Activate(int item)
{
    if (item < 0 || item >= Count())
        return;
    if (m_kind != Kind::Songs) {
        Q_EMIT Chosen(m_tiles[item].name);
        return;
    }
    // Only what is selected, or everything from this one on
    QList<int> wanted(m_selected.begin(), m_selected.end());
    std::ranges::sort(wanted);
    if (wanted.size() < 2) {
        wanted.clear();
        for (int i = 0; i < m_tracks.size(); ++i)
            wanted << i;
    }
    QStringList files;
    for (int const number : std::as_const(wanted))
        files << m_tracks[number].path;
    Q_EMIT Wanted(files, std::max(0, int(wanted.indexOf(item))));
}

void MusicView::mousePressEvent(QMouseEvent* event)
{
    int const item = At(event->position().toPoint());
    // A click on what is selected doesn't take away the rest before a double click.
    if (event->button() == Qt::LeftButton && !(item >= 0 && m_selected.contains(item) && event->modifiers() == Qt::NoModifier))
        Select(item, event->modifiers());
}

void MusicView::mouseDoubleClickEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton)
        Activate(At(event->position().toPoint()));
}

void MusicView::keyPressEvent(QKeyEvent* event)
{
    if (event == QKeySequence::SelectAll && m_kind == Kind::Songs) {
        for (int i = 0; i < Count(); ++i)
            m_selected << i;
        viewport()->update();
        return;
    }
    int const row = m_kind == Kind::Songs ? 1 : PerRow();
    int const page = m_kind == Kind::Songs ? std::max(1, viewport()->height() / s_row - 1) : row * std::max(1, viewport()->height() / TileSize().height());
    int next = -1;
    switch (event->key()) {
    case Qt::Key_Return:
    case Qt::Key_Enter:
        Activate(m_current);
        return;
    case Qt::Key_Up:
        next = m_current - row;
        break;
    case Qt::Key_Down:
        next = m_current < 0 ? 0 : m_current + row;
        break;
    case Qt::Key_Left:
        next = m_kind == Kind::Songs ? -1 : m_current - 1;
        break;
    case Qt::Key_Right:
        next = m_kind == Kind::Songs ? -1 : m_current + 1;
        break;
    case Qt::Key_Home:
        next = 0;
        break;
    case Qt::Key_End:
        next = Count() - 1;
        break;
    case Qt::Key_PageUp:
        next = std::max(0, m_current - page);
        break;
    case Qt::Key_PageDown:
        next = std::min(Count() - 1, m_current + page);
        break;
    default:
        QAbstractScrollArea::keyPressEvent(event);
        return;
    }
    if (next >= 0 && next < Count())
        Select(next, event->modifiers() & Qt::ShiftModifier);
}

}
