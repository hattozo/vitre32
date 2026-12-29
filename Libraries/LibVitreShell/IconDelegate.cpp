// SPDX-License-Identifier: BSD-2-Clause
#include "IconDelegate.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>

#include <QApplication>
#include <QIcon>
#include <QPainter>
#include <QTextBoundaryFinder>

namespace Vitre {

static constexpr int s_vistaLine = 15; // from one line of a name to the next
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
        m_top = XdgPaths::IsSince("7") ? 5 : 0;
    }
}

void IconDelegate::SetCell(QSize cell) { m_cell = cell; }

void IconDelegate::SetIconSize(int size)
{
    if (!m_isVista)
        return;
    m_iconSize = size;
    m_cell = size >= 96 ? QSize(116, 162) : size <= 32 ? QSize(76, 98) : m_top ? QSize(75, 100) : QSize(80, 114);
    m_labelTop = size + 6;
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
        // Japanese and Chinese have few spaces, but may be broken nearly everywhere.
        if (std::ranges::any_of(rest, [](QChar c) { return c.unicode() >= 0x3000 && c.unicode() < 0xd7b0; })) {
            QTextBoundaryFinder places(QTextBoundaryFinder::Line, rest);
            for (auto i = places.toNextBoundary(); i > 0 && i < rest.size() && metrics.horizontalAdvance(rest.left(i).trimmed()) <= width; i = places.toNextBoundary())
                end = std::max(end, i);
        }
        if (end <= 0)
            break;
        lines << rest.left(end).trimmed();
        rest = rest.mid(rest[end] == QLatin1Char(' ') ? end + 1 : end);
    }
    lines << metrics.elidedText(rest, Qt::ElideRight, width);
    return lines;
}

QRect IconDelegate::AreaOf(QRect const& cell, QFontMetrics const& metrics, QStringList const& lines) const
{
    int width = 0;
    for (auto const& line : lines)
        width = std::max(width, metrics.horizontalAdvance(line));
    return { cell.x() + (m_cell.width() - width) / 2 - 2, cell.y() + m_top + m_labelTop - 1, width + 4, int(lines.size()) * metrics.height() + 2 };
}

QRect IconDelegate::MarkedArea(QRect const& cell, QFontMetrics const& metrics, QString const& text, bool selected) const
{
    return { cell.x(), cell.y() + m_top, m_cell.width(), m_labelTop + int(Lines(metrics, text, selected).size()) * s_vistaLine + 1 };
}

static void DrawLines(QPainter& painter, QRect const& area, QStringList const& lines)
{
    int y = area.y() + 1;
    for (auto const& line : lines) {
        painter.drawText(QRect(area.x() - 20, y, area.width() + 40, painter.fontMetrics().height()), Qt::AlignHCenter | Qt::AlignTop | Qt::TextSingleLine, line);
        y += painter.fontMetrics().height();
    }
}

QRect IconDelegate::IconArea(QRect const& cell) const { return { cell.x() + (m_cell.width() - m_iconSize) / 2, cell.y() + m_top + s_iconTop, m_iconSize, m_iconSize }; }

QRect IconDelegate::LabelArea(QRect const& cell, QFontMetrics const& metrics, QString const& text, bool selected) const { return AreaOf(cell, metrics, Lines(metrics, text, selected && m_isVista)); }

