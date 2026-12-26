// SPDX-License-Identifier: BSD-2-Clause
#include "VolumeSlider.h"

#include "LevelMeter.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreTheme/Skin.h>

#include <QIcon>
#include <QMouseEvent>
#include <QPainter>
#include <QToolTip>

#include <algorithm>
#include <cmath>
#include <utility>

namespace Vitre {

// All of it measured in Windows Vista
static constexpr int TrackX = 3;
static constexpr int TrackY = 1;
static constexpr int TrackWidth = 6;
static constexpr int TrackHeight = 120;
static constexpr int HandleWidth = 19;
static constexpr int HandleHeight = 11;
static constexpr int HandleRange = TrackHeight - 10;

VolumeSlider::VolumeSlider(QWidget* parent)
    : QAbstractSlider(parent)
{
    setAttribute(Qt::WA_Hover);
    setOrientation(Qt::Vertical);
    setRange(0, 100);
    setSingleStep(2);
    setPageStep(10);
    setFixedSize(Width, Height);
    setFocusPolicy(Qt::StrongFocus);
    setAttribute(Qt::WA_Hover);
}

void VolumeSlider::SetMeter(LevelMeter const* meter)
{
    SetLevel(0);
    if (meter)
        connect(meter, &LevelMeter::Changed, this, [this, meter] { SetLevel(meter->Level()); });
}

void VolumeSlider::SetLevel(double level)
{
    m_level = std::clamp(level, 0.0, 1.0);
    update(TrackX, 0, TrackWidth, height());
}

void VolumeSlider::SetMuted(bool muted)
{
    m_muted = muted;
    update();
}

int VolumeSlider::HandleY() const
{
    double const part = maximum() > minimum() ? double(sliderPosition() - minimum()) / (maximum() - minimum()) : 0;
    return TrackY + 5 + int(std::lround(HandleRange * (1 - part)));
}

QRect VolumeSlider::Handle() const { return { 0, HandleY() - 5, HandleWidth, HandleHeight }; }

void VolumeSlider::sliderChange(SliderChange change)
{
    QAbstractSlider::sliderChange(change);
    update();
}

void VolumeSlider::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    int const bottom = TrackY + TrackHeight; // the first row below
    painter.fillRect(TrackX, TrackY, TrackWidth - 1, 1, QColor(176, 176, 176));
    painter.fillRect(TrackX, TrackY, 1, TrackHeight, QColor(176, 176, 176));
    painter.fillRect(TrackX + 1, TrackY + 1, TrackWidth - 2, TrackHeight - 2, QColor(231, 234, 234));
    painter.fillRect(TrackX + TrackWidth - 1, TrackY + 1, 1, TrackHeight - 1, QColor(253, 253, 253));

    // The wedge, and the lines at its ends and in the middle
    struct Tick {
        int y;
        int gray;
    };
    for (auto const [y, gray] : { Tick { TrackY, 231 }, Tick { TrackY + 59, 219 }, Tick { bottom - 2, 207 } })
        painter.fillRect(TrackX + TrackWidth, y, 14, 1, QColor(gray, gray, gray));
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(213, 223, 229));
    double const left = TrackX + TrackWidth + 0.5;
    painter.drawPolygon(QPolygonF({ { left, TrackY + 1.0 }, { left + 10.8, TrackY + 1.0 }, { left + 1, bottom - 2.0 }, { left, bottom - 2.0 } }));

    // How loud it is
    if (m_level > 0) {
        double const full = (TrackHeight - 1) * m_level;
        double const heard = m_muted ? 0 : full * (value() - minimum()) / std::max(1, maximum() - minimum());
        double const end = bottom - 0.5;
        painter.setBrush(QColor(195, 197, 197));
        painter.drawRect(QRectF(TrackX + 1.4, end - full, 4.2, full - heard));
        QLinearGradient green(0, end - heard, 0, end);
        green.setColorAt(0, QColor(51, 196, 51));
        green.setColorAt(1, QColor(51, 157, 51));
        painter.setBrush(green);
        painter.drawRect(QRectF(TrackX + 1.4, end - heard, 4.2, heard));
    }

    auto const handle = Handle();
    int const state = !isEnabled() || m_muted ? 4 : isSliderDown() ? 2 : m_isHot ? 1 : hasFocus() ? 3 : 0;
    QtCanvas canvas(painter);
    if (auto const* skin = ThemeWatcher::Instance().Current().GetSkin())
        skin->Draw(canvas, FromQRect(handle), "trackbar.thumbright", state);
}

void VolumeSlider::MoveTo(int y)
{
    double const part = 1 - double(y - TrackY - 5) / HandleRange;
    setSliderPosition(minimum() + int(std::lround(std::clamp(part, 0.0, 1.0) * (maximum() - minimum()))));
    ShowNumber();
}

void VolumeSlider::ShowNumber()
{
    auto const text = QString::number(sliderPosition());
    auto const place = mapToGlobal(QPoint(-14 - fontMetrics().horizontalAdvance(text), HandleY() - 10));
    // Qt puts it below the pointer.
    QToolTip::showText(place - QPoint(2, 16), text, this);
}

void VolumeSlider::mousePressEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton)
        return;
    int const y = event->position().toPoint().y();
    setSliderDown(true);
    m_grab = Handle().contains(event->position().toPoint()) ? y - HandleY() : 0;
    MoveTo(y - m_grab);
}

// All of the handle has to change at once: the level beside it is drawn many times
// per second, but only in its own column.
bool VolumeSlider::event(QEvent* event)
{
    bool isHot = m_isHot;
    if (event->type() == QEvent::HoverEnter || event->type() == QEvent::HoverMove)
        isHot = Handle().contains(static_cast<QHoverEvent*>(event)->position().toPoint());
    else if (event->type() == QEvent::HoverLeave || event->type() == QEvent::Hide)
        isHot = false;
    if (std::exchange(m_isHot, isHot) != isHot)
        update();
    return QAbstractSlider::event(event);
}

void VolumeSlider::mouseMoveEvent(QMouseEvent* event)
{
    if (isSliderDown())
        MoveTo(event->position().toPoint().y() - m_grab);
    else
        update();
}

void VolumeSlider::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton)
        return;
    setSliderDown(false);
    QToolTip::hideText();
    update();
}

void DrawMuteButton(QPainter& painter, QRect const& rect, bool isMuted, bool isHovered, bool isPressed)
{
    QtCanvas canvas(painter);
    // Windows 7 shows nothing but the small picture until the pointer is there.
    bool const isSeven = XdgPaths::IsSince("7");
    if (auto const* skin = ThemeWatcher::Instance().Current().GetSkin(); skin && (!isSeven || isHovered || isPressed))
        skin->Draw(canvas, FromQRect(rect), "button.pushbutton", isPressed ? 2 : isHovered ? 1 : 0);
    // The picture of Windows Vista lies in the middle of one of 32 pixels.
    auto const icon = QIcon::fromTheme(isMuted ? QStringLiteral("vitre32-mixer-muted") : QStringLiteral("vitre32-mixer-sound"));
    QRect place({}, icon.isNull() || isSeven ? QSize(16, 16) : QSize(32, 32));
    place.moveCenter(rect.center());
    if (icon.isNull())
        QIcon::fromTheme(isMuted ? QStringLiteral("audio-volume-muted") : QStringLiteral("audio-volume-high")).paint(&painter, place);
    else
        icon.paint(&painter, place);
}

}
