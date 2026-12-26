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

GlassPopup::GlassPopup(QWidget* parent, Qt::WindowType type, GlassKind kind, int border)
    : QWidget(parent, type)
    , m_kind(kind)
    , m_border(border)
{
    setAttribute(Qt::WA_TranslucentBackground);
    SetPopupEffect(*this, PopupEffect::None);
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
QRect GlassPopup::Frame() const { return rect().marginsRemoved(Shadow()); }
QRect GlassPopup::ContentArea() const { return Frame().adjusted(Edge(), Edge(), -Edge(), -Edge()); }

void GlassPopup::SetContentSize(QSize size)
{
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
    if (centered)
        ShowAt(BesideTaskbar(icon, icon.mapToGlobal(icon.rect().center()) + QPoint(1 - size.width() / 2, 1 - size.height() / 2), size));
    else
        ShowAt(BesideTaskbar(icon, area.bottomRight() + QPoint(1, 1), size, true));
}

void GlassPopup::mousePressEvent(QMouseEvent* event)
{
    // The icon would open it again.
    setAttribute(Qt::WA_NoMouseReplay, m_icon && m_icon->rect().contains(m_icon->mapFromGlobal(event->globalPosition().toPoint())));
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

void GlassPopup::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.setCompositionMode(QPainter::CompositionMode_Source);
    painter.fillRect(rect(), Qt::transparent);
    painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
    QtCanvas canvas(painter);
    auto const& theme = ThemeWatcher::Instance().Current();
    auto const frame = Frame();
    if (m_hasGlass) {
        auto const state = m_kind == GlassKind::Window ? WindowState::Active : WindowState::Inactive;
        GlassFrame::DrawShadow(canvas, FromQRect(frame), theme, state);
        GlassFrame::DrawPane(canvas, FromQRect(frame), theme, state, m_border);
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
    painter.fillRect(area, QColor(240, 240, 240));
    painter.fillRect(area.left(), area.top() - 2, area.width(), 1, QColor(221, 224, 226));
    painter.fillRect(area.left(), area.top() - 1, area.width(), 1, Qt::white);
}

}
