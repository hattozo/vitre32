// SPDX-License-Identifier: BSD-2-Clause
#include "Ribbon.h"

#include <LibVitreShell/Banner.h>
#include <LibVitreShell/Places.h>

#include <QApplication>
#include <QClipboard>
#include <QFileInfo>
#include <QHelpEvent>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScrollArea>
#include <QScrollBar>
#include <QStyleOptionButton>
#include <QToolTip>
#include <QWidgetAction>

#include <algorithm>
#include <cmath>

namespace Vitre {

// All places are measured in the real one.
static constexpr int s_height = 116;
static constexpr int s_tabs = 25;
static constexpr QRect s_fileButton { 0, 2, 56, 22 };
static constexpr QRect s_tabPlaces[] = { { 58, 2, 55, 24 }, { 117, 2, 49, 24 } };
static constexpr QColor s_ink { 30, 57, 91 };

static QPixmap Picture(QString const& name)
{
    static QHash<QString, QPixmap> s_pictures;
    auto it = s_pictures.find(name);
    if (it == s_pictures.end())
        it = s_pictures.insert(name, ImportedBitmap(("Paint7/" + name.toStdString()).c_str()));
    return *it;
}

bool Ribbon::IsPossible() { return !Picture(QStringLiteral("paste")).isNull(); }

static bool IsShape(Tool tool) { return tool == Tool::Line || tool == Tool::Curve || tool == Tool::Rectangle || tool == Tool::Polygon || tool == Tool::Ellipse || tool == Tool::RoundedRectangle || tool == Tool::Shape; }

// The orange of what is chosen or below the pointer
static void PaintOrange(QPainter& painter, QRect const& area, bool isStrong, bool isWhole = true)
{
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    QLinearGradient light(area.topLeft(), area.bottomLeft());
    if (isStrong) {
        light.setColorAt(0, QColor(252, 212, 146));
        light.setColorAt(0.49, QColor(253, 201, 110));
        light.setColorAt(0.5, QColor(255, 188, 79));
        light.setColorAt(1, QColor(255, 217, 126));
    } else {
        light.setColorAt(0, QColor(254, 247, 222));
        light.setColorAt(0.49, QColor(255, 233, 172));
        light.setColorAt(0.5, QColor(255, 220, 124));
        light.setColorAt(1, QColor(255, 238, 170));
    }
    painter.setBrush(isWhole ? QBrush(light) : QBrush(Qt::NoBrush));
    painter.setPen(isStrong ? QColor(194, 146, 40) : QColor(240, 202, 88));
    painter.drawRoundedRect(QRectF(area).adjusted(0.5, 0.5, -0.5, -0.5), 2, 2);
    painter.restore();
}

static void PaintArrow(QPainter& painter, QPoint middle, bool isUseful)
{
    for (int i = 0; i < 3; ++i)
        painter.fillRect(middle.x() - 2 + i, middle.y() - 1 + i, 5 - 2 * i, 1, isUseful ? QColor(70, 90, 125) : QColor(170, 180, 195));
}

Ribbon::Ribbon(PaintCanvas& canvas, Commands commands)
    : m_canvas(canvas)
    , m_commands(std::move(commands))
    , m_own(10)
{
    setFixedHeight(s_height);
    setMinimumWidth(360);
    setMouseTracking(true);
    setAccessibleName(tr("Ribbon"));
    connect(&canvas, &PaintCanvas::ToolChanged, this, qOverload<>(&QWidget::update));
    connect(&canvas, &PaintCanvas::Changed, this, qOverload<>(&QWidget::update));
    connect(&canvas, &PaintCanvas::ZoomChanged, this, qOverload<>(&QWidget::update));
    connect(QApplication::clipboard(), &QClipboard::dataChanged, this, qOverload<>(&QWidget::update));
    Arrange();
}

void Ribbon::SetColor(QColor color, bool foreground) { Choose(color, foreground); }

void Ribbon::Choose(QColor color, bool foreground)
{
    m_canvas.SetColors(foreground ? color : m_canvas.Foreground(), foreground ? m_canvas.Background() : color);
    update();
}

int Ribbon::CurrentSize() const
{
    auto const& options = m_canvas.Options();
    switch (m_canvas.CurrentTool()) {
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

void Ribbon::SetSize(int size)
{
    auto& options = m_canvas.Options();
    switch (m_canvas.CurrentTool()) {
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
    m_canvas.OptionsChanged();
}

void Ribbon::Arrange()
{
    m_items.clear();
    m_groups.clear();
    auto const large = [this](QString const& text, QString const& icon, int middle, std::function<void()> act) -> Item& {
        int const wide = std::max(44, fontMetrics().horizontalAdvance(text.section(QLatin1Char('\n'), 0, 0)) + 8);
        m_items << Item { Kind::Large, { middle - wide / 2, 29, wide, 66 }, text, {}, icon, std::move(act) };
        return m_items.last();
    };
    auto const small = [this](QString const& icon, QString const& name, QPoint middle, std::function<void()> act, int more = 0) -> Item& {
        m_items << Item { Kind::Small, { middle.x() - 11, middle.y() - 11, 22 + more, 22 }, {}, name, icon, std::move(act) };
        return m_items.last();
    };
    if (m_tab == 1) {
        m_groups = { { tr("Zoom"), 0, 137 }, { tr("Show or hide"), 137, 229 }, { tr("Display"), 229, 341 } };
        auto& in = large(tr("Zoom\nin"), QStringLiteral("zoom-in"), 26, [this] { m_canvas.SetZoom(std::min(8, m_canvas.Zoom() * 2)); });
        in.isUseful = [this] { return m_canvas.Zoom() < 8; };
        auto& out = large(tr("Zoom\nout"), QStringLiteral("zoom-out"), 68, [this] { m_canvas.SetZoom(std::max(1, m_canvas.Zoom() / 2)); });
        out.isUseful = [this] { return m_canvas.Zoom() > 1; };
        large(tr("100\n%"), QStringLiteral("actual-size"), 110, [this] { m_canvas.SetZoom(1); });
        auto const check = [this](QString const& text, int y, bool& value, std::function<void()> act) {
            m_items << Item { Kind::Check, { 144, y - 10, 26 + fontMetrics().horizontalAdvance(text), 20 }, text, {}, {}, [&value, act = std::move(act)] {
                                 value = !value;
                                 act();
                             }, [&value] { return value; } };
        };
        check(tr("Rulers"), 40, m_rulers, [this] { Q_EMIT RulersShown(m_rulers); });
        check(tr("Gridlines"), 62, m_grid, [this] { m_canvas.SetGrid(m_grid); });
        check(tr("Status bar"), 84, m_status, [this] { Q_EMIT StatusBarShown(m_status); });
        large(tr("Full\nscreen"), QStringLiteral("full-screen"), 255, m_commands.fullScreen);
        auto& thumbnail = large(tr("Thumbnail"), QStringLiteral("thumbnail"), 306, [this] {
            m_thumbnail = !m_thumbnail;
            Q_EMIT ThumbnailShown(m_thumbnail);
        });
        thumbnail.isOn = [this] { return m_thumbnail && m_canvas.Zoom() > 1; };
        thumbnail.isUseful = [this] { return m_canvas.Zoom() > 1; };
        return;
    }
    m_groups = { { tr("Clipboard"), 0, 75 }, { tr("Image"), 75, 158 }, { tr("Tools"), 158, 238 }, { {}, 238, 295 }, { tr("Shapes"), 295, 378 }, { {}, 378, 431 }, { tr("Colors"), 431, 788 } };
    auto const hasSelection = [this] { return m_canvas.HasSelection(); };
    auto& paste = large(tr("Paste"), QStringLiteral("paste"), 27, m_commands.paste);
    paste.isSplit = true;
    paste.menu = [this](QPoint at) {
        QMenu menu;
        menu.addAction(Picture(QStringLiteral("paste")), tr("&Paste"), m_commands.paste)->setEnabled(QApplication::clipboard()->mimeData() && QApplication::clipboard()->mimeData()->hasImage());
        menu.addAction(Picture(QStringLiteral("open")), tr("Paste &from"), m_commands.pasteFrom);
        OpenMenu(menu, at);
    };
    small(QStringLiteral("cut-small"), tr("Cut"), { 58, 40 }, m_commands.cut).isUseful = hasSelection;
    small(QStringLiteral("copy-small"), tr("Copy"), { 58, 62 }, m_commands.copy).isUseful = hasSelection;

    auto& select = large(tr("Select"), QStringLiteral("select"), 102, [this] { m_canvas.SetTool(m_canvas.CurrentTool() == Tool::FreeSelect ? Tool::FreeSelect : Tool::Select); });
    select.isOn = [this] { return m_canvas.CurrentTool() == Tool::Select || m_canvas.CurrentTool() == Tool::FreeSelect; };
    select.isSplit = true;
    select.menu = [this](QPoint at) {
        QMenu menu;
        menu.addSection(tr("Selection shapes"));
        menu.addAction(Picture(QStringLiteral("select")), tr("&Rectangular selection"), [this] { m_canvas.SetTool(Tool::Select); });
        menu.addAction(Picture(QStringLiteral("free")), tr("&Free-form selection"), [this] { m_canvas.SetTool(Tool::FreeSelect); });
        menu.addSection(tr("Selection options"));
        menu.addAction(Picture(QStringLiteral("select-all")), tr("Select &all"), [this] { m_canvas.SelectAll(); });
        menu.addAction(Picture(QStringLiteral("delete")), tr("&Delete"), [this] { m_canvas.DeleteSelection(); })->setEnabled(m_canvas.HasSelection());
        auto* transparent = menu.addAction(tr("&Transparent selection"), [this] {
            m_canvas.Options().opaque = !m_canvas.Options().opaque;
            m_canvas.OptionsChanged();
        });
        transparent->setCheckable(true);
        transparent->setChecked(!m_canvas.Options().opaque);
        OpenMenu(menu, at);
    };
    small(QStringLiteral("crop-small"), tr("Crop"), { 134, 40 }, [this] { m_canvas.Crop(); }).isUseful = hasSelection;
    small(QStringLiteral("resize-small"), tr("Resize and skew"), { 134, 62 }, m_commands.resize);
    auto& rotate = small(QStringLiteral("rotate-small"), tr("Rotate or flip"), { 134, 84 }, {}, 9);
    rotate.menu = [this](QPoint at) {
        QMenu menu;
        menu.addAction(Picture(QStringLiteral("rotate-right")), tr("Rotate &right 90\u00b0"), [this] { m_commands.turn(90); });
        menu.addAction(Picture(QStringLiteral("rotate-left")), tr("Rotate &left 90\u00b0"), [this] { m_commands.turn(270); });
        menu.addAction(Picture(QStringLiteral("rotate-half")), tr("Ro&tate 180\u00b0"), [this] { m_commands.turn(180); });
        menu.addAction(Picture(QStringLiteral("flip-vertical")), tr("Flip &vertical"), [this] { m_commands.flip(false); });
        menu.addAction(Picture(QStringLiteral("flip-horizontal")), tr("Flip &horizontal"), [this] { m_commands.flip(true); });
        OpenMenu(menu, at);
    };

    struct {
        char const* icon;
        QString name;
        Tool tool;
    } const tools[] = { { "pencil-small", tr("Pencil"), Tool::Pencil }, { "fill-small", tr("Fill with color"), Tool::Fill }, { "text-small", tr("Text"), Tool::Text }, { "eraser-small", tr("Eraser"), Tool::Eraser }, { "picker-small", tr("Color picker"), Tool::Pick }, { "magnifier-small", tr("Magnifier"), Tool::Magnifier } };
    for (int i = 0; auto const& tool : tools) {
        m_items << Item { Kind::Tool, { 164 + i % 3 * 23, i < 3 ? 37 : 66, 23, 22 }, {}, tool.name, QLatin1String(tool.icon), [this, which = tool.tool] { m_canvas.SetTool(which); }, [this, which = tool.tool] { return m_canvas.CurrentTool() == which; } };
        ++i;
    }

    static constexpr int brushes = 9;
    auto const currentBrush = [this] { return m_canvas.CurrentTool() == Tool::Airbrush ? 3 : m_canvas.Options().brushKind; };
    auto const chooseBrush = [this](int index) {
        auto& options = m_canvas.Options();
        if (index != 3) {
            options.brushKind = index;
            options.brush = index == 1 ? Drawing::Brush::Slash : index == 2 ? Drawing::Brush::Backslash : Drawing::Brush::Round;
        }
        m_canvas.SetTool(index == 3 ? Tool::Airbrush : Tool::Brush);
    };
    auto& brush = large(tr("Brushes"), QStringLiteral("brush%1").arg(currentBrush() + 1), 267, [chooseBrush, currentBrush] { chooseBrush(currentBrush()); });
    brush.isOn = [this] { return m_canvas.CurrentTool() == Tool::Brush || m_canvas.CurrentTool() == Tool::Airbrush; };
    brush.isSplit = true;
    brush.menu = [this, chooseBrush, currentBrush](QPoint at) {
        QStringList icons;
        for (int i = 1; i <= brushes; ++i)
            icons << QStringLiteral("brush%1").arg(i);
        OpenGallery(at, icons, { tr("Brush"), tr("Calligraphy brush 1"), tr("Calligraphy brush 2"), tr("Airbrush"), tr("Oil brush"), tr("Crayon"), tr("Marker"), tr("Natural pencil"), tr("Watercolor brush") }, 4, 48, currentBrush(), chooseBrush);
    };

    auto const isShape = [this] { return IsShape(m_canvas.CurrentTool()); };
    auto& shapes = large(tr("Shapes"), QStringLiteral("shapes"), 321, {});
    shapes.isOn = isShape;
    shapes.menu = [this](QPoint at) {
        QStringList icons;
        // Their numbers in the program are in another order.
        for (int const i : { 1, 2, 6, 5, 4, 3, 7, 8, 9, 10, 11, 21, 20, 22, 23, 15, 16, 17, 14, 12, 13, 18, 19 })
            icons << QStringLiteral("shape%1").arg(i);
        static constexpr Tool tools[] = { Tool::Line, Tool::Curve, Tool::Ellipse, Tool::Rectangle, Tool::RoundedRectangle, Tool::Polygon };
        int chosen = m_canvas.CurrentTool() == Tool::Shape ? 6 + m_canvas.Options().shape : -1;
        for (int i = 0; i < 6; ++i) {
            if (tools[i] == m_canvas.CurrentTool())
                chosen = i;
        }
        OpenGallery(at, icons, { tr("Line"), tr("Curve"), tr("Oval"), tr("Rectangle"), tr("Rounded rectangle"), tr("Polygon"), tr("Triangle"), tr("Right triangle"), tr("Diamond"), tr("Pentagon"), tr("Hexagon"), tr("Right arrow"), tr("Left arrow"), tr("Up arrow"), tr("Down arrow"), tr("Four-point star"), tr("Five-point star"), tr("Six-point star"), tr("Rounded rectangular callout"), tr("Oval callout"), tr("Cloud callout"), tr("Heart"), tr("Lightning") }, 8, 28, chosen, [this](int index) {
            if (index >= 6)
                m_canvas.Options().shape = index - 6;
            m_canvas.SetTool(index < 6 ? tools[index] : Tool::Shape);
        });
    };
    // Whether there is a line around a shape, and something in it
    using Drawing::Fill;
    auto& outline = small(QStringLiteral("outline-small"), tr("Shape outline"), { 353, 40 }, {}, 12);
    outline.isUseful = isShape;
    outline.menu = [this](QPoint at) {
        auto& fill = m_canvas.Options().fill;
        QMenu menu;
        auto const add = [&](QString const& text, bool isLine) {
            auto* action = menu.addAction(text, [&fill, isLine, this] {
                fill = isLine ? (fill == Fill::Outline ? Fill::Outline : Fill::OutlineAndFill) : Fill::Solid;
                m_canvas.OptionsChanged();
            });
            action->setCheckable(true);
            action->setChecked(isLine == (fill != Fill::Solid));
        };
        add(tr("&No outline"), false);
        add(tr("&Solid color"), true);
        OpenMenu(menu, at);
    };
    auto& inside = small(QStringLiteral("shape-fill-small"), tr("Shape fill"), { 353, 62 }, {}, 12);
    inside.isUseful = isShape;
    inside.menu = [this](QPoint at) {
        auto& fill = m_canvas.Options().fill;
        QMenu menu;
        auto const add = [&](QString const& text, bool isFilled) {
            auto* action = menu.addAction(text, [&fill, isFilled, this] {
                fill = !isFilled ? Fill::Outline : fill == Fill::Outline ? Fill::OutlineAndFill : fill;
                m_canvas.OptionsChanged();
            });
            action->setCheckable(true);
            action->setChecked(isFilled == (fill != Fill::Outline));
        };
        add(tr("&No fill"), false);
        add(tr("&Solid color"), true);
        OpenMenu(menu, at);
    };

    auto& size = large(tr("Size"), QStringLiteral("size"), 404, {});
    size.menu = [this](QPoint at) { OpenSizes(at); };
    size.isUseful = [this] {
        auto const tool = m_canvas.CurrentTool();
        return IsShape(tool) || tool == Tool::Pencil || tool == Tool::Brush || tool == Tool::Airbrush || tool == Tool::Eraser;
    };

    for (bool const isSecond : { false, true })
        m_items << Item { Kind::Color, { isSecond ? 478 : 437, 29, 42, 66 }, isSecond ? tr("Color\n2") : tr("Color\n1"), isSecond ? tr("Color 2 (background color)") : tr("Color 1 (foreground color)"), {}, [this, isSecond] { m_second = isSecond; }, [this, isSecond] { return m_second == isSecond; } };
    static constexpr QRgb colors[] = { 0x000000, 0x7f7f7f, 0x880015, 0xed1c24, 0xff7f27, 0xfff200, 0x22b14c, 0x00a2e8, 0x3f48cc, 0xa349a4, 0xffffff, 0xc3c3c3, 0xb97a57, 0xffaec9, 0xffc90e, 0xefe4b0, 0xb5e61d, 0x99d9ea, 0x7092be, 0xc8bfe7 };
    for (int i = 0; i < 30; ++i) {
        auto const color = i < 20 ? QColor::fromRgb(colors[i]) : m_own[i - 20];
        m_items << Item { Kind::Swatch, { 522 + i % 10 * 22, 30 + i / 10 * 22, 20, 20 }, {}, color.isValid() ? color.name() : QString(), color.isValid() ? color.name() : QString(), {} };
    }
    large(tr("Edit\ncolors"), QStringLiteral("colors"), 761, [this] {
        auto const color = m_second ? m_canvas.Background() : m_canvas.Foreground();
        m_commands.editColors();
        auto const now = m_second ? m_canvas.Background() : m_canvas.Foreground();
        if (now == color)
            return;
        // It gets a place of its own.
        auto const free = std::ranges::find_if(m_own, [](QColor const& own) { return !own.isValid(); });
        if (free != m_own.end()) {
            *free = now;
        } else {
            m_own.removeFirst();
            m_own << now;
        }
        Arrange();
    });
}

void Ribbon::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.fillRect(0, 0, width(), s_tabs, QColor(223, 232, 245));
    QLinearGradient body(0, s_tabs, 0, s_height);
    body.setColorAt(0, QColor(243, 248, 254));
    body.setColorAt(0.25, QColor(232, 240, 250));
    body.setColorAt(0.6, QColor(220, 230, 245));
    body.setColorAt(1, QColor(226, 235, 247));
    painter.fillRect(0, s_tabs, width(), s_height - s_tabs, body);
    painter.fillRect(0, s_tabs, width(), 1, QColor(186, 201, 219));
    painter.fillRect(0, s_height - 1, width(), 1, QColor(165, 178, 200));
    // Tabs
    for (int i = 0; i < 2; ++i) {
        auto const& place = s_tabPlaces[i];
        if (i == m_tab || i == m_hotTab) {
            painter.setRenderHint(QPainter::Antialiasing);
            QPainterPath shape;
            QRectF const area = QRectF(place).adjusted(0.5, 0.5, -0.5, 0);
            shape.moveTo(area.bottomLeft());
            shape.lineTo(area.left(), area.top() + 2);
            shape.quadTo(area.topLeft(), area.topLeft() + QPointF(2, 0));
            shape.lineTo(area.topRight() - QPointF(2, 0));
            shape.quadTo(area.topRight(), area.topRight() + QPointF(0, 2));
            shape.lineTo(area.bottomRight());
            painter.setPen(QColor(186, 201, 219));
            painter.setBrush(i == m_tab ? QColor(251, 253, 255) : QColor(236, 243, 252));
            painter.drawPath(shape);
            painter.setRenderHint(QPainter::Antialiasing, false);
            if (i == m_tab)
                painter.fillRect(place.x() + 1, s_tabs, place.width() - 2, 1, QColor(248, 251, 255));
        }
        painter.setPen(s_ink);
        painter.drawText(place.adjusted(0, 0, 0, -1), Qt::AlignCenter, i == 0 ? tr("Home") : tr("View"));
    }
    PaintMenuButton(painter);
    // Groups
    for (auto const& group : std::as_const(m_groups)) {
        painter.fillRect(group.right, 31, 1, 77, QColor(172, 187, 209));
        painter.fillRect(group.right + 1, 31, 1, 77, QColor(247, 250, 254));
        painter.setPen(QColor(112, 128, 152));
        painter.drawText(QRect(group.left, 98, group.right - group.left, 17), Qt::AlignCenter, group.name);
    }
    if (m_tab == 0) {
        for (int const y : { 37, 66 }) {
            painter.setPen(QColor(176, 192, 213));
            painter.setBrush(QColor(247, 250, 254, 170));
            painter.drawRoundedRect(QRect(164, y, 68, 21), 2, 2);
        }
    }
    for (int i = 0; i < m_items.size(); ++i)
        PaintItem(painter, m_items[i], i == m_hot, i == m_hot && m_isPressed);
}

void Ribbon::PaintMenuButton(QPainter& painter)
{
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    QLinearGradient blue(s_fileButton.topLeft(), s_fileButton.bottomLeft());
    bool const isHot = m_hotTab == 2;
    blue.setColorAt(0, isHot ? QColor(102, 157, 222) : QColor(77, 130, 196));
    blue.setColorAt(0.49, isHot ? QColor(62, 112, 190) : QColor(42, 88, 160));
    blue.setColorAt(0.5, isHot ? QColor(40, 88, 170) : QColor(24, 62, 134));
    blue.setColorAt(1, isHot ? QColor(80, 158, 226) : QColor(48, 118, 188));
    painter.setPen(QColor(31, 72, 146));
    painter.setBrush(blue);
    painter.drawRoundedRect(QRectF(s_fileButton).adjusted(0.5, 0.5, -0.5, 0), 2, 2);
    painter.setRenderHint(QPainter::Antialiasing, false);
    // A sheet with a list
    painter.fillRect(15, 7, 14, 11, QColor(235, 243, 252));
    painter.fillRect(16, 8, 4, 9, QColor(170, 196, 228));
    for (int i = 0; i < 4; ++i)
        painter.fillRect(22, 8 + i * 2 + i / 2, 6, 1, QColor(32, 72, 146));
    for (int i = 0; i < 4; ++i)
        painter.fillRect(34 + i, 11 + i, 7 - 2 * i, 1, Qt::white);
    painter.restore();
}

void Ribbon::PaintItem(QPainter& painter, Item const& item, bool isHot, bool isPressed)
{
    bool const isUseful = !item.isUseful || item.isUseful();
    bool const isOn = item.isOn && item.isOn();
    isHot = isHot && isUseful;
    auto const& area = item.area;
    auto const draw = [&](QPixmap const& picture, QPoint at) {
        painter.setOpacity(isUseful ? 1 : 0.4);
        painter.drawPixmap(at, picture);
        painter.setOpacity(1);
    };
    if (item.kind == Kind::Swatch) {
        painter.fillRect(area, isHot ? QColor(240, 180, 60) : QColor(160, 160, 160));
        painter.fillRect(area.adjusted(1, 1, -1, -1), item.icon.isEmpty() ? QColor(220, 230, 245) : QColor(Qt::white));
        if (!item.icon.isEmpty())
            painter.fillRect(area.adjusted(2, 2, -2, -2), QColor(item.icon));
        return;
    }
    if (item.kind == Kind::Check) {
        QStyleOptionButton option;
        option.initFrom(this);
        option.rect = { area.x() + 2, area.center().y() - 6, 13, 13 };
        option.state = QStyle::State_Enabled | (isOn ? QStyle::State_On : QStyle::State_Off) | (isHot ? QStyle::State_MouseOver : QStyle::State_None);
        style()->drawPrimitive(QStyle::PE_IndicatorCheckBox, &option, &painter, this);
        painter.setPen(s_ink);
        painter.drawText(area.adjusted(22, 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter, item.text);
        return;
    }
    if (isOn || isHot) {
        PaintOrange(painter, area, isOn || isPressed);
        if (item.isSplit) {
            // Two halves that do different things
            painter.fillRect(area.x() + 1, 66, area.width() - 2, 1, isOn ? QColor(204, 158, 62) : QColor(240, 202, 88));
        }
    }
    if (item.kind == Kind::Color) {
        bool const isSecond = area.x() > 450;
        QRect const swatch = isSecond ? QRect(area.x() + 9, 36, 24, 24) : QRect(area.x() + 5, 32, 32, 32);
        painter.fillRect(swatch, QColor(130, 130, 130));
        painter.fillRect(swatch.adjusted(1, 1, -1, -1), Qt::white);
        painter.fillRect(swatch.adjusted(2, 2, -2, -2), isSecond ? m_canvas.Background() : m_canvas.Foreground());
    } else if (item.kind == Kind::Large) {
        auto const picture = Picture(item.icon);
        draw(picture, { area.center().x() - picture.width() / 2 + 1, 32 });
    } else {
        auto const picture = Picture(item.icon);
        draw(picture, { area.x() + 3, area.y() + 3 });
        if (item.menu)
            PaintArrow(painter, { area.right() - 4, area.center().y() + 1 }, isUseful);
        return;
    }
    painter.setPen(isUseful ? s_ink : QColor(141, 141, 141));
    auto const lines = item.text.split(QLatin1Char('\n'));
    for (int i = 0; i < lines.size(); ++i)
        painter.drawText(QRect(area.x() - 10, 66 + i * 13, area.width() + 20, 16), Qt::AlignCenter, lines[i]);
    if (item.menu)
        PaintArrow(painter, { area.center().x() + 1, 87 }, isUseful);
}

int Ribbon::ItemAt(QPoint point) const
{
    for (int i = 0; i < m_items.size(); ++i) {
        if (m_items[i].area.contains(point) && (!m_items[i].isUseful || m_items[i].isUseful()))
            return i;
    }
    return -1;
}

void Ribbon::mouseMoveEvent(QMouseEvent* event)
{
    auto const at = event->position().toPoint();
    int const hot = ItemAt(at);
    int const tab = s_fileButton.contains(at) ? 2 : s_tabPlaces[0].contains(at) ? 0 : s_tabPlaces[1].contains(at) ? 1 : -1;
    if (hot != m_hot || tab != m_hotTab) {
        m_hot = hot;
        m_hotTab = tab;
        update();
    }
}

void Ribbon::leaveEvent(QEvent*)
{
    m_hot = m_hotTab = -1;
    m_isPressed = false;
    update();
}

void Ribbon::mousePressEvent(QMouseEvent* event)
{
    mouseMoveEvent(event);
    if (m_hotTab == 2) {
        OpenFileMenu();
        return;
    }
    if (m_hotTab >= 0) {
        m_tab = m_hotTab;
        Arrange();
        update();
        return;
    }
    if (m_hot < 0)
        return;
    auto const item = m_items[m_hot];
    if (item.kind == Kind::Swatch) {
        if (!item.icon.isEmpty())
            Choose(QColor(item.icon), (event->button() == Qt::LeftButton) != m_second);
        return;
    }
    if (event->button() != Qt::LeftButton)
        return;
    if (item.menu && (!item.isSplit || event->position().y() >= 66)) {
        item.menu(mapToGlobal(QPoint(item.area.left(), item.area.bottom() + 1)));
        Arrange();
        m_hot = -1;
        update();
        return;
    }
    m_isPressed = true;
    update();
}

void Ribbon::mouseReleaseEvent(QMouseEvent* event)
{
    if (!std::exchange(m_isPressed, false))
        return;
    int const over = ItemAt(event->position().toPoint());
    if (over >= 0 && over == m_hot && m_items[over].act) {
        auto const act = m_items[over].act;
        act();
        Arrange();
    }
    update();
}

void Ribbon::mouseDoubleClickEvent(QMouseEvent* event) { mousePressEvent(event); }

bool Ribbon::event(QEvent* event)
{
    if (event->type() == QEvent::ToolTip) {
        auto* help = static_cast<QHelpEvent*>(event);
        int const over = ItemAt(help->pos());
        auto const text = over < 0 ? QString() : m_items[over].hint;
        text.isEmpty() ? QToolTip::hideText() : QToolTip::showText(help->globalPos(), text, this, m_items[over].area);
        return true;
    }
    return QWidget::event(event);
}

// Menus

void Ribbon::OpenMenu(QMenu& menu, QPoint at)
{
    menu.setParent(this, Qt::Popup);
    menu.exec(at);
    menu.setParent(nullptr);
}

namespace {

class GalleryView final : public QWidget {
public:
    GalleryView(QStringList icons, QStringList names, int columns, int cell, int chosen)
        : m_icons(std::move(icons))
        , m_names(std::move(names))
        , m_columns(columns)
        , m_cell(cell)
        , m_chosen(chosen)
    {
        setMouseTracking(true);
        setFixedSize(columns * cell + 6, (int(m_icons.size()) + columns - 1) / columns * cell + 6);
    }
    std::function<void(int)> clicked;

protected:
    int At(QPoint point) const
    {
        int const column = (point.x() - 3) / m_cell;
        int const index = (point.y() - 3) / m_cell * m_columns + column;
        return point.x() >= 3 && point.y() >= 3 && column < m_columns && index < m_icons.size() ? index : -1;
    }
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        for (int i = 0; i < m_icons.size(); ++i) {
            QRect const area(3 + i % m_columns * m_cell, 3 + i / m_columns * m_cell, m_cell, m_cell);
            if (i == m_chosen || i == m_hot)
                PaintOrange(painter, area.adjusted(1, 1, -1, -1), i == m_chosen);
            auto const picture = Picture(m_icons[i]);
            painter.drawPixmap(area.center() - QPoint(picture.width() / 2 - 1, picture.height() / 2 - 1), picture);
        }
    }
    void mouseMoveEvent(QMouseEvent* event) override
    {
        m_hot = At(event->position().toPoint());
        setToolTip(m_hot < 0 ? QString() : m_names.value(m_hot));
        update();
    }
    void leaveEvent(QEvent*) override
    {
        m_hot = -1;
        update();
    }
    void mouseReleaseEvent(QMouseEvent* event) override
    {
        if (int const index = At(event->position().toPoint()); index >= 0)
            clicked(index);
    }

private:
    QStringList m_icons;
    QStringList m_names;
    int m_columns;
    int m_cell;
    int m_chosen;
    int m_hot { -1 };
};

class SizeView final : public QWidget {
public:
    SizeView(QList<int> sizes, int chosen)
        : m_sizes(std::move(sizes))
        , m_chosen(chosen)
    {
        setMouseTracking(true);
        setFixedSize(160, int(m_sizes.size()) * 40 + 4);
    }
    std::function<void(int)> clicked;

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        for (int i = 0; i < m_sizes.size(); ++i) {
            QRect const area(2, 2 + i * 40, width() - 4, 40);
            if (m_sizes[i] == m_chosen || i == m_hot)
                PaintOrange(painter, area, m_sizes[i] == m_chosen);
            int const thick = std::min(m_sizes[i], 32);
            painter.fillRect(area.x() + 10, area.center().y() - thick / 2, area.width() - 20, thick, s_ink);
        }
    }
    void mouseMoveEvent(QMouseEvent* event) override
    {
        m_hot = std::clamp((int(event->position().y()) - 2) / 40, 0, int(m_sizes.size()) - 1);
        setToolTip(QStringLiteral("%1px").arg(m_sizes[m_hot]));
        update();
    }
    void mouseReleaseEvent(QMouseEvent* event) override
    {
        if (rect().contains(event->position().toPoint()))
            clicked(m_sizes[std::clamp((int(event->position().y()) - 2) / 40, 0, int(m_sizes.size()) - 1)]);
    }

private:
    QList<int> m_sizes;
    int m_chosen;
    int m_hot { -1 };
};

}

void Ribbon::OpenGallery(QPoint at, QStringList const& icons, QStringList const& names, int columns, int size, int chosen, std::function<void(int)> done)
{
    QMenu menu;
    auto* action = new QWidgetAction(&menu);
    auto* view = new GalleryView(icons, names, columns, size, chosen);
    int result = -1;
    view->clicked = [&](int index) {
        result = index;
        menu.close();
    };
    action->setDefaultWidget(view);
    menu.addAction(action);
    OpenMenu(menu, at);
    if (result >= 0)
        done(result);
}

void Ribbon::OpenSizes(QPoint at)
{
    auto const tool = m_canvas.CurrentTool();
    QList<int> const sizes = tool == Tool::Eraser ? QList<int> { 4, 6, 8, 10 } : tool == Tool::Pencil ? QList<int> { 1, 2, 3, 4 } : tool == Tool::Airbrush ? QList<int> { 4, 8, 16, 24 } : tool == Tool::Brush && m_canvas.Options().brushKind >= 4 ? QList<int> { 8, 16, 30, 40 } : QList<int> { 1, 3, 5, 8 };
    QMenu menu;
    auto* action = new QWidgetAction(&menu);
    auto* view = new SizeView(sizes, CurrentSize());
    int result = 0;
    view->clicked = [&](int size) {
        result = size;
        menu.close();
    };
    action->setDefaultWidget(view);
    menu.addAction(action);
    OpenMenu(menu, at);
    if (result)
        SetSize(result);
}

namespace {

// The menu of the blue button, with the last pictures at its right
class FileMenu final : public QWidget {
public:
    struct Entry {
        QString icon;
        QString text;
        std::function<void()> act;
        QList<std::pair<QString, std::function<void()>>> more {};
        bool isUseful { true };
        bool isLineAbove { false };
    };
    FileMenu(QWidget* parent, QList<Entry> entries, QStringList recent, std::function<void(QString const&)> open)
        : QWidget(parent, Qt::Popup)
        , m_entries(std::move(entries))
        , m_recent(std::move(recent))
        , m_open(std::move(open))
    {
        setAttribute(Qt::WA_DeleteOnClose);
        setMouseTracking(true);
        resize(520, 25 + int(m_entries.size()) * s_row + 24);
    }

protected:
    static constexpr int s_row = 44;
    static constexpr int s_left = 218;
    int Shown() const { return m_opened; } // whose commands are at the right
    int RightAt(QPoint point) const
    {
        if (point.x() < s_left || point.y() < 52)
            return -1;
        int const index = (point.y() - 52) / 24;
        return index < (m_opened >= 0 ? m_entries[m_opened].more.size() : m_recent.size()) ? index : -1;
    }
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.fillRect(rect(), QColor(223, 232, 245));
        painter.setPen(QColor(134, 154, 184));
        painter.drawRect(rect().adjusted(0, 0, -1, -1));
        int const bottom = height() - 24;
        painter.fillRect(1, 24, s_left, bottom - 24, QColor(251, 251, 252));
        painter.fillRect(s_left, 24, width() - s_left - 1, bottom - 24, QColor(240, 244, 251));
        painter.fillRect(s_left, 24, 1, bottom - 24, QColor(197, 209, 227));
        painter.fillRect(1, 24, width() - 2, 1, QColor(186, 201, 219));
        painter.fillRect(1, bottom, width() - 2, 1, QColor(186, 201, 219));
        for (int i = 0; i < m_entries.size(); ++i) {
            auto const& entry = m_entries[i];
            QRect const area(2, 25 + i * s_row, s_left - 3, s_row);
            if (i == m_hot && entry.isUseful)
                PaintOrange(painter, area, false);
            auto const picture = Picture(entry.icon);
            painter.setOpacity(entry.isUseful ? 1 : 0.4);
            painter.drawPixmap(area.x() + 6, area.y() + (s_row - picture.height()) / 2, picture);
            painter.setOpacity(1);
            painter.setPen(entry.isUseful ? s_ink : QColor(141, 141, 141));
            painter.drawText(area.adjusted(46, 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter, entry.text);
            if (!entry.more.isEmpty()) {
                for (int k = 0; k < 4; ++k)
                    painter.fillRect(area.right() - 12 + k, area.center().y() - 3 + k, 1, 7 - 2 * k, QColor(70, 90, 125));
            }
        }
        auto bold = font();
        bold.setBold(true);
        painter.setFont(bold);
        painter.setPen(QColor(70, 90, 125));
        painter.drawText(QRect(s_left + 9, 25, 260, 22), Qt::AlignLeft | Qt::AlignVCenter, m_opened >= 0 ? m_entries[m_opened].text : Ribbon::tr("Recent pictures"));
        painter.fillRect(s_left + 2, 47, width() - s_left - 5, 1, QColor(197, 209, 227));
        painter.setFont(font());
        painter.setPen(s_ink);
        int const count = int(m_opened >= 0 ? m_entries[m_opened].more.size() : m_recent.size());
        for (int i = 0; i < count; ++i) {
            QRect const area(s_left + 4, 52 + i * 24, width() - s_left - 8, 24);
            if (i == m_hotRight)
                PaintOrange(painter, area, false);
            painter.setPen(s_ink);
            auto const text = m_opened >= 0 ? m_entries[m_opened].more[i].first : QStringLiteral("%1  %2").arg(i + 1).arg(QFileInfo(m_recent[i]).fileName());
            painter.drawText(area.adjusted(8, 0, -4, 0), Qt::AlignLeft | Qt::AlignVCenter, painter.fontMetrics().elidedText(text, Qt::ElideMiddle, area.width() - 12));
        }
    }
    void mouseMoveEvent(QMouseEvent* event) override
    {
        auto const at = event->position().toPoint();
        if (at.x() < s_left) {
            int const row = (at.y() - 25) / s_row;
            m_hot = at.y() >= 25 && row < m_entries.size() ? row : -1;
            m_opened = m_hot >= 0 && !m_entries[m_hot].more.isEmpty() && m_entries[m_hot].isUseful ? m_hot : -1;
        }
        m_hotRight = RightAt(at);
        update();
    }
    void mousePressEvent(QMouseEvent* event) override
    {
        // The blue button below it closes it, too.
        if (!rect().contains(event->position().toPoint()) || QRect(0, 0, 56, 24).contains(event->position().toPoint()))
            close();
    }
    void mouseReleaseEvent(QMouseEvent* event) override
    {
        auto const at = event->position().toPoint();
        std::function<void()> act;
        if (int const right = RightAt(at); right >= 0)
            act = m_opened >= 0 ? m_entries[m_opened].more[right].second : std::function<void()>([open = m_open, path = m_recent[right]] { open(path); });
        else if (at.x() < s_left && at.y() >= 25 && m_hot >= 0 && m_entries[m_hot].isUseful)
            act = m_entries[m_hot].act;
        if (!act)
            return;
        auto* context = parentWidget();
        close();
        QMetaObject::invokeMethod(context, act, Qt::QueuedConnection);
    }
    void keyPressEvent(QKeyEvent* event) override
    {
        if (event->key() == Qt::Key_Down || event->key() == Qt::Key_Up) {
            int const step = event->key() == Qt::Key_Down ? 1 : -1;
            for (int i = 0; i < m_entries.size(); ++i) {
                m_hot = (m_hot + step + int(m_entries.size()) + (m_hot < 0 && step < 0)) % int(m_entries.size());
                if (m_entries[m_hot].isUseful)
                    break;
            }
            m_opened = m_entries[m_hot].more.isEmpty() ? -1 : m_hot;
            update();
        } else if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && m_hot >= 0 && m_entries[m_hot].act) {
            auto const act = m_entries[m_hot].act;
            auto* context = parentWidget();
            close();
            QMetaObject::invokeMethod(context, act, Qt::QueuedConnection);
        } else {
            QWidget::keyPressEvent(event); // Escape
            if (event->key() == Qt::Key_Escape)
                close();
        }
    }

private:
    QList<Entry> m_entries;
    QStringList m_recent;
    std::function<void(QString const&)> m_open;
    int m_hot { -1 };
    int m_hotRight { -1 };
    int m_opened { -1 };
};

}

void Ribbon::OpenFileMenu()
{
    QStringList recent;
    for (auto const& path : RecentFiles(60)) {
        static QStringList const s_endings { QStringLiteral("png"), QStringLiteral("jpg"), QStringLiteral("jpeg"), QStringLiteral("bmp"), QStringLiteral("gif"), QStringLiteral("webp"), QStringLiteral("tif"), QStringLiteral("tiff") };
        if (recent.size() < 9 && s_endings.contains(QFileInfo(path).suffix().toLower()))
            recent << path;
    }
    auto const background = [this](char const* mode) { return [this, mode] { m_commands.background(mode); }; };
    auto* menu = new FileMenu(this,
        { { QStringLiteral("new"), tr("New"), m_commands.newPicture },
            { QStringLiteral("open"), tr("Open"), m_commands.open },
            { QStringLiteral("save"), tr("Save"), m_commands.save },
            { QStringLiteral("save-as"), tr("Save as"), m_commands.saveAs },
            { QStringLiteral("print"), tr("Print"), m_commands.print, { { tr("Print"), m_commands.print }, { tr("Page setup"), m_commands.pageSetup } } },
            { QStringLiteral("background"), tr("Set as desktop background"), background("Fill"), { { tr("Fill"), background("Fill") }, { tr("Tile"), background("Tiled") }, { tr("Center"), background("Centered") } } },
            { QStringLiteral("properties"), tr("Properties"), m_commands.properties },
            { QStringLiteral("about"), tr("About Paint"), m_commands.about },
            { QStringLiteral("exit"), tr("Exit"), m_commands.exit } },
        recent, m_commands.openRecent);
    menu->move(mapToGlobal(QPoint(0, 0)));
    menu->show();
    menu->setFocus();
}

// Around the picture

Ruler::Ruler(Qt::Orientation orientation, PaintCanvas& canvas, QScrollArea& scroll)
    : m_orientation(orientation)
    , m_canvas(canvas)
{
    orientation == Qt::Horizontal ? setFixedHeight(Thickness) : setFixedWidth(Thickness);
    connect(orientation == Qt::Horizontal ? scroll.horizontalScrollBar() : scroll.verticalScrollBar(), &QScrollBar::valueChanged, this, qOverload<>(&QWidget::update));
    connect(&canvas, &PaintCanvas::ZoomChanged, this, qOverload<>(&QWidget::update));
    connect(&canvas, &PaintCanvas::PointerMoved, this, [this](std::optional<QPoint> point) {
        m_pointer = !point ? -1 : m_orientation == Qt::Horizontal ? point->x() : point->y();
        update();
    });
}

void Ruler::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    bool const isFlat = m_orientation == Qt::Horizontal;
    painter.fillRect(rect(), QColor(240, 241, 249));
    painter.fillRect(isFlat ? QRect(0, height() - 1, width(), 1) : QRect(width() - 1, 0, 1, height()), QColor(165, 178, 200));
    auto const origin = m_canvas.mapTo(m_canvas.window(), QPoint(PaintCanvas::Border, PaintCanvas::Border)) - mapTo(window(), QPoint());
    int const begin = isFlat ? origin.x() : origin.y();
    int const zoom = m_canvas.Zoom();
    int const step = zoom >= 8 ? 10 : zoom >= 4 ? 20 : zoom >= 2 ? 50 : 100;
    auto small = font();
    small.setPixelSize(9);
    painter.setFont(small);
    painter.setPen(QColor(90, 105, 130));
    int const length = isFlat ? width() : height();
    int const size = isFlat ? m_canvas.width() / zoom : m_canvas.height() / zoom;
    for (int at = 0; at <= size; at += step / 10) {
        int const place = begin + at * zoom;
        if (place < 0 || place > length)
            continue;
        int const tick = at % step == 0 ? Thickness : at % (step / 2) == 0 ? 7 : 4;
        painter.fillRect(isFlat ? QRect(place, height() - tick, 1, tick) : QRect(width() - tick, place, tick, 1), QColor(142, 156, 175));
        if (at % step != 0)
            continue;
        if (isFlat) {
            painter.drawText(place + 3, 10, QString::number(at));
        } else {
            painter.save();
            painter.translate(9, place + 3);
            painter.rotate(-90);
            painter.drawText(QRect(-60, -8, 58, 11), Qt::AlignRight | Qt::AlignVCenter, QString::number(at));
            painter.restore();
        }
    }
    if (m_pointer >= 0)
        painter.fillRect(isFlat ? QRect(begin + m_pointer * zoom, 0, 1, height()) : QRect(0, begin + m_pointer * zoom, width(), 1), s_ink);
}

