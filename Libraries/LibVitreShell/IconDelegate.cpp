// SPDX-License-Identifier: BSD-2-Clause
#include "IconDelegate.h"

#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>

#include <QApplication>
#include <QIcon>
#include <QPainter>

namespace Vitre {

static constexpr int s_iconTop = 2;
static constexpr int s_labelTop = 38;
static constexpr int s_labelMargin = 2;

// Whole words, on at most two lines.
static QStringList Lines(QFontMetrics const& metrics, QString const& text)
{
    static constexpr int width = IconDelegate::CellSize - 2 * s_labelMargin;
    if (metrics.horizontalAdvance(text) <= width)
        return { text };
    qsizetype end = -1;
    for (qsizetype i = text.indexOf(QLatin1Char(' ')); i >= 0; i = text.indexOf(QLatin1Char(' '), i + 1)) {
        if (metrics.horizontalAdvance(text.left(i)) > width)
            break;
        end = i;
    }
    if (end <= 0)
        return { metrics.elidedText(text, Qt::ElideRight, width) };
    return { text.left(end), metrics.elidedText(text.mid(end + 1), Qt::ElideRight, width) };
}

static QRect AreaOf(QRect const& cell, QFontMetrics const& metrics, QStringList const& lines)
{
    int width = 0;
    for (auto const& line : lines)
        width = std::max(width, metrics.horizontalAdvance(line));
    return { cell.x() + (IconDelegate::CellSize - width) / 2 - 2, cell.y() + s_labelTop - 1, width + 4, int(lines.size()) * metrics.height() + 2 };
}

static void DrawLines(QPainter& painter, QRect const& area, QStringList const& lines)
{
    int y = area.y() + 1;
    for (auto const& line : lines) {
        painter.drawText(QRect(area.x() - 20, y, area.width() + 40, painter.fontMetrics().height()), Qt::AlignHCenter | Qt::AlignTop | Qt::TextSingleLine, line);
        y += painter.fontMetrics().height();
    }
}

QRect IconDelegate::IconArea(QRect const& cell) { return { cell.x() + (CellSize - IconSize) / 2, cell.y() + s_iconTop, IconSize, IconSize }; }

QRect IconDelegate::LabelArea(QRect const& cell, QFontMetrics const& metrics, QString const& text) { return AreaOf(cell, metrics, Lines(metrics, text)); }

void IconDelegate::paint(QPainter* painter, QStyleOptionViewItem const& option, QModelIndex const& index) const
{
    auto const& theme = ThemeWatcher::Instance().Current();
    bool const selected = option.state & QStyle::State_Selected;
    auto const icon = IconArea(option.rect);
    auto const image = index.data(Qt::DecorationRole).value<QIcon>();
    if (selected && !index.data(PaleRole).toBool()) {
        // Half of the selection's color, as ImageList_Draw() has it.
        auto pixmap = image.pixmap(icon.size(), painter->device()->devicePixelRatio());
        QPainter blend(&pixmap);
        blend.setCompositionMode(QPainter::CompositionMode_SourceAtop);
        auto half = option.palette.color(QPalette::Highlight);
        half.setAlpha(128);
        blend.fillRect(pixmap.rect(), half);
        blend.end();
        auto const size = pixmap.deviceIndependentSize().toSize();
        painter->drawPixmap(icon.topLeft() + QPoint((IconSize - size.width()) / 2, (IconSize - size.height()) / 2), pixmap);
    } else {
        image.paint(painter, icon);
    }

    painter->setFont(option.font);
    auto const lines = Lines(option.fontMetrics, index.data(Qt::DisplayRole).toString());
    auto const bounds = AreaOf(option.rect, option.fontMetrics, lines);
    if (selected)
        painter->fillRect(bounds, option.palette.brush(QPalette::Highlight));
    else if (m_onDesktop && !m_shadow)
        painter->fillRect(bounds, m_background);
    if (option.state & QStyle::State_HasFocus) {
        QStyleOptionFocusRect focus;
        focus.QStyleOption::operator=(option);
        focus.rect = bounds;
        auto const* style = option.widget ? option.widget->style() : QApplication::style();
        style->drawPrimitive(QStyle::PE_FrameFocusRect, &focus, painter, option.widget);
    }
    // White or black, whichever can be read.
    auto const onDesktop = qGray(m_background.rgb()) > 160 ? QColor(Qt::black) : QColor(Qt::white);
    auto const plain = m_onDesktop ? onDesktop : ToQColor(theme[ColorRole::WindowText]);
    if (m_onDesktop && m_shadow && !selected) {
        painter->setPen(onDesktop == QColor(Qt::white) ? Qt::black : Qt::white);
        DrawLines(*painter, bounds.translated(1, 1), lines);
    }
    painter->setPen(selected ? ToQColor(theme[ColorRole::HilightText]) : plain);
    DrawLines(*painter, bounds, lines);
}

void IconDelegate::updateEditorGeometry(QWidget* editor, QStyleOptionViewItem const& option, QModelIndex const&) const
{
    editor->setGeometry(option.rect.x(), option.rect.y() + s_labelTop - 3, CellSize, editor->sizeHint().height());
}

}
