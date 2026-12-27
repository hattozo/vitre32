// SPDX-License-Identifier: BSD-2-Clause
#include "ToolBox.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/Banner.h>

#include <QButtonGroup>
#include <QColorDialog>
#include <QCoreApplication>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QStyleOptionFrame>
#include <QToolButton>

#include <array>

namespace Vitre {

static constexpr struct {
    char const* name;
    char const* description;
} s_tools[] = {
    { QT_TRANSLATE_NOOP("Vitre::ToolBox", "Free-Form Select"), QT_TRANSLATE_NOOP("Vitre::ToolBox", "Selects a free-form part of the picture to move, copy, or edit.") },
    { QT_TRANSLATE_NOOP("Vitre::ToolBox", "Select"), QT_TRANSLATE_NOOP("Vitre::ToolBox", "Selects a rectangular part of the picture to move, copy, or edit.") },
    { QT_TRANSLATE_NOOP("Vitre::ToolBox", "Eraser/Color Eraser"), QT_TRANSLATE_NOOP("Vitre::ToolBox", "Erases a portion of the picture, using the selected eraser shape.") },
    { QT_TRANSLATE_NOOP("Vitre::ToolBox", "Fill With Color"), QT_TRANSLATE_NOOP("Vitre::ToolBox", "Fills an area with the current drawing color.") },
    { QT_TRANSLATE_NOOP("Vitre::ToolBox", "Pick Color"), QT_TRANSLATE_NOOP("Vitre::ToolBox", "Picks up a color from the picture for drawing.") },
    { QT_TRANSLATE_NOOP("Vitre::ToolBox", "Magnifier"), QT_TRANSLATE_NOOP("Vitre::ToolBox", "Changes the magnification.") },
    { QT_TRANSLATE_NOOP("Vitre::ToolBox", "Pencil"), QT_TRANSLATE_NOOP("Vitre::ToolBox", "Draws a free-form line one pixel wide.") },
    { QT_TRANSLATE_NOOP("Vitre::ToolBox", "Brush"), QT_TRANSLATE_NOOP("Vitre::ToolBox", "Draws using a brush with the selected shape and size.") },
    { QT_TRANSLATE_NOOP("Vitre::ToolBox", "Airbrush"), QT_TRANSLATE_NOOP("Vitre::ToolBox", "Draws using an airbrush of the selected size.") },
    { QT_TRANSLATE_NOOP("Vitre::ToolBox", "Text"), QT_TRANSLATE_NOOP("Vitre::ToolBox", "Inserts text into the picture.") },
    { QT_TRANSLATE_NOOP("Vitre::ToolBox", "Line"), QT_TRANSLATE_NOOP("Vitre::ToolBox", "Draws a straight line with the selected line width.") },
    { QT_TRANSLATE_NOOP("Vitre::ToolBox", "Curve"), QT_TRANSLATE_NOOP("Vitre::ToolBox", "Draws a curved line with the selected line width.") },
    { QT_TRANSLATE_NOOP("Vitre::ToolBox", "Rectangle"), QT_TRANSLATE_NOOP("Vitre::ToolBox", "Draws a rectangle with the selected fill style.") },
    { QT_TRANSLATE_NOOP("Vitre::ToolBox", "Polygon"), QT_TRANSLATE_NOOP("Vitre::ToolBox", "Draws a polygon with the selected fill style.") },
    { QT_TRANSLATE_NOOP("Vitre::ToolBox", "Ellipse"), QT_TRANSLATE_NOOP("Vitre::ToolBox", "Draws an ellipse with the selected fill style.") },
    { QT_TRANSLATE_NOOP("Vitre::ToolBox", "Rounded Rectangle"), QT_TRANSLATE_NOOP("Vitre::ToolBox", "Draws a rounded rectangle with the selected fill style.") },
};

static QPixmap Keyed(QPixmap const& pixmap, QRgb key)
{
    auto image = pixmap.toImage().convertToFormat(QImage::Format_ARGB32);
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            if ((image.pixel(x, y) | 0xff000000) == (key | 0xff000000))
                image.setPixel(x, y, 0);
        }
    }
    return QPixmap::fromImage(image);
}

