// SPDX-License-Identifier: BSD-2-Clause
#include "GlassPopup.h"

#include "Look.h"

#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreTheme/GlassFrame.h>
#include <LibVitreWayland/LayerShell.h>

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QScreen>
#include <QShortcut>
#include <QWindow>

#include <algorithm>

namespace Vitre {

static constexpr int s_away = 8;

GlassPopup::GlassPopup(QWidget* parent, Qt::WindowType type, GlassKind kind, int border)
    : QWidget(parent, type)
    , m_kind(kind)
    , m_border(border)
{
    setAttribute(Qt::WA_TranslucentBackground);
    SetPopupEffect(*this, PopupEffect::None); // those of the tray are there at once
    WhenItHasASurface(*this, [this] {
        SetGlass(*this, m_kind, Frame(), GlassFrame::CornerRadius, true);
        UpdateMask();
    });
}

QMargins GlassPopup::Shadow() const
{
    return m_hasGlass ? QMargins(GlassFrame::ShadowLeft, GlassFrame::ShadowTop, GlassFrame::ShadowRight, GlassFrame::ShadowBottom) : QMargins();
}

int GlassPopup::Edge() const { return HasVistaLook() ? m_border : 1; }
QSize GlassPopup::FrameSize() const { return m_content + QSize(2 * Edge(), 2 * Edge()); }
QRect GlassPopup::Frame() const { return m_stage.isNull() ? rect().marginsRemoved(Shadow()) : m_frame.translated(Shadow().left(), Shadow().top()); }
QRect GlassPopup::ContentArea() const { return Frame().adjusted(Edge(), Edge(), -Edge(), -Edge()); }

void GlassPopup::SetContentSize(QSize size)
{
    m_stage = {};
    m_content = size;
    m_hasGlass = HasGlassLook();
    resize(FrameSize().grownBy(Shadow()));
}

void GlassPopup::ShowAt(QPoint corner)
{
    SetContentSize(m_content); // the visual style may be another
    auto const shadow = Shadow();
    SetShadowMargins(*this, shadow);
    move(corner - QPoint(shadow.left(), shadow.top()));
    show();
}

void GlassPopup::ShowOnStage(QRect const& stage, QRect const& frame)
{
    m_hasGlass = HasGlassLook();
    m_stage = stage;
    m_frame = frame.translated(-stage.topLeft());
    auto const shadow = Shadow();
    resize(stage.size().grownBy(shadow));
    SetShadowMargins(*this, shadow);
    move(stage.topLeft() - QPoint(shadow.left(), shadow.top()));
    UpdateMask();
    show();
}

void GlassPopup::MoveFrame(QRect const& frame)
{
    m_frame = frame.translated(-m_stage.topLeft());
    SetGlass(*this, m_kind, Frame(), GlassFrame::CornerRadius, true);
    UpdateMask();
    update();
}

void GlassPopup::ShowInCorner(QWidget& icon) { ShowFrom(icon, false); }
void GlassPopup::ShowAbove(QWidget& icon) { ShowFrom(icon, true); }

void GlassPopup::ShowFrom(QWidget& icon, bool centered)
{
    if (isVisible()) {
        hide();
        return;
    }
    m_icon = &icon;
    auto const area = icon.window()->screen()->geometry();
    auto const size = FrameSize();
    auto corner = centered ? BesideTaskbar(icon, icon.mapToGlobal(icon.rect().center()) + QPoint(1 - size.width() / 2, 1 - size.height() / 2), size)
                           : BesideTaskbar(icon, area.bottomRight() + QPoint(1, 1), size, true);
    // With glass, those of Windows 7 keep away from the edges.
    if (HasSevenLook() && m_hasGlass) {
        corner += BarEdge == Qt::BottomEdge ? QPoint(0, -s_away) : BarEdge == Qt::TopEdge ? QPoint(0, s_away) : BarEdge == Qt::LeftEdge ? QPoint(s_away, 0) : QPoint(-s_away, 0);
        corner.setX(std::clamp(corner.x(), area.left() + s_away, std::max(area.left() + s_away, area.right() + 1 - s_away - size.width())));
        corner.setY(std::clamp(corner.y(), area.top() + s_away, std::max(area.top() + s_away, area.bottom() + 1 - s_away - size.height())));
    }
    ShowAt(corner);
}

void GlassPopup::mousePressEvent(QMouseEvent* event)
{
    // The icon would open it again.
    bool const isOnIcon = m_icon && m_icon->rect().contains(m_icon->mapFromGlobal(event->globalPosition().toPoint()));
    setAttribute(Qt::WA_NoMouseReplay, isOnIcon);
    if (isOnIcon && HasSevenLook()) {
        IconOfClosed = m_icon;
        m_icon->setProperty(HeldProperty, true);
        m_icon->update();
    }
    QWidget::mousePressEvent(event);
    // Its shadow lies over the taskbar, but is not a part of it.
    if (windowType() == Qt::Popup && !Frame().contains(event->position().toPoint()))
        close();
}

void GlassPopup::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    UpdateMask();
}

