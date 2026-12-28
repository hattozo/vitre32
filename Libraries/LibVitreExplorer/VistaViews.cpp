// SPDX-License-Identifier: BSD-2-Clause
#include "VistaViews.h"

#include "CheckBoxes.h"

#include "VistaBars.h"

#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreShell/FileModel.h>
#include <LibVitreShell/IconDelegate.h>
#include <LibVitreTheme/Skin.h>

#include <QFileInfo>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollBar>

#include <algorithm>
#include <array>

namespace Vitre {

void DrawVistaSelection(QPainter& painter, QRect const& rect, bool isSelected, bool isHovered, bool isActive)
{
    if (!isSelected && !isHovered)
        return;
    auto const* skin = ThemeWatcher::Instance().Current().GetSkin();
    if (!skin)
        return;
    QtCanvas canvas(painter);
    skin->Draw(canvas, FromQRect(rect), isSelected && isHovered ? "explorer::listview.listitem(hotselected)" : isHovered ? "explorer::listview.listitem(hot)" : isActive ? "explorer::listview.listitem(selected)" : "explorer::listview.listitem(selectednotfocus)");
}

QColor VistaViewColor()
{
    auto const& theme = ThemeWatcher::Instance().Current();
    return theme.GetSkin() ? QColor(252, 252, 252) : ToQColor(theme[ColorRole::Window]);
}

QColor DrawClassicSelection(QPainter& painter, QRect const& text, bool isSelected, bool isActive)
{
    auto const& theme = ThemeWatcher::Instance().Current();
    if (isSelected)
        painter.fillRect(text, ToQColor(theme[isActive ? ColorRole::Hilight : ColorRole::ButtonFace]));
    return ToQColor(theme[isSelected && isActive ? ColorRole::HilightText : ColorRole::WindowText]);
}

void DrawClassicMeter(QPainter& painter, QRect const& rect, double part)
{
    auto const& theme = ThemeWatcher::Instance().Current();
    auto const color = ToQColor(theme[ColorRole::Hilight]);
    painter.fillRect(rect, color);
    painter.fillRect(rect.adjusted(1, 1, -1, -1), ToQColor(theme[ColorRole::Window]));
    painter.fillRect(rect.x(), rect.y(), int(rect.width() * std::clamp(part, 0.0, 1.0)), rect.height(), color);
}

// VistaIcons

static constexpr std::array<IconCells::Measures, 5> s_measures { {
    { 256, { 272, 300 }, false, 2 },
    { 96, { 104, 137 }, false, 2 },
    { 48, { 76, 89 }, false, 2 },
    { 16, { 210, 20 }, true, 1 },
    { 48, { 224, 58 }, true, 1 },
} };

IconCells::IconCells(QAbstractItemView& view)
    : QStyledItemDelegate(&view)
    , m_thumbnails(nullptr, 256)
{
    connect(&m_thumbnails, &Thumbnails::Ready, &view, [&view] { view.viewport()->update(); });
}

IconCells::Measures const& IconCells::Now() const { return s_measures[std::size_t(m_size)]; }
QSize IconCells::sizeHint(QStyleOptionViewItem const&, QModelIndex const&) const { return Now().cell; }

// Whole words where possible, on at most two lines
static QStringList Lines(QFontMetrics const& metrics, QString const& text, int width, int most)
{
    QStringList lines;
    auto rest = text;
    while (lines.size() + 1 < most && metrics.horizontalAdvance(rest) > width) {
        qsizetype fits = 1;
        while (fits < rest.size() && metrics.horizontalAdvance(rest.left(fits + 1)) <= width)
            ++fits;
        auto const space = rest.lastIndexOf(QLatin1Char(' '), fits);
        auto const end = space > 0 ? space : fits;
        lines << rest.left(end);
        rest = rest.mid(space > 0 ? end + 1 : end);
    }
    lines << metrics.elidedText(rest, Qt::ElideRight, width);
    return lines;
}

// In the corner, or before a small icon
QRect IconCells::CheckBoxOf(QRect const& item) const
{
    int const y = m_size == VistaIcons::Size::Small ? (Now().cell.height() - CheckBoxes::Size) / 2 : 3;
    return { item.x() + 4, item.y() + y, CheckBoxes::Size, CheckBoxes::Size };
}

void IconCells::paint(QPainter* painter, QStyleOptionViewItem const& option, QModelIndex const& index) const
{
    auto const& now = Now();
    QRect const cell(option.rect.topLeft(), now.cell);
    bool const hasBox = CheckBoxes::AreOn();
    int const besideBox = hasBox && m_size == VistaIcons::Size::Small ? CheckBoxes::Space : 0;
    bool const isSelected = option.state & QStyle::State_Selected;
    auto const text = index.data(Qt::DisplayRole).toString();
    QFontMetrics const metrics(option.font);
    int const lineHeight = 15;
    auto const lines = Lines(metrics, text, now.isBeside ? cell.width() - now.icon - 14 - besideBox : cell.width() - 6, isSelected && !now.isBeside ? 6 : now.lines);
    auto area = cell.adjusted(1, 1, -1, -1);
    if (!now.isBeside)
        area.setHeight(now.icon + 9 + std::max(1, int(lines.size())) * lineHeight + 4);
    else if (m_size == VistaIcons::Size::Small)
        area.setWidth(std::min(area.width(), now.icon + 12 + besideBox + metrics.horizontalAdvance(lines.first()) + 4));
    DrawVistaSelection(*painter, area, isSelected, option.state & QStyle::State_MouseOver, option.state & QStyle::State_Active);

    QRect const icon(now.isBeside ? cell.x() + 4 + besideBox : cell.x() + (cell.width() - now.icon) / 2, now.isBeside ? cell.y() + (cell.height() - now.icon) / 2 : cell.y() + 5, now.icon, now.icon);
    PaintIcon(*painter, icon, index);
    if (hasBox && (isSelected || option.state & QStyle::State_MouseOver))
        CheckBoxes::Paint(*painter, CheckBoxOf(cell), option, isSelected);
    painter->setFont(option.font);
    painter->setPen(Qt::black);
    bool const isClassic = IsClassicExplorer();
    bool const isActive = option.state & QStyle::State_Active;
    if (now.isBeside) {
        QRect const beside(icon.right() + 6, cell.y(), cell.right() - icon.right() - 8, cell.height());
        if (isClassic) {
            int const high = m_size == VistaIcons::Size::Small ? lineHeight + 2 : beside.height() - 10;
            painter->setPen(DrawClassicSelection(*painter, QRect(beside.x() - 2, beside.y() + (beside.height() - high) / 2, std::min(beside.width(), metrics.horizontalAdvance(lines.first()) + 5), high), isSelected, isActive));
        }
        if (m_size == VistaIcons::Size::Small) {
            painter->drawText(beside, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, lines.first());
            return;
        }
        // The type and the size below the name
        QStringList below { index.siblingAtColumn(FileModel::Type).data().toString() };
        if (auto const size = index.siblingAtColumn(FileModel::Size).data().toString(); !size.isEmpty())
            below << size;
        int y = cell.y() + (cell.height() - (1 + int(below.size())) * lineHeight) / 2;
        painter->drawText(QRect(beside.x(), y, beside.width(), lineHeight), Qt::AlignLeft | Qt::AlignVCenter, lines.first());
        if (!isClassic)
            painter->setPen(QColor(109, 109, 109));
        for (auto const& line : below)
            painter->drawText(QRect(beside.x(), y += lineHeight, beside.width(), lineHeight), Qt::AlignLeft | Qt::AlignVCenter, metrics.elidedText(line, Qt::ElideRight, beside.width()));
        return;
    }
    int y = icon.bottom() + 5;
    if (isClassic) {
        int widest = 0;
        for (auto const& line : lines)
            widest = std::max(widest, metrics.horizontalAdvance(line));
        painter->setPen(DrawClassicSelection(*painter, QRect(cell.x() + (cell.width() - widest) / 2 - 2, y, widest + 4, int(lines.size()) * lineHeight), isSelected, isActive));
    }
    for (auto const& line : lines) {
        painter->drawText(QRect(cell.x(), y, cell.width(), lineHeight), Qt::AlignHCenter | Qt::AlignVCenter | Qt::TextSingleLine, line);
        y += lineHeight;
    }
}

void IconCells::updateEditorGeometry(QWidget* editor, QStyleOptionViewItem const& option, QModelIndex const&) const
{
    auto const& now = Now();
    int const height = editor->sizeHint().height();
    if (now.isBeside)
        editor->setGeometry(option.rect.x() + now.icon + 8 + (CheckBoxes::AreOn() && m_size == VistaIcons::Size::Small ? CheckBoxes::Space : 0), option.rect.y() + (m_size == VistaIcons::Size::Small ? 0 : 6), now.cell.width() - now.icon - 10, m_size == VistaIcons::Size::Small ? now.cell.height() : height);
    else
        editor->setGeometry(option.rect.x(), option.rect.y() + now.icon + 8, now.cell.width(), height);
}

static void PaintPhoto(QPainter&, QRect const& area, QPixmap const&, bool isPale);

void IconCells::PaintIcon(QPainter& painter, QRect const& area, QModelIndex const& index) const
{
    bool const isPale = index.data(IconDelegate::PaleRole).toBool();
    // Others may stand between the files and this, which filter them.
    if (auto const path = index.siblingAtColumn(0).data(QFileSystemModel::FilePathRole).toString(); !path.isEmpty() && area.width() >= 48) {
        if (QFileInfo const file(path); Thumbnails::IsPicture(file)) {
            if (auto const picture = m_thumbnails.For(file); !picture.isNull()) {
                PaintPhoto(painter, area, picture, isPale);
                return;
            }
        }
    }
    index.data(Qt::DecorationRole).value<QIcon>().paint(&painter, area);
}

// With a white edge and a shadow
static void PaintPhoto(QPainter& painter, QRect const& area, QPixmap const& picture, bool isPale)
{
    int const edge = area.width() > 60 ? 3 : 2;
    auto const size = picture.size().scaled(area.size() - QSize(2 * edge + 2, 2 * edge + 2), Qt::KeepAspectRatio).boundedTo(picture.size());
    QRect place({}, size + QSize(2 * edge, 2 * edge));
    place.moveCenter(area.center());
    painter.save();
    if (isPale)
        painter.setOpacity(0.5);
    painter.fillRect(place.adjusted(1, 1, 2, 2), QColor(0, 0, 0, 26));
    painter.fillRect(place.adjusted(1, 1, 1, 1), QColor(0, 0, 0, 40));
    painter.fillRect(place, Qt::white);
    painter.setPen(QColor(178, 184, 188));
    painter.drawRect(place.adjusted(0, 0, -1, -1));
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.drawPixmap(place.adjusted(edge, edge, -edge, -edge), picture);
    painter.restore();
}

VistaIcons::VistaIcons(QWidget* parent)
    : QListView(parent)
    , m_delegate(new IconCells(*this))
{
    setItemDelegate(m_delegate);
    setViewMode(IconMode);
    setResizeMode(Adjust);
    setMovement(Snap);
    setUniformItemSizes(true);
    setSelectionRectVisible(true);
    setVerticalScrollMode(ScrollPerPixel);
    setMouseTracking(true);
    viewport()->setAttribute(Qt::WA_Hover);
    CheckBoxes::Add(*this);
    SetSize(Size::Large);
}

void VistaIcons::SetSize(Size size)
{
    m_delegate->Set(size);
    auto const& now = m_delegate->Now();
    setIconSize({ now.icon, now.icon });
    setGridSize(now.cell);
    verticalScrollBar()->setSingleStep(std::max(20, now.cell.height() / 3));
    scheduleDelayedItemsLayout();
    viewport()->update();
}

// VistaTree

static constexpr int Step = 10;    // each level is so far to the right
static constexpr int TreeLeft = 4; // before the arrow of the first
static constexpr int ArrowSize = 16;

VistaTree::VistaTree(QWidget* parent)
    : QTreeView(parent)
{
    setMouseTracking(true);
    setIndentation(0); // it is drawn here
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    class Rows final : public QStyledItemDelegate {
    public:
        using QStyledItemDelegate::QStyledItemDelegate;
        QSize sizeHint(QStyleOptionViewItem const& option, QModelIndex const& index) const override { return { QStyledItemDelegate::sizeHint(option, index).width() + 160, 19 }; }
    };
    setItemDelegate(new Rows(this));
}

int VistaTree::DepthOf(QModelIndex const& index) const
{
    int depth = 0;
    for (auto parent = index.parent(); parent.isValid(); parent = parent.parent())
        ++depth;
    return depth;
}

QRect VistaTree::ArrowOf(QModelIndex const& index) const
{
    auto const row = visualRect(index);
    return { TreeLeft + DepthOf(index) * Step - horizontalOffset(), row.y() + (row.height() - ArrowSize) / 2, ArrowSize, ArrowSize };
}

void VistaTree::drawRow(QPainter* painter, QStyleOptionViewItem const& option, QModelIndex const& index) const
{
    auto const arrow = ArrowOf(index);
    bool const isSelected = selectionModel()->isSelected(index);
    bool const isHovered = m_hovered == index;
    auto const text = index.data().toString();
    int const left = arrow.right() - 1;
    int const width = fontMetrics().horizontalAdvance(text);
    QRect const area(left, option.rect.y(), 24 + width + 6, option.rect.height());
    bool const isClassic = IsClassicExplorer();
    painter->setPen(Qt::black);
    if (isClassic)
        painter->setPen(DrawClassicSelection(*painter, area.adjusted(20, 0, 0, 0), isSelected, hasFocus()));
    else if (isSelected || isHovered)
        DrawVistaSelection(*painter, area, isSelected, isHovered, hasFocus());
    QtCanvas canvas(*painter);
    auto const* skin = ThemeWatcher::Instance().Current().GetSkin();
    if (!skin && m_isOver && model()->hasChildren(index)) {
        // A small triangle, which points down while it is open
        QPointF const middle = QRectF(arrow).center();
        QPolygonF const triangle = isExpanded(index) ? QPolygonF { middle + QPointF(-3, 3), middle + QPointF(3, 3), middle + QPointF(3, -3) } : QPolygonF { middle + QPointF(-2, -4), middle + QPointF(2, 0), middle + QPointF(-2, 4) };
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        painter->setBrush(isExpanded(index) ? painter->pen().color() : QColor(Qt::transparent));
        painter->setPen(ToQColor(ThemeWatcher::Instance().Current()[ColorRole::WindowText]));
        painter->drawPolygon(triangle);
        painter->restore();
    }
    if (skin && m_isOver && model()->hasChildren(index)) {
        auto const at = mapFromGlobal(QCursor::pos());
        bool const isHot = arrow.contains(at);
        skin->Draw(canvas, FromQRect(arrow), isHot ? "explorer::treeview.hotglyph" : "explorer::treeview.glyph", isExpanded(index) ? 1 : 0);
    }
    index.data(Qt::DecorationRole).value<QIcon>().paint(painter, left + 3, option.rect.y() + (option.rect.height() - 16) / 2, 16, 16);
    painter->drawText(QRect(left + 23, option.rect.y(), width + 8, option.rect.height()), Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, text);
}

bool VistaTree::Toggle(QPoint at)
{
    auto const index = indexAt(at);
    if (!index.isValid() || !ArrowOf(index).contains(at) || !model()->hasChildren(index))
        return false;
    setExpanded(index, !isExpanded(index));
    return true;
}

void VistaTree::mousePressEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton && Toggle(event->position().toPoint()))
        return;
    QTreeView::mousePressEvent(event);
}

void VistaTree::mouseDoubleClickEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton && Toggle(event->position().toPoint()))
        return;
    QTreeView::mouseDoubleClickEvent(event);
}

void VistaTree::mouseMoveEvent(QMouseEvent* event)
{
    m_hovered = indexAt(event->position().toPoint());
    viewport()->update();
    QTreeView::mouseMoveEvent(event);
}

void VistaTree::enterEvent(QEnterEvent* event)
{
    m_isOver = true;
    viewport()->update();
    QTreeView::enterEvent(event);
}

void VistaTree::leaveEvent(QEvent* event)
{
    m_isOver = false;
    m_hovered = QModelIndex();
    viewport()->update();
    QTreeView::leaveEvent(event);
}

}
