// SPDX-License-Identifier: BSD-2-Clause
#include "PaintCanvas.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>

#include <QBitmap>
#include <QHash>
#include <QMouseEvent>
#include <QPainter>
#include <QTextEdit>

#include <cmath>
#include <utility>

namespace Vitre {

static constexpr int s_steps = 50; // to undo
static constexpr qint64 s_undoBytes = 512ll * 1024 * 1024;

PaintCanvas::PaintCanvas(QWidget* parent)
    : QWidget(parent)
{
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    m_font = font();
    m_spray.setInterval(20);
    connect(&m_spray, &QTimer::timeout, this, [this] {
        Drawing::Spray(m_picture, m_last, m_right ? m_background : m_foreground, m_options.spray);
        update();
    });
    m_ants.setInterval(200);
    connect(&m_ants, &QTimer::timeout, this, [this] {
        m_phase = (m_phase + 1) % 8;
        if (HasSelection())
            update();
    });
    SetPicture(Drawing::Resized({}, { 512, 384 }, Qt::white));
}

QImage PaintCanvas::Picture() const
{
    auto picture = m_picture;
    if (!m_floating.isNull())
        QPainter(&picture).drawImage(m_selection, Selection());
    return picture;
}

void PaintCanvas::SetPicture(QImage const& picture)
{
    Cancel();
    m_picture = picture.convertToFormat(QImage::Format_RGB32);
    m_undo.clear();
    m_redo.clear();
    SetModified(false);
    Refit();
    Q_EMIT Changed();
}

void PaintCanvas::Refit()
{
    resize(sizeHint());
    updateGeometry();
    update();
}

QSize PaintCanvas::sizeHint() const { return m_picture.size() * m_zoom + QSize(s_border + 6, s_border + 6); }

void PaintCanvas::Remember()
{
    m_undo.append(m_picture);
    m_redo.clear();
    qint64 bytes = 0;
    for (auto const& image : m_undo)
        bytes += image.sizeInBytes();
    while (m_undo.size() > 1 && (m_undo.size() > s_steps || bytes > s_undoBytes))
        bytes -= m_undo.takeFirst().sizeInBytes();
    SetModified(true);
    Q_EMIT Changed();
}

void PaintCanvas::SetModified(bool modified) { m_modified = modified; }

void PaintCanvas::Undo()
{
    if (m_text || HasSelection() || !m_points.isEmpty()) {
        bool const wasOnlyMarked = m_floating.isNull();
        bool const wasSelection = HasSelection();
        Cancel();
        if (!wasSelection || wasOnlyMarked) {
            Q_EMIT Changed();
            if (!wasSelection)
                return;
        }
    }
    if (m_undo.isEmpty())
        return;
    m_redo.append(m_picture);
    m_picture = m_undo.takeLast();
    SetModified(true);
    Refit();
    Q_EMIT Changed();
}

void PaintCanvas::Redo()
{
    if (m_redo.isEmpty())
        return;
    Cancel();
    m_undo.append(m_picture);
    m_picture = m_redo.takeLast();
    SetModified(true);
    Refit();
    Q_EMIT Changed();
}

void PaintCanvas::Change(QString const&, std::function<QImage(QImage const&)> const& change)
{
    Finish();
    Remember();
    m_picture = change(m_picture).convertToFormat(QImage::Format_RGB32);
    Refit();
    Q_EMIT Changed();
}

void PaintCanvas::ChangeSelected(std::function<QImage(QImage const&)> const& change)
{
    if (!HasSelection()) {
        Change({}, change);
        return;
    }
    Lift();
    m_floating = change(m_floating.convertToFormat(QImage::Format_RGB32)).convertToFormat(QImage::Format_RGB32);
    if (!m_mask.isNull())
        m_mask = change(m_mask.convertToFormat(QImage::Format_RGB32)).convertToFormat(QImage::Format_RGB32);
    m_selection.setSize(m_floating.size());
    update();
    Q_EMIT Changed();
}

void PaintCanvas::SetTool(Tool tool)
{
    if (tool == m_tool)
        return;
    Finish();
    if (m_tool != Tool::Magnifier && m_tool != Tool::Pick)
        m_before = m_tool;
    m_tool = tool;
    Q_EMIT ToolChanged(tool);
    UpdateCursor(mapFromGlobal(QCursor::pos()));
}

void PaintCanvas::OptionsChanged()
{
    if (!m_points.isEmpty() && (m_tool == Tool::Curve || m_tool == Tool::Polygon)) {
        m_preview = m_picture;
        DrawShape(m_preview, m_last);
    }
    update();
}

int PaintCanvas::ToolSize() const
{
    auto const& options = m_options;
    switch (m_tool) {
    case Tool::Pencil:
        return options.pencil;
    case Tool::Eraser:
        return options.eraser;
    case Tool::Brush:
        return options.brushSize;
    case Tool::Airbrush:
        return options.spray;
    default:
        return options.line;
    }
}

void PaintCanvas::SetToolSize(int size)
{
    size = std::clamp(size, 1, 100);
    auto& options = m_options;
    switch (m_tool) {
    case Tool::Pencil:
        options.pencil = size;
        break;
    case Tool::Eraser:
        options.eraser = size;
        break;
    case Tool::Brush:
        options.brushSize = size;
        break;
    case Tool::Airbrush:
        options.spray = size;
        break;
    default:
        options.line = size;
    }
    OptionsChanged();
    UpdateCursor(mapFromGlobal(QCursor::pos()));
    Q_EMIT SizeChanged();
}

void PaintCanvas::SetColors(QColor foreground, QColor background)
{
    m_foreground = foreground;
    m_background = background;
    if (m_text) {
        auto palette = m_text->palette();
        palette.setColor(QPalette::Text, foreground);
        palette.setColor(QPalette::Base, m_options.opaque ? background : Qt::transparent);
        m_text->setPalette(palette);
    }
    update();
}

void PaintCanvas::SetZoom(int zoom)
{
    FinishText();
    m_zoom = std::clamp(zoom, 1, 8);
    Refit();
    Q_EMIT ZoomChanged();
}

void PaintCanvas::SetGrid(bool grid)
{
    m_grid = grid;
    update();
}

QPoint PaintCanvas::ToPicture(QPoint point) const
{
    return { int(std::floor(double(point.x() - s_border) / m_zoom)), int(std::floor(double(point.y() - s_border) / m_zoom)) };
}

QRect PaintCanvas::ToWidget(QRect const& rect) const { return { rect.topLeft() * m_zoom + QPoint(s_border, s_border), rect.size() * m_zoom }; }

// The eight squares around a selection, or the three that the picture has: at
// the right, the corner and the bottom.
static QList<QRect> Handles(QRect const& around, int size)
{
    int const left = around.left() - size;
    int const middle = around.center().x() - size / 2;
    int const right = around.right() + 1;
    int const top = around.top() - size;
    int const center = around.center().y() - size / 2;
    int const bottom = around.bottom() + 1;
    QSize const s(size, size);
    return { { { left, top }, s }, { { middle, top }, s }, { { right, top }, s }, { { left, center }, s }, { { right, center }, s }, { { left, bottom }, s }, { { middle, bottom }, s }, { { right, bottom }, s } };
}

int PaintCanvas::HandleAt(QPoint point, QRect const& around, bool all) const
{
    auto const handles = Handles(ToWidget(around), s_handle);
    for (int i = 0; i < 8; ++i) {
        // Easier to hit than to see
        if ((all || i == 4 || i == 6 || i == 7) && handles[i].adjusted(-2, -2, 2, 2).contains(point))
            return i;
    }
    return -1;
}

QImage PaintCanvas::Selection() const
{
    auto image = m_floating.isNull() ? m_picture.copy(m_selection) : m_floating;
    image = image.convertToFormat(QImage::Format_ARGB32);
    for (int y = 0; y < image.height(); ++y) {
        auto* line = reinterpret_cast<QRgb*>(image.scanLine(y));
        for (int x = 0; x < image.width(); ++x) {
            if ((!m_mask.isNull() && m_mask.valid(x, y) && qGray(m_mask.pixel(x, y)) < 128) || (!m_options.opaque && (line[x] | 0xff000000) == m_background.rgb()))
                line[x] = 0;
        }
    }
    return image;
}

void PaintCanvas::SelectAll()
{
    Finish();
    SetTool(Tool::Select);
    m_selection = m_picture.rect();
    m_mask = {};
    m_ants.start();
    update();
    Q_EMIT Changed();
}

void PaintCanvas::Lift()
{
    if (!HasSelection() || !m_floating.isNull())
        return;
    Remember();
    m_floating = m_picture.copy(m_selection);
    QPainter painter(&m_picture);
    if (m_mask.isNull()) {
        painter.fillRect(m_selection, m_background);
        return;
    }
    for (int y = 0; y < m_mask.height(); ++y) {
        for (int x = 0; x < m_mask.width(); ++x) {
            if (qGray(m_mask.pixel(x, y)) >= 128)
                painter.fillRect(m_selection.x() + x, m_selection.y() + y, 1, 1, m_background);
        }
    }
}

void PaintCanvas::Drop()
{
    if (!m_floating.isNull()) {
        auto const image = Selection();
        QPainter(&m_picture).drawImage(m_selection.topLeft(), image);
    }
    m_floating = {};
    m_mask = {};
    m_selection = {};
    m_ants.stop();
}

void PaintCanvas::Crop()
{
    if (!HasSelection())
        return;
    auto const part = Selection();
    Finish();
    Change({}, [this, part](QImage const&) {
        auto picture = Drawing::Resized({}, part.size(), m_background); // around a free selection
        QPainter(&picture).drawImage(0, 0, part);
        return picture;
    });
}

void PaintCanvas::DeleteSelection()
{
    if (!HasSelection())
        return;
    Lift();
    m_floating = {};
    m_mask = {};
    m_selection = {};
    m_ants.stop();
    update();
    Q_EMIT Changed();
}

void PaintCanvas::Paste(QImage const& image)
{
    if (image.isNull())
        return;
    Finish();
    SetTool(Tool::Select);
    Remember();
    if (image.width() > m_picture.width() || image.height() > m_picture.height()) {
        m_picture = Drawing::Resized(m_picture, m_picture.size().expandedTo(image.size()), m_background);
        Refit();
    }
    m_floating = image.convertToFormat(QImage::Format_ARGB32);
    // What is transparent elsewhere is white here.
    QImage flat(image.size(), QImage::Format_RGB32);
    flat.fill(m_background);
    QPainter(&flat).drawImage(0, 0, m_floating);
    m_floating = flat;
    m_mask = {};
    m_selection = QRect(ToPicture(visibleRegion().boundingRect().topLeft()).x() < 0 ? QPoint(0, 0) : ToPicture(visibleRegion().boundingRect().topLeft()), image.size());
    m_ants.start();
    update();
    Q_EMIT Changed();
}

void PaintCanvas::Finish()
{
    FinishText();
    if (HasSelection())
        Drop();
    if (!m_points.isEmpty()) {
        Remember();
        if (m_tool == Tool::Polygon)
            Drawing::Polygon(m_picture, m_points, m_right ? m_background : m_foreground, m_right ? m_foreground : m_background, m_options.fill, m_options.line);
        else
            DrawShape(m_picture, m_last);
        m_points.clear();
        m_bends = 0;
    }
    m_preview = {};
    m_drag = Drag::None;
    m_spray.stop();
    Q_EMIT SizeShown({});
    update();
    Q_EMIT Changed();
}

void PaintCanvas::Cancel()
{
    if (m_text) {
        std::exchange(m_text, nullptr)->deleteLater();
        Q_EMIT TextStarted(false);
    }
    if (!m_floating.isNull() && !m_undo.isEmpty()) {
        // As if it had never been taken out
        m_picture = m_undo.takeLast();
        Refit();
    }
    m_floating = {};
    m_mask = {};
    m_selection = {};
    m_ants.stop();
    m_points.clear();
    m_bends = 0;
    m_preview = {};
    m_drag = Drag::None;
    m_spray.stop();
    Q_EMIT SizeShown({});
    update();
}

// With Shift: squares, circles and straight lines
QPoint PaintCanvas::Constrained(QPoint to) const
{
    auto const d = to - m_start;
    bool const isLine = m_tool == Tool::Line || m_tool == Tool::Curve || m_tool == Tool::Pencil || m_tool == Tool::Polygon;
    int const longest = std::max(std::abs(d.x()), std::abs(d.y()));
    if (isLine && std::abs(d.x()) > 2 * std::abs(d.y()))
        return { to.x(), m_start.y() };
    if (isLine && std::abs(d.y()) > 2 * std::abs(d.x()))
        return { m_start.x(), to.y() };
    return m_start + QPoint(d.x() < 0 ? -longest : longest, d.y() < 0 ? -longest : longest);
}

void PaintCanvas::DrawShape(QImage& image, QPoint to) const
{
    auto const line = m_right ? m_background : m_foreground;
    auto const inside = m_right ? m_foreground : m_background;
    auto const box = QRect(m_start, to).normalized();
    // normalized() leaves out what is between points that are the wrong way round.
    QRect const rect(QPoint(std::min(m_start.x(), to.x()), std::min(m_start.y(), to.y())), QPoint(std::max(m_start.x(), to.x()), std::max(m_start.y(), to.y())));
    Q_UNUSED(box);
    switch (m_tool) {
    case Tool::Line:
        Drawing::Line(image, m_start, to, line, m_options.line);
        break;
    case Tool::Rectangle:
        Drawing::Rectangle(image, rect, line, inside, m_options.fill, m_options.line);
        break;
    case Tool::Ellipse:
        Drawing::Ellipse(image, rect, line, inside, m_options.fill, m_options.line);
        break;
    case Tool::RoundedRectangle:
        Drawing::RoundedRectangle(image, rect, line, inside, m_options.fill, m_options.line);
        break;
    case Tool::Shape:
        Drawing::Polygon(image, Drawing::OtherShape(m_options.shape, rect), line, inside, m_options.fill, m_options.line);
        break;
    case Tool::Curve:
        if (m_points.size() < 2)
            Drawing::Line(image, m_start, to, line, m_options.line);
        else if (m_bends == 0)
            Drawing::Line(image, m_points[0], m_points[1], line, m_options.line);
        else
            Drawing::Curve(image, m_points[0], m_points[2], m_points[3], m_points[1], line, m_options.line);
        break;
    case Tool::Polygon: {
        for (int i = 1; i < m_points.size(); ++i)
            Drawing::Line(image, m_points[i - 1], m_points[i], line, std::max(1, m_options.line));
        if (m_drag == Drag::Draw)
            Drawing::Line(image, m_points.isEmpty() ? m_start : m_points.last(), to, line, std::max(1, m_options.line));
        break;
    }
    default:
        break;
    }
}

void PaintCanvas::PaintWith(QPoint from, QPoint to, QColor color)
{
    if (m_tool == Tool::Pencil)
        Drawing::Line(m_picture, from, to, color, m_options.pencil);
    else if (m_options.brushKind >= 4)
        Drawing::Textured(m_picture, from, to, color, Drawing::Texture(m_options.brushKind - 4), std::max(4, m_options.brushSize));
    else
        Drawing::Stroke(m_picture, from, to, color, m_options.brush, m_options.brushSize);
}

void PaintCanvas::mousePressEvent(QMouseEvent* event)
{
    auto const button = event->button();
    if (button != Qt::LeftButton && button != Qt::RightButton)
        return;
    if (m_drag != Drag::None) {
        // The other button takes back what this one is doing.
        if (m_drag == Drag::Draw && !m_undo.isEmpty() && m_preview.isNull() && m_points.isEmpty())
            m_picture = m_undo.takeLast();
        m_points.clear();
        m_bends = 0;
        m_preview = {};
        m_drag = Drag::None;
        m_spray.stop();
        update();
        return;
    }
    auto const point = ToPicture(event->pos());
    auto const color = button == Qt::RightButton ? m_background : m_foreground;
    auto const other = button == Qt::RightButton ? m_foreground : m_background;

    if (HasSelection()) {
        if (int const handle = HandleAt(event->pos(), m_selection, true); handle >= 0 && button == Qt::LeftButton) {
            Lift();
            m_handle = handle;
            m_drag = Drag::StretchSelection;
            m_start = point;
            return;
        }
        if (m_selection.contains(point) && button == Qt::LeftButton) {
            Lift();
            // With Ctrl, a copy stays.
            if (event->modifiers() & Qt::ControlModifier)
                QPainter(&m_picture).drawImage(m_selection.topLeft(), Selection());
            m_drag = Drag::Move;
            m_start = point - m_selection.topLeft();
            return;
        }
        if (button == Qt::RightButton && m_selection.contains(point))
            return; // the menu
        Drop();
        Q_EMIT Changed();
        update();
    }
    if (int const handle = HandleAt(event->pos(), m_picture.rect(), false); handle >= 0 && button == Qt::LeftButton) {
        Finish();
        m_drag = Drag::Resize;
        m_handle = handle;
        m_newSize = m_picture.size();
        return;
    }
    if (m_text) {
        FinishText();
        return;
    }
    m_right = button == Qt::RightButton;

    switch (m_tool) {
    case Tool::FreeSelect:
        m_points = QPolygon { point };
        m_drag = Drag::Select;
        m_start = point;
        break;
    case Tool::Select:
    case Tool::Text:
        m_drag = Drag::Select;
        m_start = m_last = point;
        break;
    case Tool::Fill:
        if (m_picture.rect().contains(point)) {
            Remember();
            Drawing::Flood(m_picture, point, color);
        }
        break;
    case Tool::Pick:
        if (m_picture.rect().contains(point)) {
            Q_EMIT ColorPicked(m_picture.pixelColor(point), !m_right);
            SetTool(m_before);
        }
        break;
    case Tool::Magnifier:
        SetZoom(m_zoom == 1 ? 4 : 1);
        SetTool(m_before);
        break;
    case Tool::Pencil:
    case Tool::Brush:
    case Tool::Eraser:
    case Tool::Airbrush:
        Remember();
        m_drag = Drag::Draw;
        m_start = m_last = point;
        if (m_tool == Tool::Pencil)
            PaintWith(point, point, color);
        else if (m_tool == Tool::Brush)
            PaintWith(point, point, color);
        else if (m_tool == Tool::Airbrush)
            m_spray.start();
        else if (m_right) // only the foreground color is erased
            Drawing::Replace(m_picture, point, point, m_foreground, m_background, m_options.eraser);
        else
            Drawing::Stroke(m_picture, point, point, other, Drawing::Brush::Square, m_options.eraser);
        break;
    case Tool::Polygon:
        m_drag = Drag::Draw;
        if (m_points.isEmpty())
            m_points << point;
        m_start = m_points.last();
        m_last = point;
        m_preview = m_picture;
        DrawShape(m_preview, m_last);
        break;
    case Tool::Curve:
        m_drag = Drag::Draw;
        if (m_points.size() < 2) {
            m_start = point;
        } else {
            // The first one bends all of it, the second only its end.
            m_points[3] = point;
            if (m_bends == 0)
                m_points[2] = point;
            ++m_bends;
        }
        m_last = point;
        m_preview = m_picture;
        DrawShape(m_preview, m_last);
        break;
    default:
        m_drag = Drag::Draw;
        m_start = m_last = point;
        m_preview = m_picture;
        DrawShape(m_preview, point);
        break;
    }
    update();
}

void PaintCanvas::mouseMoveEvent(QMouseEvent* event)
{
    auto point = ToPicture(event->pos());
    Q_EMIT PointerMoved(m_picture.rect().contains(point) ? std::optional(point) : std::nullopt);
    if (m_drag == Drag::None) {
        UpdateCursor(event->pos());
        return;
    }
    if (event->modifiers() & Qt::ShiftModifier && (m_drag == Drag::Draw || m_drag == Drag::Select) && m_tool != Tool::FreeSelect)
        point = Constrained(point);
    auto const color = m_right ? m_background : m_foreground;

    switch (m_drag) {
    case Drag::Resize:
        if (m_handle == 4 || m_handle == 7)
            m_newSize.setWidth(std::max(1, point.x() + 1));
        if (m_handle == 6 || m_handle == 7)
            m_newSize.setHeight(std::max(1, point.y() + 1));
        Q_EMIT SizeShown(m_newSize);
        break;
    case Drag::Move:
        m_selection.moveTopLeft(point - m_start);
        // With Shift, it leaves a trail.
        if (event->modifiers() & Qt::ShiftModifier)
            QPainter(&m_picture).drawImage(m_selection.topLeft(), Selection());
        break;
    case Drag::StretchSelection: {
        auto box = m_selection;
        if (m_handle == 0 || m_handle == 3 || m_handle == 5)
            box.setLeft(std::min(point.x(), box.right()));
        if (m_handle == 2 || m_handle == 4 || m_handle == 7)
            box.setRight(std::max(point.x(), box.left()));
        if (m_handle <= 2)
            box.setTop(std::min(point.y(), box.bottom()));
        if (m_handle >= 5)
            box.setBottom(std::max(point.y(), box.top()));
        m_selection = box;
        Q_EMIT SizeShown(box.size());
        break;
    }
    case Drag::Select: {
        QPoint const inside(std::clamp(point.x(), 0, m_picture.width() - 1), std::clamp(point.y(), 0, m_picture.height() - 1));
        if (m_tool == Tool::FreeSelect)
            m_points << inside;
        m_last = inside;
        Q_EMIT SizeShown(QSize(std::abs(inside.x() - m_start.x()) + 1, std::abs(inside.y() - m_start.y()) + 1));
        break;
    }
    case Drag::Draw:
        switch (m_tool) {
        case Tool::Pencil:
            PaintWith(m_last, point, color);
            break;
        case Tool::Brush:
            PaintWith(m_last, point, color);
            break;
        case Tool::Eraser:
            if (m_right)
                Drawing::Replace(m_picture, m_last, point, m_foreground, m_background, m_options.eraser);
            else
                Drawing::Stroke(m_picture, m_last, point, m_background, Drawing::Brush::Square, m_options.eraser);
            break;
        case Tool::Airbrush:
            break;
        default:
            if (m_tool == Tool::Curve && m_points.size() >= 4) {
                m_points[3] = point;
                if (m_bends == 1)
                    m_points[2] = point;
            }
            m_preview = m_picture;
            DrawShape(m_preview, point);
            Q_EMIT SizeShown(QSize(std::abs(point.x() - m_start.x()) + 1, std::abs(point.y() - m_start.y()) + 1));
            break;
        }
        m_last = point;
        break;
    case Drag::None:
        break;
    }
    update();
}

void PaintCanvas::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() != (m_right && m_drag == Drag::Draw ? Qt::RightButton : Qt::LeftButton) && !(m_drag == Drag::Select && m_right))
        return;
    auto const drag = std::exchange(m_drag, Drag::None);
    m_spray.stop();
    Q_EMIT SizeShown({});
    switch (drag) {
    case Drag::Resize:
        if (m_newSize != m_picture.size()) {
            Remember();
            m_picture = Drawing::Resized(m_picture, m_newSize, m_background);
            Refit();
        }
        break;
    case Drag::StretchSelection:
        m_floating = m_floating.scaled(m_selection.size());
        if (!m_mask.isNull())
            m_mask = m_mask.scaled(m_selection.size());
        break;
    case Drag::Select: {
        QRect box(QPoint(std::min(m_start.x(), m_last.x()), std::min(m_start.y(), m_last.y())), QPoint(std::max(m_start.x(), m_last.x()), std::max(m_start.y(), m_last.y())));
        if (m_tool == Tool::Text) {
            m_textBox = box.width() < 8 || box.height() < 8 ? QRect(m_start, QSize(150, QFontMetrics(m_font).height() + 6)) : box;
            m_text = new QTextEdit(this);
            m_text->setAcceptRichText(false);
            m_text->setFont(m_font);
            m_text->setFrameStyle(QFrame::NoFrame);
            m_text->document()->setDocumentMargin(1);
            m_text->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
            m_text->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
            m_text->setGeometry(ToWidget(m_textBox));
            SetColors(m_foreground, m_background);
            m_text->show();
            m_text->setFocus();
            Q_EMIT TextStarted(true);
            break;
        }
        box &= m_picture.rect();
        if (m_tool == Tool::FreeSelect && m_points.size() > 2) {
            box = m_points.boundingRect() & m_picture.rect();
            m_mask = QImage(box.size(), QImage::Format_RGB32);
            m_mask.fill(Qt::black);
            QPainter painter(&m_mask);
            painter.translate(-box.topLeft());
            painter.setPen(Qt::white);
            painter.setBrush(Qt::white);
            painter.drawPolygon(m_points);
        }
        m_points.clear();
        // A click only takes the old one away.
        if (box.width() > 1 || box.height() > 1) {
            m_selection = box;
            m_ants.start();
        }
        break;
    }
    case Drag::Draw:
        if (m_tool == Tool::Polygon) {
            auto const near = m_last - m_points.first();
            if (m_points.size() > 2 && std::abs(near.x()) < 4 && std::abs(near.y()) < 4) {
                Finish();
                return;
            }
            if (m_last != m_points.last())
                m_points << m_last;
            m_preview = m_picture;
            DrawShape(m_preview, m_last);
        } else if (m_tool == Tool::Curve) {
            if (m_points.size() < 2)
                m_points = QPolygon { m_start, m_last, m_start, m_last };
            else if (m_bends >= 2)
                Finish();
        } else if (!m_preview.isNull()) {
            Remember();
            DrawShape(m_picture, m_last);
            m_preview = {};
        }
        break;
    case Drag::Move:
    case Drag::None:
        break;
    }
    update();
    Q_EMIT Changed();
}