// The pointer reaches what is below the shadow.
void GlassPopup::UpdateMask()
{
    if (auto* handle = windowHandle())
        handle->setMask(m_hasGlass ? QRegion(Frame()) : QRegion());
}

void GlassPopup::keyPressEvent(QKeyEvent* event)
{
    if (event->key() == Qt::Key_Escape)
        close();
    else
        QWidget::keyPressEvent(event);
}

void GlassPopup::PaintGlass(QPainter& painter, QRect const& frame)
{
    QtCanvas canvas(painter);
    auto const& theme = ThemeWatcher::Instance().Current();
    auto const state = m_kind == GlassKind::Window ? WindowState::Active : WindowState::Inactive;
    GlassFrame::DrawShadow(canvas, FromQRect(frame), theme, state);
    GlassFrame::DrawPane(canvas, FromQRect(frame), theme, state, m_border);
}

void GlassPopup::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.setCompositionMode(QPainter::CompositionMode_Source);
    painter.fillRect(rect(), Qt::transparent);
    painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
    auto const& theme = ThemeWatcher::Instance().Current();
    auto const frame = Frame();
    if (m_hasGlass) {
        PaintGlass(painter, frame);
    } else {
        painter.fillRect(frame, ToQColor(theme[HasVistaLook() ? ColorRole::GradientActiveTitle : ColorRole::Window]));
        painter.setPen(ToQColor(theme[ColorRole::WindowFrame]));
        painter.drawRect(frame.adjusted(0, 0, -1, -1));
    }
    auto const content = ContentArea();
    painter.setClipRect(content);
    PaintContent(painter, content);
}

GlassLink::GlassLink(QString const& text, QWidget* parent)
    : QWidget(parent)
    , m_text(text)
{
    setCursor(Qt::PointingHandCursor);
    setAccessibleName(QString(text).remove(QLatin1Char('&')));
    if (auto const keys = QKeySequence::mnemonic(text); !keys.isEmpty())
        connect(new QShortcut(keys, this), &QShortcut::activated, this, &GlassLink::Clicked);
    resize(sizeHint());
}

QSize GlassLink::sizeHint() const { return fontMetrics().size(Qt::TextShowMnemonic, m_text); }

void GlassLink::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    auto shown = font();
    shown.setUnderline(underMouse());
    painter.setFont(shown);
    painter.setPen(HasVistaLook() ? m_color : ToQColor(ThemeWatcher::Instance().Current()[ColorRole::HotTrackingColor]));
    painter.drawText(rect(), Qt::AlignCenter | Qt::TextShowMnemonic, m_text);
}

void GlassLink::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton && rect().contains(event->position().toPoint()))
        Q_EMIT Clicked();
}

void DrawLinkArea(QPainter& painter, QRect const& content, int height)
{
    QRect const area(content.left(), content.bottom() + 1 - height, content.width(), height);
    if (!HasVistaLook()) {
        painter.fillRect(area, ToQColor(ThemeWatcher::Instance().Current()[ColorRole::ButtonFace]));
        return;
    }
    if (XdgPaths::IsSince("7")) {
        painter.fillRect(area, QColor(241, 245, 251));
        painter.fillRect(area.left(), area.top(), area.width(), 1, QColor(204, 217, 234));
        painter.fillRect(area.left(), area.top() + 1, area.width(), 1, QColor(217, 227, 240));
        painter.fillRect(area.left(), area.top() + 2, area.width(), 1, QColor(232, 238, 247));
        return;
    }
    painter.fillRect(area, QColor(240, 240, 240));
    painter.fillRect(area.left(), area.top() - 2, area.width(), 1, QColor(221, 224, 226));
    painter.fillRect(area.left(), area.top() - 1, area.width(), 1, Qt::white);
}

}