// Without the pictures of Windows
static QPixmap Drawn(Tool tool)
{
    QPixmap pixmap(16, 16);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setPen(Qt::black);
    QPen dots(Qt::black);
    dots.setStyle(Qt::DotLine);
    QColor const gray(0xc0c0c0);
    switch (tool) {
    case Tool::Shape: // only in the ribbon
    case Tool::FreeSelect:
        painter.setPen(dots);
        painter.drawPolygon(QPolygon({ { 2, 5 }, { 8, 2 }, { 13, 6 }, { 11, 13 }, { 5, 11 } }));
        break;
    case Tool::Select:
        painter.setPen(dots);
        painter.drawRect(1, 3, 13, 9);
        break;
    case Tool::Eraser:
        painter.setBrush(QColor(0xffff00));
        painter.drawPolygon(QPolygon({ { 1, 11 }, { 6, 4 }, { 14, 4 }, { 9, 11 } }));
        break;
    case Tool::Fill:
        painter.setBrush(gray);
        painter.drawPolygon(QPolygon({ { 3, 7 }, { 8, 2 }, { 13, 7 }, { 8, 12 } }));
        painter.fillRect(1, 8, 2, 5, QColor(0x008080));
        break;
    case Tool::Pick:
        painter.setPen(QPen(Qt::black, 2));
        painter.drawLine(3, 12, 9, 6);
        painter.fillRect(9, 2, 4, 4, Qt::black);
        break;
    case Tool::Magnifier:
        painter.drawEllipse(2, 2, 8, 8);
        painter.setPen(QPen(Qt::black, 2));
        painter.drawLine(10, 10, 13, 13);
        break;
    case Tool::Pencil:
        painter.setPen(QPen(QColor(0xc0a000), 3));
        painter.drawLine(5, 10, 11, 4);
        painter.setPen(QPen(Qt::black, 2));
        painter.drawLine(3, 12, 4, 11);
        break;
    case Tool::Brush:
        painter.setPen(QPen(QColor(0xc0a000), 3));
        painter.drawLine(8, 1, 8, 6);
        painter.fillRect(6, 7, 5, 7, Qt::black);
        break;
    case Tool::Airbrush:
        painter.fillRect(7, 6, 6, 8, gray);
        painter.drawRect(7, 6, 6, 8);
        for (auto const& point : { QPoint(2, 3), { 4, 5 }, { 1, 6 }, { 4, 2 }, { 2, 8 } })
            painter.drawPoint(point);
        break;
    case Tool::Text: {
        QFont font(QStringLiteral("serif"));
        font.setPixelSize(15);
        font.setBold(true);
        painter.setFont(font);
        painter.drawText(QRect(0, 0, 16, 16), Qt::AlignCenter, QStringLiteral("A"));
        break;
    }
    case Tool::Line:
        painter.drawLine(3, 3, 12, 12);
        break;
    case Tool::Curve: {
        QPainterPath path({ 5, 2 });
        path.cubicTo(16, 4, 0, 10, 10, 13);
        painter.drawPath(path);
        break;
    }
    case Tool::Rectangle:
        painter.fillRect(1, 4, 13, 8, gray);
        painter.drawRect(1, 4, 13, 8);
        break;
    case Tool::Polygon:
        painter.setBrush(gray);
        painter.drawPolygon(QPolygon({ { 5, 2 }, { 13, 2 }, { 9, 7 }, { 13, 13 }, { 2, 13 } }));
        break;
    case Tool::Ellipse:
        painter.setBrush(gray);
        painter.drawEllipse(1, 4, 13, 8);
        break;
    case Tool::RoundedRectangle:
        painter.setBrush(gray);
        painter.drawRoundedRect(1, 4, 13, 8, 3, 3);
        break;
    }
    return pixmap;
}

ToolBox::ToolBox(PaintCanvas& canvas)
    : m_tools(new QButtonGroup(this))
{
    // As measured: buttons of 25 pixels in two columns, and the box below.
    setFixedWidth(56);
    auto const strip = ImportedBitmap("PaintTools");
    for (int i = 0; i < 16; ++i) {
        auto* button = new QToolButton(this);
        button->setGeometry(4 + i % 2 * 25, (XdgPaths::IsSince("Vista") ? 4 : XdgPaths::Edition() == "XP" ? 7 : 2) + i / 2 * 25, 25, 25);
        button->setIcon(strip.isNull() ? Drawn(Tool(i)) : Keyed(strip.copy(i * 16, 0, 16, 16), 0xffff0000));
        button->setIconSize({ 16, 16 });
        button->setAutoRaise(XdgPaths::Edition() != "2000");
        button->setCheckable(true);
        button->setFocusPolicy(Qt::NoFocus);
        button->setToolTip(tr(s_tools[i].name));
        button->setAccessibleName(tr(s_tools[i].name));
        button->setProperty("description", tr(s_tools[i].description));
        button->installEventFilter(this);
        m_tools->addButton(button, i);
    }
    m_tools->button(int(canvas.CurrentTool()))->setChecked(true);
    connect(m_tools, &QButtonGroup::idClicked, &canvas, [&canvas](int id) { canvas.SetTool(Tool(id)); });
    connect(&canvas, &PaintCanvas::ToolChanged, this, [this](Tool tool) {
        if (auto* button = m_tools->button(int(tool))) // not for the other shapes of Windows 7
            button->setChecked(true);
    });
    auto* options = new OptionBox(canvas);
    options->setParent(this);
    options->setGeometry(9, XdgPaths::Edition() == "XP" ? 211 : 208, 41, 66);
    setMinimumHeight(280);
}