void PaintCanvas::mouseDoubleClickEvent(QMouseEvent* event)
{
    if (m_tool == Tool::Polygon && m_points.size() > 1)
        Finish();
    else
        mousePressEvent(event);
}

void PaintCanvas::leaveEvent(QEvent*) { Q_EMIT PointerMoved({}); }

void PaintCanvas::keyPressEvent(QKeyEvent* event)
{
    if (event->key() == Qt::Key_Escape) {
        // It stays where it is, as there.
        Finish();
        return;
    }
    if (HasSelection()) {
        QPoint const step(event->key() == Qt::Key_Right ? 1 : event->key() == Qt::Key_Left ? -1 : 0, event->key() == Qt::Key_Down ? 1 : event->key() == Qt::Key_Up ? -1 : 0);
        if (!step.isNull()) {
            Lift();
            m_selection.translate(step);
            update();
            return;
        }
    }
    QWidget::keyPressEvent(event);
}

void PaintCanvas::SetTextFont(QFont const& font)
{
    m_font = font;
    if (m_text)
        m_text->setFont(font);
}

void PaintCanvas::FinishText()
{
    if (!m_text)
        return;
    auto* edit = std::exchange(m_text, nullptr);
    if (auto const text = edit->toPlainText(); !text.isEmpty()) {
        Remember();
        QPainter painter(&m_picture);
        painter.setClipRect(m_textBox);
        if (m_options.opaque)
            painter.fillRect(m_textBox, m_background);
        painter.translate(m_textBox.topLeft());
        edit->document()->setTextWidth(m_textBox.width());
        // In its color, whatever the desktop's is
        QTextCursor cursor(edit->document());
        cursor.select(QTextCursor::Document);
        QTextCharFormat format;
        format.setForeground(m_foreground);
        cursor.mergeCharFormat(format);
        edit->document()->drawContents(&painter);
    }
    edit->deleteLater();
    setFocus();
    Q_EMIT TextStarted(false);
    update();
}

