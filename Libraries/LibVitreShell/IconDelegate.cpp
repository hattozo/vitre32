// SPDX-License-Identifier: BSD-2-Clause
#include "IconDelegate.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/SoftText.h>
#include <LibVitreQtTheme/ThemeWatcher.h>

#include <QApplication>
#include <QIcon>
#include <QPainter>

namespace Vitre {

static constexpr int s_iconTop = 2;
static constexpr int s_labelMargin = 2;

IconDelegate::IconDelegate(bool onDesktop, QObject* parent)
    : QStyledItemDelegate(parent)
    , m_onDesktop(onDesktop)
    , m_isVista(onDesktop && XdgPaths::IsSince("Vista"))
{
    if (m_isVista) {
        m_cell = { 80, 114 };
        m_iconSize = 48;
        m_labelTop = 54;
    }
}

// Whole words, on at most two lines, or as many as it takes.
QStringList IconDelegate::Lines(QFontMetrics const& metrics, QString const& text, bool all) const
{
    int const width = m_cell.width() - (m_isVista ? 0 : 2 * s_labelMargin);
    QStringList lines;
    auto rest = text;
    while (metrics.horizontalAdvance(rest) > width && (all || lines.isEmpty()) && lines.size() < 10) {
        qsizetype end = -1;
        for (qsizetype i = rest.indexOf(QLatin1Char(' ')); i >= 0; i = rest.indexOf(QLatin1Char(' '), i + 1)) {
            if (metrics.horizontalAdvance(rest.left(i)) > width)
                break;
            end = i;
        }
        if (end <= 0)
            break;
        lines << rest.left(end);
        rest = rest.mid(end + 1);
    }
    lines << metrics.elidedText(rest, Qt::ElideRight, width);
    return lines;
}

QRect IconDelegate::AreaOf(QRect const& cell, QFontMetrics const& metrics, QStringList const& lines) const
{
    int width = 0;
    for (auto const& line : lines)
        width = std::max(width, metrics.horizontalAdvance(line));
    return { cell.x() + (m_cell.width() - width) / 2 - 2, cell.y() + m_labelTop - 1, width + 4, int(lines.size()) * metrics.height() + 2 };
}

static void DrawLines(QPainter& painter, QRect const& area, QStringList const& lines)
{
    int y = area.y() + 1;
    for (auto const& line : lines) {
        painter.drawText(QRect(area.x() - 20, y, area.width() + 40, painter.fontMetrics().height()), Qt::AlignHCenter | Qt::AlignTop | Qt::TextSingleLine, line);
        y += painter.fontMetrics().height();
    }
}

QRect IconDelegate::IconArea(QRect const& cell) const { return { cell.x() + (m_cell.width() - m_iconSize) / 2, cell.y() + s_iconTop, m_iconSize, m_iconSize }; }

QRect IconDelegate::LabelArea(QRect const& cell, QFontMetrics const& metrics, QString const& text, bool selected) const { return AreaOf(cell, metrics, Lines(metrics, text, selected && m_isVista)); }

// With what the visual style has for selected files, behind the icon and all of the name
void IconDelegate::PaintLikeVista(QPainter& painter, QStyleOptionViewItem const& option, QModelIndex const& index) const
{
    bool const selected = option.state & QStyle::State_Selected;
    bool const hovered = option.state & QStyle::State_MouseOver;
    auto const lines = Lines(option.fontMetrics, index.data(Qt::DisplayRole).toString(), selected);
    static constexpr int lineHeight = 15;
    if (auto const* skin = ThemeWatcher::Instance().Current().GetSkin(); skin && (selected || hovered)) {
        auto const* part = selected && hovered ? "explorer::listview.listitem(hotselected)"
            : hovered                          ? "explorer::listview.listitem(hot)"
            : option.state & QStyle::State_Active ? "explorer::listview.listitem(selected)"
                                                  : "explorer::listview.listitem(selectednotfocus)";
        QtCanvas canvas(painter);
        skin->Draw(canvas, { option.rect.x(), option.rect.y(), m_cell.width(), m_labelTop + int(lines.size()) * lineHeight + 1 }, part);
    } else if (selected) {
        painter.fillRect(AreaOf(option.rect, option.fontMetrics, lines), option.palette.brush(QPalette::Highlight));
    }
    index.data(Qt::DecorationRole).value<QIcon>().paint(&painter, IconArea(option.rect));
    auto const color = qGray(m_background.rgb()) > 160 && !m_shadow ? QColor(Qt::black) : QColor(Qt::white);
    int y = option.rect.y() + m_labelTop + 11; // of the baseline
    for (auto const& line : lines) {
        QPoint const at(option.rect.x() + (m_cell.width() - option.fontMetrics.horizontalAdvance(line)) / 2, y);
        if (m_shadow) {
            DrawSoftText(painter, at, line, option.font, color, Qt::black);
        } else {
            painter.setFont(option.font);
            painter.setPen(color);
            painter.drawText(at, line);
        }
        y += lineHeight;
    }
}

void IconDelegate::paint(QPainter* painter, QStyleOptionViewItem const& option, QModelIndex const& index) const
{
    if (m_isVista) {
        PaintLikeVista(*painter, option, index);
        return;
    }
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
        painter->drawPixmap(icon.topLeft() + QPoint((m_iconSize - size.width()) / 2, (m_iconSize - size.height()) / 2), pixmap);
    } else {
        image.paint(painter, icon);
    }

    painter->setFont(option.font);
    auto const lines = Lines(option.fontMetrics, index.data(Qt::DisplayRole).toString(), false);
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
    editor->setGeometry(option.rect.x(), option.rect.y() + m_labelTop - 3, m_cell.width(), editor->sizeHint().height());
}

}