bool ToolBox::eventFilter(QObject* object, QEvent* event)
{
    if (event->type() == QEvent::Enter)
        Q_EMIT Described(object->property("description").toString());
    else if (event->type() == QEvent::Leave)
        Q_EMIT Described({});
    return QWidget::eventFilter(object, event);
}

OptionBox::OptionBox(PaintCanvas& canvas)
    : m_canvas(canvas)
{
    setAccessibleName(tr("Settings of the tool"));
    connect(&canvas, &PaintCanvas::ToolChanged, this, qOverload<>(&QWidget::update));
    connect(&canvas, &PaintCanvas::ZoomChanged, this, qOverload<>(&QWidget::update));
}

QList<OptionBox::Choice> OptionBox::Choices() const
{
    QList<Choice> choices;
    auto& canvas = m_canvas;
    auto& options = canvas.Options();
    auto const tool = canvas.CurrentTool();
    auto const ink = [this](bool chosen) { return palette().color(chosen ? QPalette::HighlightedText : QPalette::WindowText); };

    switch (tool) {
    case Tool::Eraser:
        for (int const size : { 4, 6, 8, 10 }) {
            int const y = 2 + int(choices.size()) * 16;
            choices.append({ { 13, y, 15, 15 }, [&options, size] { options.eraser = size; }, [&options, size] { return options.eraser == size; },
                [size, ink](QPainter& painter, QRect const& area, bool chosen) { painter.fillRect(QRect(area.center() - QPoint(size / 2 - 1, size / 2 - 1), QSize(size, size)), ink(chosen)); } });
        }
        break;
    case Tool::Brush: {
        using B = Drawing::Brush;
        int number = 0;
        for (auto const& [brush, sizes] : { std::pair { B::Round, std::array { 7, 4, 1 } }, { B::Square, { 8, 5, 2 } }, { B::Slash, { 8, 5, 2 } }, { B::Backslash, { 8, 5, 2 } } }) {
            for (int const size : sizes) {
                QRect const area(3 + number % 3 * 12, 2 + number / 3 * 15, 12, 15);
                ++number;
                choices.append({ area,
                    [&options, brush = brush, size] {
                        options.brush = brush;
                        options.brushSize = size;
                    },
                    [&options, brush = brush, size] { return options.brush == brush && options.brushSize == size; },
                    [brush = brush, size, ink](QPainter& painter, QRect const& box, bool chosen) {
                        QImage image(box.size(), QImage::Format_ARGB32);
                        image.fill(Qt::transparent);
                        QPoint const center(box.width() / 2, box.height() / 2);
                        Drawing::Stroke(image, center, center, ink(chosen), brush, size);
                        if (size == 1)
                            image.setPixelColor(center, ink(chosen));
                        painter.drawImage(box, image);
                    } });
            }
        }
        break;
    }
    case Tool::Airbrush: {
        QRect const areas[] = { { 2, 4, 16, 26 }, { 19, 4, 20, 26 }, { 7, 32, 26, 28 } };
        int const radii[] = { 4, 8, 12 };
        for (int i = 0; i < 3; ++i) {
            choices.append({ areas[i], [&options, radius = radii[i]] { options.spray = radius; }, [&options, radius = radii[i]] { return options.spray == radius; },
                [radius = radii[i], ink](QPainter& painter, QRect const& area, bool chosen) {
                    painter.setPen(ink(chosen));
                    // Always the same ones
                    for (int n = 0; n < radius * 5; ++n) {
                        double const angle = n * 2.39996;
                        double const distance = radius * std::sqrt((n * 37 % 100) / 100.0) * 0.95;
                        painter.drawPoint(area.center() + QPoint(int(distance * std::cos(angle)), int(distance * std::sin(angle))));
                    }
                } });
        }
        break;
    }
    case Tool::Magnifier:
        for (int const zoom : { 1, 2, 6, 8 }) {
            int const y = 2 + int(choices.size()) * 15;
            choices.append({ { 3, y, 35, 15 },
                [&canvas, zoom] { canvas.SetZoom(zoom); }, [&canvas, zoom] { return canvas.Zoom() == zoom; },
                [zoom, ink](QPainter& painter, QRect const& area, bool chosen) {
                    painter.setPen(ink(chosen));
                    painter.drawText(area.adjusted(3, 0, 0, 0), Qt::AlignVCenter | Qt::AlignLeft, QStringLiteral("%1x").arg(zoom));
                    painter.fillRect(area.right() - 8 - zoom / 2, area.center().y() - zoom / 2, zoom, zoom, ink(chosen));
                } });
        }
        break;
    case Tool::Line:
    case Tool::Curve:
        for (int width = 1; width <= 5; ++width) {
            choices.append({ { 3, 2 + (width - 1) * 12, 35, 12 }, [&options, width] { options.line = width; }, [&options, width] { return options.line == width; },
                [width, ink](QPainter& painter, QRect const& area, bool chosen) { painter.fillRect(area.x() + 4, area.center().y() - width / 2, area.width() - 8, width, ink(chosen)); } });
        }
        break;
    case Tool::Rectangle:
    case Tool::Polygon:
    case Tool::Ellipse:
    case Tool::RoundedRectangle:
        for (auto const fill : { Drawing::Fill::Outline, Drawing::Fill::OutlineAndFill, Drawing::Fill::Solid }) {
            choices.append({ { 3, 2 + int(choices.size()) * 20, 35, 20 }, [&options, fill] { options.fill = fill; }, [&options, fill] { return options.fill == fill; },
                [fill, ink](QPainter& painter, QRect const& area, bool chosen) {
                    auto const box = area.adjusted(4, 5, -5, -6);
                    if (fill != Drawing::Fill::Outline)
                        painter.fillRect(box, QColor(0x808080));
                    if (fill != Drawing::Fill::Solid) {
                        painter.setPen(ink(chosen));
                        painter.drawRect(box);
                    }
                } });
        }
        break;
    case Tool::FreeSelect:
    case Tool::Select:
    case Tool::Text:
        for (bool const opaque : { true, false }) {
            choices.append({ { 1, opaque ? 2 : 33, 39, 29 },
                [&canvas, opaque] {
                    canvas.Options().opaque = opaque;
                    canvas.SetColors(canvas.Foreground(), canvas.Background());
                },
                [&options, opaque] { return options.opaque == opaque; },
                [opaque](QPainter& painter, QRect const& area, bool) {
                    static auto const strip = ImportedBitmap("PaintTransparency");
                    QRect const box(area.x() + 2, area.y() + 3, 35, 23);
                    if (!strip.isNull()) {
                        painter.drawPixmap(box.topLeft(), strip, QRect(opaque ? 0 : 36, 0, 36, 23));
                        return;
                    }
                    painter.fillRect(box, QColor(0xffff00));
                    painter.fillRect(box.x() + 4, box.y() + 5, 9, 13, QColor(0x0000ff));
                    if (opaque)
                        painter.fillRect(box.x() + 15, box.y() + 3, 17, 17, Qt::white);
                    painter.setBrush(QColor(0x00c000));
                    painter.setPen(Qt::black);
                    painter.drawEllipse(box.x() + 18, box.y() + 6, 11, 11);
                    painter.setBrush(Qt::NoBrush);
                } });
        }
        break;
    default:
        break;
    }
    return choices;
}

