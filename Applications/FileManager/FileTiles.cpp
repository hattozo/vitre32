// SPDX-License-Identifier: BSD-2-Clause
#include "FileTiles.h"

#include "FilmPreview.h"

#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreShell/FileModel.h>
#include <LibVitreShell/IconDelegate.h>

#include <QFileSystemModel>
#include <QPainter>
#include <QStyleOptionFocusRect>

#include <algorithm>

namespace Vitre {

// Measured from Windows XP
static constexpr QSize s_tile { 218, 56 };
static constexpr QSize s_thumbnail { 125, 143 };
static constexpr int s_picture = 96; // with its edge

FileTiles::FileTiles(QWidget* parent)
    : QListView(parent)
    , m_preview(new FilmPreview(this))
{
    m_preview->hide();
    connect(m_preview, &FilmPreview::StepWanted, this, &FileTiles::Step);
    connect(m_preview, &FilmPreview::OpenWanted, this, [this] {
        if (currentIndex().isValid())
            Q_EMIT activated(currentIndex());
    });
    setItemDelegate(new TileCells(*this));
    setViewMode(IconMode);
    setMovement(Snap);
    setResizeMode(Adjust);
    setUniformItemSizes(true);
    setWordWrap(true);
    setVerticalScrollMode(ScrollPerPixel);
    SetLook(Look::Tiles);
}

void FileTiles::SetLook(Look look)
{
    m_look = look;
    bool const isFilm = look == Look::Filmstrip;
    m_preview->setVisible(isFilm);
    setWrapping(!isFilm);
    setVerticalScrollBarPolicy(isFilm ? Qt::ScrollBarAlwaysOff : Qt::ScrollBarAsNeeded);
    setHorizontalScrollMode(ScrollPerPixel);
    setViewportMargins(0, isFilm ? std::max(60, height() - 2 * frameWidth() - FilmPreview::Strip) : 0, 0, 0);
    setIconSize(look == Look::Tiles ? QSize(48, 48) : QSize(s_picture, s_picture));
    setGridSize(look == Look::Tiles ? s_tile : s_thumbnail);
    scheduleDelayedItemsLayout();
    viewport()->update();
}

void FileTiles::resizeEvent(QResizeEvent* event)
{
    QListView::resizeEvent(event);
    if (m_look != Look::Filmstrip)
        return;
    int const above = std::max(60, height() - 2 * frameWidth() - FilmPreview::Strip);
    if (viewportMargins().top() != above)
        setViewportMargins(0, above, 0, 0);
    m_preview->setGeometry(frameWidth(), frameWidth(), width() - 2 * frameWidth(), above);
}

void FileTiles::SetBackground(QPixmap const& picture)
{
    if (picture.cacheKey() == m_background.cacheKey())
        return;
    m_background = picture;
    viewport()->update();
}

void FileTiles::paintEvent(QPaintEvent* event)
{
    if (!m_background.isNull()) {
        QPainter painter(viewport());
        painter.setCompositionMode(QPainter::CompositionMode_Multiply); // its white is that of the view
        painter.fillRect(viewport()->rect(), palette().color(QPalette::Base));
        painter.drawPixmap(viewport()->width() - m_background.width(), viewport()->height() - m_background.height(), m_background);
    }
    QListView::paintEvent(event);
}

void FileTiles::scrollContentsBy(int dx, int dy)
{
    QListView::scrollContentsBy(dx, dy);
    // The picture in the corner stays where it is.
    if (!m_background.isNull())
        viewport()->update();
}

void FileTiles::ShowChosen()
{
    if (m_look != Look::Filmstrip)
        return;
    auto index = currentIndex();
    if (!index.isValid() && model()) {
        // At first, the first picture
        for (int row = 0; row < model()->rowCount(rootIndex()); ++row) {
            index = model()->index(row, 0, rootIndex());
            if (Thumbnails::IsPicture(QFileInfo(index.data(QFileSystemModel::FilePathRole).toString())))
                break;
        }
    }
    m_preview->SetPicture(QFileInfo(index.data(QFileSystemModel::FilePathRole).toString()));
}

void FileTiles::Step(int by)
{
    int const count = model() ? model()->rowCount(rootIndex()) : 0;
    if (!count)
        return;
    // Over the last one to the first
    int const now = currentIndex().isValid() ? currentIndex().row() : by > 0 ? -1 : 0;
    auto const next = model()->index((now + by + count) % count, 0, rootIndex());
    setCurrentIndex(next);
    scrollTo(next);
}

TileCells::TileCells(FileTiles& view)
    : QStyledItemDelegate(&view)
    , m_view(view)
{
    connect(&m_thumbnails, &Thumbnails::Ready, view.viewport(), qOverload<>(&QWidget::update));
}

QSize TileCells::sizeHint(QStyleOptionViewItem const&, QModelIndex const&) const { return m_view.gridSize(); }

static QRect NameArea(QRect const& cell, bool isTile, int lines, int lineHeight)
{
    if (isTile)
        return { cell.x() + 58, cell.y() + 29 - lines * lineHeight / 2, cell.width() - 66, lineHeight };
    return { cell.x() + 5, cell.y() + 5 + s_picture + 4, cell.width() - 19, 2 * lineHeight };
}

void TileCells::updateEditorGeometry(QWidget* editor, QStyleOptionViewItem const& option, QModelIndex const&) const
{
    bool const isTile = m_view.Now() == FileTiles::Look::Tiles;
    int const line = option.fontMetrics.height();
    auto area = NameArea({ option.rect.topLeft(), m_view.gridSize() }, isTile, isTile ? 3 : 1, line);
    area.setHeight(line + 4);
    editor->setGeometry(area.adjusted(-3, -2, 0, 0));
}

void TileCells::paint(QPainter* painter, QStyleOptionViewItem const& option, QModelIndex const& index) const
{
    auto const& theme = ThemeWatcher::Instance().Current();
    bool const isTile = m_view.Now() == FileTiles::Look::Tiles;
    bool const isSelected = option.state & QStyle::State_Selected;
    bool const isPale = index.data(IconDelegate::PaleRole).toBool();
    bool const isActive = m_view.hasFocus();
    QRect const cell(option.rect.topLeft(), m_view.gridSize());
    auto const metrics = option.fontMetrics;
    int const height = metrics.height();
    painter->save();
    painter->setFont(option.font);

    QFileInfo const file(index.siblingAtColumn(0).data(QFileSystemModel::FilePathRole).toString());
    auto const icon = index.data(Qt::DecorationRole).value<QIcon>();
    auto const mode = isSelected ? QIcon::Selected : QIcon::Normal;
    painter->setOpacity(isPale ? 0.5 : 1);
    if (isTile) {
        icon.paint(painter, QRect(cell.x() + 6, cell.y() + 5, 48, 48), Qt::AlignCenter, mode);
    } else {
        QRect const frame(cell.x() + 15, cell.y() + 5, s_picture, s_picture);
        auto const picture = Thumbnails::IsPicture(file) ? m_thumbnails.For(file) : QPixmap();
        if (picture.isNull()) {
            icon.paint(painter, QRect(frame.center() - QPoint(23, 23), QSize(48, 48)), Qt::AlignCenter, mode);
        } else {
            QRect place({}, picture.size().scaled(QSize(s_picture, s_picture), Qt::KeepAspectRatio).boundedTo(picture.size()));
            place.moveCenter(frame.center());
            painter->setRenderHint(QPainter::SmoothPixmapTransform);
            painter->drawPixmap(place, picture);
        }
        painter->setPen(isSelected ? QPen(ToQColor(theme[isActive ? ColorRole::Hilight : ColorRole::ButtonShadow]), 3) : QPen(ToQColor(theme[ColorRole::ButtonFace])));
        painter->drawRect(isSelected ? frame.adjusted(1, 1, -2, -2) : frame.adjusted(0, 0, -1, -1));
    }
    painter->setOpacity(1);

    // The type and the size below the name
    QStringList below;
    if (isTile) {
        below << index.siblingAtColumn(FileModel::Type).data().toString();
        if (auto const size = index.siblingAtColumn(FileModel::Size).data().toString(); !size.isEmpty())
            below << size;
    }
    // For a folder, its name is enough.
    if (file.isDir())
        below.clear();
    auto const area = NameArea(cell, isTile, 1 + int(below.size()), height);
    auto const name = index.data().toString();
    auto const text = isTile ? metrics.elidedText(name, Qt::ElideRight, area.width()) : metrics.horizontalAdvance(name) <= area.width() ? name : metrics.elidedText(name, Qt::ElideRight, area.width() * 2 - 12);
    int const flags = isTile ? int(Qt::AlignLeft | Qt::AlignTop) : int(Qt::AlignHCenter | Qt::AlignTop) | int(Qt::TextWrapAnywhere) | int(Qt::TextWordWrap);
    QStringList lines { text };
    int widest = metrics.boundingRect(area, flags, text).width();
    for (auto const& line : std::as_const(below)) {
        lines << metrics.elidedText(line, Qt::ElideRight, area.width());
        widest = std::max(widest, metrics.horizontalAdvance(lines.last()));
    }
    QRect box = isTile ? QRect(area.x() - 1, area.y(), widest + 3, int(lines.size()) * height) : metrics.boundingRect(area, flags, text).adjusted(-1, 0, 2, 0);
    if (isSelected)
        painter->fillRect(box, ToQColor(theme[isActive ? ColorRole::Hilight : ColorRole::ButtonFace]));
    bool const isBright = isSelected && isActive;
    painter->setPen(ToQColor(theme[isBright ? ColorRole::HilightText : ColorRole::WindowText]));
    painter->drawText(area, flags, text);
    if (!isBright)
        painter->setPen(ToQColor(theme[ColorRole::GrayText]));
    for (int i = 1; i < lines.size(); ++i)
        painter->drawText(area.x(), area.y() + i * height + metrics.ascent(), lines[i]);
    if (isActive && index == m_view.currentIndex()) {
        QStyleOptionFocusRect focus;
        focus.QStyleOption::operator=(option);
        focus.rect = box;
        m_view.style()->drawPrimitive(QStyle::PE_FrameFocusRect, &focus, painter, &m_view);
    }
    painter->restore();
}

}