// What Windows 7 has for each tool. Without its pictures, it is a cross for all of them.
QCursor PaintCanvas::PointerOf(Tool tool) const
{
    if (!XdgPaths::IsSince("7"))
        return Qt::CrossCursor;
    if (tool == Tool::Eraser) {
        // As large as what it erases, with a thin edge
        int const size = std::max(3, m_options.eraser * m_zoom);
        QPixmap picture(size, size);
        picture.fill(m_background);
        QPainter painter(&picture);
        painter.setPen(Qt::black);
        painter.drawRect(0, 0, size - 1, size - 1);
        painter.end();
        // In the middle, as the square around the point is what is erased
        return QCursor(picture, size / 2, size / 2);
    }
    char const* name = "target"; // for all shapes
    switch (tool) {
    case Tool::Pencil:
        name = "pencil";
        break;
    case Tool::Brush:
        name = "brush";
        break;
    case Tool::Airbrush:
        name = "airbrush";
        break;
    case Tool::Fill:
        name = "fill";
        break;
    case Tool::Pick:
        name = "picker";
        break;
    case Tool::Magnifier:
        name = "magnifier";
        break;
    case Tool::Text:
        name = "text";
        break;
    case Tool::Select:
    case Tool::FreeSelect:
        name = "cross";
        break;
    default:
        break;
    }
    static QHash<QByteArray, QCursor> s_known;
    if (auto const it = s_known.constFind(name); it != s_known.constEnd())
        return *it;
    QCursor pointer(Qt::CrossCursor);
    auto const file = XdgPaths::FindResource(std::string("Pointers/") + name + ".png");
    auto const list = XdgPaths::FindResource("Pointers/Pointers.ini");
    if (file && list) {
        auto const point = QString::fromStdString(ConfigFile::Load(*list).value_or(ConfigFile {}).Get("Points", name).value_or("0,0")).split(QLatin1Char(','));
        if (QPixmap const picture(QString::fromStdString(file->string())); !picture.isNull())
            pointer = QCursor(picture, point.value(0).toInt(), point.value(1).toInt());
    }
    s_known.insert(name, pointer);
    return pointer;
}