void OptionBox::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    QStyleOptionFrame frame;
    frame.initFrom(this);
    frame.lineWidth = 1;
    frame.state |= QStyle::State_Sunken;
    style()->drawPrimitive(QStyle::PE_Frame, &frame, &painter, this);
    for (auto const& choice : Choices()) {
        bool const chosen = choice.isChosen();
        if (chosen)
            painter.fillRect(choice.area, palette().color(QPalette::Highlight));
        choice.draw(painter, choice.area, chosen);
    }
}

void OptionBox::mousePressEvent(QMouseEvent* event)
{
    for (auto const& choice : Choices()) {
        if (!choice.area.contains(event->pos()))
            continue;
        choice.choose();
        m_canvas.OptionsChanged();
        update();
        return;
    }
}

ColorBox::ColorBox(PaintCanvas& canvas)
    : m_canvas(canvas)
{
    for (auto const color : IsAbove() ? std::array { 0x000000, 0x464646, 0x787878, 0x990030, 0xed1c24, 0xff7e00, 0xffc20e, 0xfff200, 0xa8e61d, 0x22b14c, 0x00b7ef, 0x4d6df3, 0x2f3699, 0x6f3198,
             0xffffff, 0xdcdcdc, 0xb4b4b4, 0x9c5a3c, 0xffa3b1, 0xe5aa7a, 0xf5e49c, 0xfff9bd, 0xd3f9bc, 0x9dbb61, 0x99d9ea, 0x709ad1, 0x546d8e, 0xb5a5d5 }
                                      : std::array { 0x000000, 0x808080, 0x800000, 0x808000, 0x008000, 0x008080, 0x000080, 0x800080, 0x808040, 0x004040, 0x0080ff, 0x004080, 0x4000ff, 0x804000,
             0xffffff, 0xc0c0c0, 0xff0000, 0xffff00, 0x00ff00, 0x00ffff, 0x0000ff, 0xff00ff, 0xffff80, 0x00ff80, 0x80ffff, 0x8080ff, 0xff0080, 0xff8040 })
        m_colors << QColor::fromRgb(QRgb(color));
    setFixedHeight(sizeHint().height());
    setAccessibleName(tr("Colors"));
    connect(&canvas, &PaintCanvas::Changed, this, qOverload<>(&QWidget::update));
}