// Measured in both. Windows Vista: all pixels that the letters touch, spread evenly over
// 5x5 others with one and a half times the strength, one pixel to the right and down.
// Windows XP: over 4x5, each of them a sixteenth, with letters that have no soft edges.
static void DrawShadow(QPainter& painter, QPoint at, QString const& text, QFont const& font)
{
    static constexpr int room = 4;
    static constexpr int before = 3;
    static constexpr int after = 1;
    bool const isVista = XdgPaths::IsSince("Vista");
    int const left = isVista ? before : before - 1;
    QFontMetrics const metrics(font);
    qreal const scale = painter.device()->devicePixelRatio();
    int const by = std::max(1, qRound(scale));
    QSize const size((QSizeF(metrics.horizontalAdvance(text) + 2 * room, metrics.height() + 2 * room) * scale).toSize());
    if (text.isEmpty() || size.isEmpty())
        return;
    QImage letters(size, QImage::Format_ARGB32_Premultiplied);
    letters.setDevicePixelRatio(scale);
    letters.fill(Qt::transparent);
    QPainter first(&letters);
    first.setFont(font);
    first.setPen(Qt::black);
    first.drawText(room, room + metrics.ascent(), text);
    first.end();
    // The colors of ClearType reach a little further than these gray letters.
    auto const alphaAt = [&](int x, int y) { return x < 0 || y < 0 || x >= size.width() || y >= size.height() ? 0 : qAlpha(reinterpret_cast<QRgb const*>(letters.constScanLine(y))[x]); };
    auto const touches = [&](int x, int y) { return !isVista ? alphaAt(x, y) > 100 : alphaAt(x, y) > 0 || alphaAt(x - 1, y) > 150 || alphaAt(x + 1, y) > 150; };
    QImage shadow(size, QImage::Format_ARGB32_Premultiplied);
    shadow.setDevicePixelRatio(scale);
    for (int y = 0; y < size.height(); ++y) {
        auto* row = reinterpret_cast<QRgb*>(shadow.scanLine(y));
        for (int x = 0; x < size.width(); ++x) {
            int count = 0;
            int all = 0;
            for (int dy = -(before * by); dy <= after * by; ++dy) {
                for (int dx = -(left * by); dx <= after * by; ++dx, ++all)
                    count += touches(x + dx, y + dy);
            }
            int const alpha = isVista ? count * 255 * 3 / 2 / all : (count * 158 * 20 / all - (count > 0 ? 16 : 0)) / 10;
            row[x] = qRgba(0, 0, 0, std::clamp(alpha, 0, 255));
        }
    }
    painter.drawImage(at - QPoint(room, room + metrics.ascent()), shadow);
}

// With what the visual style has for selected files, behind the icon and all of the name
void IconDelegate::PaintLikeVista(QPainter& painter, QStyleOptionViewItem const& option, QModelIndex const& index) const
{
    bool const selected = option.state & QStyle::State_Selected;
    bool const hovered = option.state & QStyle::State_MouseOver;
    auto const lines = Lines(option.fontMetrics, index.data(Qt::DisplayRole).toString(), selected);
    if (auto const* skin = ThemeWatcher::Instance().Current().GetSkin(); skin && (selected || hovered)) {
        auto const* part = selected && hovered ? "explorer::listview.listitem(hotselected)"
            : hovered                          ? "explorer::listview.listitem(hot)"
            : option.state & QStyle::State_Active ? "explorer::listview.listitem(selected)"
                                                  : "explorer::listview.listitem(selectednotfocus)";
        QtCanvas canvas(painter);
        skin->Draw(canvas, FromQRect(MarkedArea(option.rect, option.fontMetrics, index.data(Qt::DisplayRole).toString(), selected)), part);
    } else if (selected) {
        painter.fillRect(AreaOf(option.rect, option.fontMetrics, lines), option.palette.brush(QPalette::Highlight));
    }
    index.data(Qt::DecorationRole).value<QIcon>().paint(&painter, IconArea(option.rect));
    auto const color = qGray(m_background.rgb()) > 160 && !m_shadow ? QColor(Qt::black) : QColor(Qt::white);
    int y = option.rect.y() + m_top + m_labelTop + 11; // of the baseline
    for (auto const& line : lines) {
        QPoint const at(option.rect.x() + (m_cell.width() - option.fontMetrics.horizontalAdvance(line)) / 2, y);
        if (m_shadow)
            DrawShadow(painter, at, line, option.font);
        painter.setFont(option.font);
        painter.setPen(color);
        painter.drawText(at, line);
        y += s_vistaLine;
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
    bool const isSoft = m_shadow && XdgPaths::IsSince("XP");
    auto const onDesktop = qGray(m_background.rgb()) > 160 && !isSoft ? QColor(Qt::black) : QColor(Qt::white);
    auto const plain = m_onDesktop ? onDesktop : ToQColor(theme[ColorRole::WindowText]);
    if (m_onDesktop && m_shadow && !selected) {
        if (isSoft) {
            int y = bounds.y() + 1 + option.fontMetrics.ascent();
            for (auto const& line : lines) {
                DrawShadow(*painter, { bounds.x() - 20 + (bounds.width() + 40 - option.fontMetrics.horizontalAdvance(line)) / 2, y }, line, option.font);
                y += option.fontMetrics.height();
            }
        } else {
            painter->setPen(onDesktop == QColor(Qt::white) ? Qt::black : Qt::white);
            DrawLines(*painter, bounds.translated(1, 1), lines);
        }
    }
    painter->setPen(selected ? ToQColor(theme[ColorRole::HilightText]) : plain);
    DrawLines(*painter, bounds, lines);
}

void IconDelegate::updateEditorGeometry(QWidget* editor, QStyleOptionViewItem const& option, QModelIndex const&) const
{
    editor->setGeometry(option.rect.x(), option.rect.y() + m_top + m_labelTop - 3, m_cell.width(), editor->sizeHint().height());
}

}