void PaintCanvas::UpdateCursor(QPoint point)
{
    static constexpr Qt::CursorShape shapes[] = { Qt::SizeFDiagCursor, Qt::SizeVerCursor, Qt::SizeBDiagCursor, Qt::SizeHorCursor, Qt::SizeHorCursor, Qt::SizeBDiagCursor, Qt::SizeVerCursor, Qt::SizeFDiagCursor };
    if (HasSelection()) {
        if (int const handle = HandleAt(point, m_selection, true); handle >= 0) {
            setCursor(shapes[handle]);
            return;
        }
        if (m_selection.contains(ToPicture(point))) {
            setCursor(Qt::SizeAllCursor);
            return;
        }
    }
    if (int const handle = HandleAt(point, m_picture.rect(), false); handle >= 0)
        setCursor(shapes[handle]);
    else if (m_picture.rect().contains(ToPicture(point)))
        setCursor(PointerOf(m_tool));
    else
        unsetCursor();
}

void PaintCanvas::paintEvent(QPaintEvent* event)
{
    QPainter painter(this);
    painter.setClipRect(event->rect());
    bool const isVista = XdgPaths::IsSince("Vista");
    if (!m_isBare)
        painter.fillRect(event->rect(), isVista ? QColor(0xc0c0c0) : QColor(0x808080));
    auto const area = ToWidget(m_picture.rect());
    painter.drawImage(area, m_preview.isNull() ? m_picture : m_preview);
    if (!m_floating.isNull())
        painter.drawImage(ToWidget(m_selection), Selection());

    if (m_grid && m_zoom >= 4) {
        painter.setPen(QColor(0xc0c0c0));
        for (int x = area.left() + m_zoom; x < area.right(); x += m_zoom)
            painter.drawLine(x, area.top(), x, area.bottom());
        for (int y = area.top() + m_zoom; y < area.bottom(); y += m_zoom)
            painter.drawLine(area.left(), y, area.right(), y);
    }
    auto const dashed = [&](auto draw) {
        painter.setBrush(Qt::NoBrush);
        painter.setPen(Qt::white);
        draw();
        QPen pen(QColor(0x0a246a));
        pen.setDashPattern({ 4, 4 });
        pen.setDashOffset(m_phase);
        painter.setPen(pen);
        draw();
    };
    auto const drawHandles = [&](QRect const& around, bool all) {
        auto const handles = Handles(ToWidget(around), s_handle);
        for (int i = 0; i < 8; ++i)
            painter.fillRect(handles[i], all || i == 4 || i == 6 || i == 7 ? (isVista ? QColor(0x3399ff) : QColor(0x0a246a)) : QColor(Qt::white));
    };
    if (HasSelection()) {
        dashed([&] { painter.drawRect(ToWidget(m_selection).adjusted(-1, -1, 0, 0)); });
        drawHandles(m_selection, true);
    } else {
        drawHandles(m_picture.rect(), false);
    }
    if (m_drag == Drag::Select) {
        if (m_tool == Tool::FreeSelect) {
            painter.setPen(Qt::black);
            painter.translate(s_border, s_border);
            painter.scale(m_zoom, m_zoom);
            painter.drawPolyline(m_points);
            painter.resetTransform();
        } else {
            QRect const box(QPoint(std::min(m_start.x(), m_last.x()), std::min(m_start.y(), m_last.y())), QPoint(std::max(m_start.x(), m_last.x()), std::max(m_start.y(), m_last.y())));
            dashed([&] { painter.drawRect(ToWidget(box).adjusted(0, 0, -1, -1)); });
        }
    }
    if (m_text)
        dashed([&] { painter.drawRect(ToWidget(m_textBox).adjusted(-1, -1, 0, 0)); });
    if (m_drag == Drag::Resize)
        dashed([&] { painter.drawRect(ToWidget({ {}, m_newSize }).adjusted(0, 0, -1, -1)); });
}

}