bool ColorBox::IsAbove() { return XdgPaths::IsSince("Vista"); }
QRect ColorBox::Cell(int number) { return { (IsAbove() ? 31 : 36) + number % 14 * 16, (IsAbove() ? 7 : 4) + number / 14 * 16, 16, 16 }; }

int ColorBox::ColorAt(QPoint point) const
{
    for (int i = 0; i < m_colors.size(); ++i) {
        if (Cell(i).contains(point))
            return i;
    }
    return -1;
}

void ColorBox::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    auto const sunken = [&](QRect const& area, QColor const& color, bool raised) {
        painter.fillRect(area, color);
        painter.setPen(palette().color(raised ? QPalette::Light : QPalette::Dark));
        painter.drawLine(area.topLeft(), area.topRight());
        painter.drawLine(area.topLeft(), area.bottomLeft());
        painter.setPen(palette().color(raised ? QPalette::Dark : QPalette::Light));
        painter.drawLine(area.bottomLeft(), area.bottomRight());
        painter.drawLine(area.topRight(), area.bottomRight());
    };
    QRect const both(IsAbove() ? QPoint(0, 7) : QPoint(4, 4), QSize(31, 32));
    sunken(both, palette().color(QPalette::Window), false);
    painter.fillRect(both.adjusted(1, 1, -1, -1), QBrush(palette().color(QPalette::Light), Qt::Dense4Pattern));
    for (auto const& [corner, color] : { std::pair { both.topLeft() + QPoint(11, 11), m_canvas.Background() }, { both.topLeft() + QPoint(4, 4), m_canvas.Foreground() } }) {
        QRect const area(corner, QSize(15, 15));
        sunken(area, palette().color(QPalette::Window), true);
        painter.fillRect(area.adjusted(2, 2, -2, -2), color);
    }
    for (int i = 0; i < m_colors.size(); ++i) {
        auto const cell = Cell(i);
        if (IsAbove()) {
            painter.fillRect(cell, Qt::white);
            painter.fillRect(cell.x(), cell.y(), 16, 1, QColor(0xa0a0a0));
            painter.fillRect(cell.x(), cell.y(), 1, 16, QColor(0xa0a0a0));
            painter.fillRect(cell.adjusted(2, 2, -1, -1), m_colors[i]);
            continue;
        }
        sunken(cell, m_colors[i], false);
        painter.setPen(palette().color(QPalette::Shadow));
        painter.drawLine(cell.x() + 1, cell.y() + 1, cell.right() - 1, cell.y() + 1);
        painter.drawLine(cell.x() + 1, cell.y() + 1, cell.x() + 1, cell.bottom() - 1);
    }
}

void ColorBox::mousePressEvent(QMouseEvent* event)
{
    int const number = ColorAt(event->pos());
    if (number < 0)
        return;
    m_last = number;
    if (event->button() == Qt::LeftButton)
        m_canvas.SetColors(m_colors[number], m_canvas.Background());
    else if (event->button() == Qt::RightButton)
        m_canvas.SetColors(m_canvas.Foreground(), m_colors[number]);
    update();
}

void ColorBox::mouseDoubleClickEvent(QMouseEvent* event)
{
    if (ColorAt(event->pos()) >= 0)
        EditColor();
}

void ColorBox::EditColor()
{
    auto const color = QColorDialog::getColor(m_colors[m_last], this, tr("Edit Colors"));
    if (!color.isValid())
        return;
    m_colors[m_last] = color;
    m_canvas.SetColors(color, m_canvas.Background());
    update();
}

}
