// SPDX-License-Identifier: BSD-2-Clause
#include "IconDelegate.h"

#include <LibVitre32QtTheme/QtCanvas.h>
#include <LibVitre32QtTheme/ThemeWatcher.h>

#include <QApplication>
#include <QIcon>
#include <QPainter>

namespace Vitre32 {

static constexpr int s_iconTop = 8;
static constexpr int s_labelTop = 43;
static constexpr auto s_flags = Qt::AlignHCenter | Qt::AlignTop | Qt::TextWrapAnywhere | Qt::TextWordWrap;

static QRect TextArea(QRect const& cell) { return { cell.x() + 2, cell.y() + s_labelTop, IconDelegate::CellSize - 4, IconDelegate::CellSize - s_labelTop }; }

// At most two lines
static QString Shortened(QRect const& area, QFontMetrics const& metrics, QString text)
{
    while (text.size() > 1 && metrics.boundingRect(area, int(s_flags), text).height() > 2 * metrics.height())
        text = text.chopped(text.endsWith(QChar(0x2026)) ? 2 : 1) + QChar(0x2026);
    return text;
}

QRect IconDelegate::IconArea(QRect const& cell) { return { cell.x() + (CellSize - IconSize) / 2, cell.y() + s_iconTop, IconSize, IconSize }; }

QRect IconDelegate::LabelArea(QRect const& cell, QFontMetrics const& metrics, QString const& text)
{
    auto const area = TextArea(cell);
    return metrics.boundingRect(area, int(s_flags), Shortened(area, metrics, text)).adjusted(-2, -1, 2, 1);
}

void IconDelegate::paint(QPainter* painter, QStyleOptionViewItem const& option, QModelIndex const& index) const
{
    auto const& theme = ThemeWatcher::Instance().Current();
    bool const selected = option.state & QStyle::State_Selected;
    auto const icon = IconArea(option.rect);
    auto const image = index.data(Qt::DecorationRole).value<QIcon>();
    if (!selected && (option.state & QStyle::State_MouseOver)) {
        auto const pixmap = Brightened(image.pixmap(icon.size(), painter->device()->devicePixelRatio()));
        auto const size = pixmap.deviceIndependentSize().toSize();
        painter->drawPixmap(icon.topLeft() + QPoint((IconSize - size.width()) / 2, (IconSize - size.height()) / 2), pixmap);
    } else {
        image.paint(painter, icon, Qt::AlignCenter, selected ? QIcon::Selected : QIcon::Normal);
    }

    auto const area = TextArea(option.rect);
    auto const shown = Shortened(area, option.fontMetrics, index.data(Qt::DisplayRole).toString());
    auto const bounds = option.fontMetrics.boundingRect(area, int(s_flags), shown).adjusted(-2, -1, 2, 1);
    if (selected)
        painter->fillRect(bounds, option.palette.brush(QPalette::Highlight));
    if (option.state & QStyle::State_HasFocus) {
        QStyleOptionFocusRect focus;
        focus.QStyleOption::operator=(option);
        focus.rect = bounds;
        auto const* style = option.widget ? option.widget->style() : QApplication::style();
        style->drawPrimitive(QStyle::PE_FrameFocusRect, &focus, painter, option.widget);
    }
    if (m_onDesktop && !selected) {
        painter->setPen(Qt::black);
        painter->drawText(area.translated(1, 1), int(s_flags), shown);
    }
    auto const plain = m_onDesktop ? QColor(Qt::white) : ToQColor(theme[ColorRole::BaseText]);
    painter->setPen(selected ? ToQColor(theme[ColorRole::SelectionText]) : plain);
    painter->drawText(area, int(s_flags), shown);
}

void IconDelegate::updateEditorGeometry(QWidget* editor, QStyleOptionViewItem const& option, QModelIndex const&) const
{
    editor->setGeometry(option.rect.x(), option.rect.y() + s_labelTop - 3, CellSize, editor->sizeHint().height());
}

}