ZoomControl::ZoomControl(PaintCanvas& canvas)
    : m_canvas(canvas)
{
    setFixedSize(190, 24);
    setAccessibleName(Ribbon::tr("Zoom"));
    connect(&canvas, &PaintCanvas::ZoomChanged, this, qOverload<>(&QWidget::update));
}

// Four steps: 100, 200, 400 and 800 %
static constexpr int s_slider = 70;
static constexpr int s_sliderWidth = 84;

void ZoomControl::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    int const zoom = m_canvas.Zoom();
    painter.setPen(palette().color(QPalette::WindowText));
    painter.drawText(QRect(0, 0, 40, height()), Qt::AlignRight | Qt::AlignVCenter, QStringLiteral("%1%").arg(zoom * 100));
    painter.setRenderHint(QPainter::Antialiasing);
    for (bool const isPlus : { false, true }) {
        QPointF const middle(isPlus ? 172.5 : 54.5, 12.5);
        painter.setPen(QColor(110, 110, 115));
        QLinearGradient light(middle - QPointF(0, 8), middle + QPointF(0, 8));
        light.setColorAt(0, QColor(252, 252, 252));
        light.setColorAt(1, QColor(214, 214, 218));
        painter.setBrush(light);
        painter.drawEllipse(middle, 7.5, 7.5);
        painter.fillRect(QRectF(middle.x() - 4, middle.y() - 1, 8, 2), QColor(70, 70, 75));
        if (isPlus)
            painter.fillRect(QRectF(middle.x() - 1, middle.y() - 4, 2, 8), QColor(70, 70, 75));
    }
    painter.setRenderHint(QPainter::Antialiasing, false);
    painter.fillRect(s_slider, 11, s_sliderWidth, 1, QColor(140, 140, 145));
    painter.fillRect(s_slider, 12, s_sliderWidth, 1, Qt::white);
    int const x = s_slider + int(std::lround(std::log2(zoom) * (s_sliderWidth - 8) / 3));
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QColor(110, 110, 115));
    painter.setBrush(QColor(240, 240, 242));
    painter.drawPolygon(QPolygonF({ { x + 0.5, 4.5 }, { x + 8.5, 4.5 }, { x + 8.5, 15.5 }, { x + 4.5, 19.5 }, { x + 0.5, 15.5 } }));
}

void ZoomControl::Drag(int x)
{
    int const step = std::clamp(int(std::lround((x - s_slider - 4) * 3.0 / (s_sliderWidth - 8))), 0, 3);
    if (1 << step != m_canvas.Zoom())
        m_canvas.SetZoom(1 << step);
}

void ZoomControl::mousePressEvent(QMouseEvent* event)
{
    int const x = int(event->position().x());
    if (x >= 46 && x < 63)
        m_canvas.SetZoom(std::max(1, m_canvas.Zoom() / 2));
    else if (x >= 164 && x < 182)
        m_canvas.SetZoom(std::min(8, m_canvas.Zoom() * 2));
    else if (x >= s_slider - 4 && x < s_slider + s_sliderWidth + 4)
        Drag(x);
}

void ZoomControl::mouseMoveEvent(QMouseEvent* event)
{
    if (event->buttons() & Qt::LeftButton && event->position().x() >= s_slider - 4 && event->position().x() < s_slider + s_sliderWidth + 4)
        Drag(int(event->position().x()));
}

}
