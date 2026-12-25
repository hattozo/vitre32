/*
 * Copyright (c) 2020, Andreas Kling <kling@serenityos.org>
 * Copyright (c) 2024, Sam Atkins <atkinssj@serenityos.org>
 * Copyright (c) 2021-2022, Filiph Sandström <filiph.sandstrom@filfatstudios.com>
 * Copyright (c) 2026, the Vitre32 developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Began as a copy of SerenityOS's notifications, and now looks like the balloons
 * of Windows 2000.
 */
#include "NotificationView.h"

#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/QtTheme.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreTheme/StylePainter.h>

#include <QMouseEvent>
#include <QPainter>
#include <QTextLayout>

namespace Vitre {

// Measured in Windows 2000
static constexpr int s_margin = 12; // at the sides
static constexpr int s_top = 9;     // of the icon
static constexpr int s_titleLine = 23; // where the letters stand
static constexpr int s_below = 12; // the last line
static constexpr int s_iconSpace = 23; // of a small one and what is beside it
static constexpr int s_radius = 6;
static constexpr int s_higher = 4; // what everything is in Windows XP
static constexpr int s_mostWidth = 300; // of the text
static constexpr int s_leastWidth = 150;
static constexpr int s_mostLines = 4; // until the pointer is over it
static constexpr int s_closeSize = 13;
static constexpr int s_spacing = 8;
static constexpr int s_actionHeight = 22;

static Theme const& CurrentTheme() { return ThemeWatcher::Instance().Current(); }
bool NotificationView::IsVista() { return CurrentTheme().GetSkin() && CurrentTheme().GetSkin()->Has("startmiddle::button"); }
// The letters of Windows Vista are larger.
static int LineHeight() { return NotificationView::IsVista() ? 15 : 13; }
static int TextLine() { return NotificationView::IsVista() ? 46 : 42; }

// Lays out the text, and draws it if there is a painter, with the first line
// standing at the top of the area. Returns the height.
static int LayOutText(QString text, QFont const& font, QRect const& area, QPainter* painter, int mostLines = 10000)
{
    QTextLayout layout(text.replace(QLatin1Char('\n'), QChar::LineSeparator), font);
    QTextOption option(Qt::AlignLeft);
    option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    layout.setTextOption(option);
    layout.beginLayout();
    int lines = 0;
    for (auto line = layout.createLine(); line.isValid(); line = layout.createLine()) {
        line.setLineWidth(area.width());
        ++lines;
    }
    layout.endLayout();
    int const shown = std::min(lines, mostLines);
    if (!painter)
        return shown * LineHeight();
    painter->setFont(font);
    QFontMetrics const metrics(font);
    for (int i = 0; i < shown; ++i) {
        auto const line = layout.lineAt(i);
        // The last one tells that there is more.
        auto part = i + 1 == shown && shown < lines ? metrics.elidedText(text.mid(line.textStart()).simplified(), Qt::ElideRight, area.width()) : text.mid(line.textStart(), line.textLength());
        part.remove(QChar::LineSeparator);
        painter->drawText(area.left(), area.top() + i * LineHeight(), part);
    }
    return shown * LineHeight();
}

// Windows XP has a picture for the button that closes it, which is always there.
static bool HasClosePicture() { return CurrentTheme().GetSkin() && CurrentTheme().GetSkin()->Has("tooltip.close"); }
bool NotificationView::IsXp() { return HasClosePicture(); }
// Not that of titlebars there
static QFont TitleFont()
{
    auto font = LoadFont(HasClosePicture() ? FontKind::System : FontKind::Title);
    if (NotificationView::IsVista()) {
        font.setPixelSize(16);
        return font;
    }
    font.setBold(true);
    return font;
}
static int Raise() { return HasClosePicture() ? s_higher : 0; }

QColor NotificationView::FillColor() { return IsVista() ? QColor(233, 233, 244) : ToQColor(CurrentTheme()[ColorRole::InfoWindow]); }
QColor NotificationView::BorderColor() { return IsVista() ? QColor(118, 118, 118) : ToQColor(CurrentTheme()[ColorRole::WindowFrame]); }

NotificationView::NotificationView(Notification content, QWidget* parent)
    : QWidget(parent)
{
    setMouseTracking(true);
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, &NotificationView::Expired);
    m_animation.setDuration(150);
    m_animation.setEasingCurve(QEasingCurve::OutQuad);
    connect(&m_animation, &QVariantAnimation::valueChanged, this, [this](QVariant const& height) {
        setFixedHeight(height.toInt());
        Q_EMIT Resized();
    });
    connect(&ThemeWatcher::Instance(), &ThemeWatcher::Changed, this, qOverload<>(&QWidget::update));
    SetContent(std::move(content));
    m_animation.stop(); // it appears at once
    setFixedHeight(RestingHeight());
}

int NotificationView::MostWidth() { return s_mostWidth + 2 * s_margin + 40; }

void NotificationView::SetContent(Notification content)
{
    m_content = std::move(content);
    setAccessibleName(m_content.title);
    setAccessibleDescription(m_content.text);
    // As wide as the text needs
    QFontMetrics const metrics(LoadFont(FontKind::System));
    int wanted = QFontMetrics(TitleFont()).horizontalAdvance(m_content.title) + TitleLeft() - TextLeft() + (HasClosePicture() ? CloseButton().width() : 0);
    for (auto const& line : m_content.text.split(QLatin1Char('\n')))
        wanted = std::max(wanted, metrics.horizontalAdvance(line) + 2);
    for (auto const& [key, label] : m_content.actions)
        wanted = std::max(wanted, int(m_content.actions.size()) * (metrics.horizontalAdvance(label) + 24 + s_spacing));
    setFixedWidth(TextLeft() + std::clamp(wanted, s_leastWidth, s_mostWidth) + s_margin);
    if (m_content.timeout > 0 && !m_expanded)
        m_timer.start(m_content.timeout);
    else
        m_timer.stop();
    AnimateTo(m_expanded ? FullHeight() : RestingHeight());
    Q_EMIT Resized(); // the width may be another
    update();
}

void NotificationView::SetTail(bool on)
{
    if (std::exchange(m_hasTail, on) != on)
        update();
}

QRect NotificationView::CloseButton() const
{
    if (HasClosePicture()) {
        auto const size = CurrentTheme().GetSkin()->SizeOf("tooltip.close");
        return { width() - size.width - 4, 4, size.width, size.height };
    }
    return { width() - s_closeSize - 5, 5, s_closeSize, s_closeSize };
}

// Pictures, such as those of people, are larger than icons, and beside all of the
// text.
bool NotificationView::HasPicture() const { return m_content.icon.width() > 16; }
int NotificationView::TextLeft() const { return s_margin + (HasPicture() ? m_content.icon.width() + s_spacing : 0); }
int NotificationView::TitleLeft() const { return TextLeft() + (m_content.icon.isNull() || HasPicture() ? 0 : s_iconSpace); }

int NotificationView::HeightFor(int mostLines) const
{
    int const text = m_content.text.isEmpty() ? s_titleLine : TextLine() - LineHeight() + LayOutText(m_content.text, LoadFont(FontKind::System), { 0, 0, width() - TextLeft() - s_margin, 0 }, nullptr, mostLines);
    int const picture = HasPicture() ? s_top + m_content.icon.height() : 0;
    return std::max(text, picture) - Raise() + s_below + (m_content.actions.isEmpty() ? 0 : s_actionHeight + s_spacing);
}

int NotificationView::RestingHeight() const { return m_content.isCritical ? FullHeight() : HeightFor(s_mostLines); }
int NotificationView::FullHeight() const { return HeightFor(10000); }

QList<QRect> NotificationView::ActionButtons() const
{
    QList<QRect> buttons;
    int const count = int(m_content.actions.size());
    int const space = (width() - TextLeft() - s_margin - (count - 1) * s_spacing) / std::max(1, count);
    for (int i = 0; i < count; ++i)
        buttons << QRect(TextLeft() + i * (space + s_spacing), height() - s_below + 2 - s_actionHeight, space, s_actionHeight);
    return buttons;
}

void NotificationView::AnimateTo(int target)
{
    m_animation.stop();
    if (height() == target)
        return;
    m_animation.setStartValue(height());
    m_animation.setEndValue(target);
    m_animation.start();
}

void NotificationView::enterEvent(QEnterEvent*)
{
    m_expanded = true;
    m_timer.stop(); // nobody can read it otherwise
    AnimateTo(FullHeight());
    if (m_content.hasDefaultAction)
        setCursor(Qt::PointingHandCursor);
}

void NotificationView::leaveEvent(QEvent*)
{
    m_expanded = false;
    m_closeHovered = false;
    if (m_content.timeout > 0)
        m_timer.start(m_content.timeout);
    AnimateTo(RestingHeight());
    unsetCursor();
}

void NotificationView::mouseMoveEvent(QMouseEvent* event)
{
    bool const hovered = CloseButton().contains(event->position().toPoint());
    if (hovered != m_closeHovered) {
        m_closeHovered = hovered;
        update(CloseButton());
    }
}

void NotificationView::mousePressEvent(QMouseEvent* event)
{
    auto const point = event->position().toPoint();
    m_closePressed = CloseButton().contains(point);
    m_actionPressed = -1;
    auto const buttons = ActionButtons();
    for (int i = 0; i < buttons.size(); ++i) {
        if (buttons[i].contains(point))
            m_actionPressed = i;
    }
    update();
}

void NotificationView::mouseReleaseEvent(QMouseEvent* event)
{
    auto const point = event->position().toPoint();
    bool const close = std::exchange(m_closePressed, false);
    int const action = std::exchange(m_actionPressed, -1);
    update();
    // These delete this object.
    if (close) {
        if (CloseButton().contains(point))
            Q_EMIT Dismissed();
    } else if (action >= 0) {
        if (ActionButtons()[action].contains(point))
            Q_EMIT Invoked(m_content.actions[action].first);
    } else if (rect().contains(point)) {
        Q_EMIT Invoked({});
    }
}

void NotificationView::paintEvent(QPaintEvent*)
{
    using R = ColorRole;
    QPainter painter(this);
    QtCanvas canvas(painter);
    auto const& theme = CurrentTheme();
    bool const isVista = IsVista();
    painter.setPen(isVista ? BorderColor() : ToQColor(theme[R::WindowFrame]));
    painter.setBrush(ToQColor(theme[R::InfoWindow]));
    if (isVista) {
        QLinearGradient light(0, 0, 0, height());
        light.setColorAt(0, Qt::white);
        light.setColorAt(1, FillColor());
        painter.setBrush(light);
    }
    painter.drawRoundedRect(rect().adjusted(0, 0, -1, -1), HasClosePicture() ? 8 : s_radius, HasClosePicture() ? 8 : s_radius);
    if (m_hasTail) {
        painter.setPen(FillColor());
        painter.drawLine(width() - TailRight - TailWidth + 1, height() - 1, width() - TailRight - 2, height() - 1);
    }
    painter.setPen(ToQColor(theme[R::InfoText]));
    if (!m_content.icon.isNull())
        painter.drawPixmap(s_margin, s_top - Raise(), m_content.icon);
    auto const titleFont = TitleFont();
    auto const textFont = LoadFont(FontKind::System);
    painter.setFont(titleFont);
    if (isVista)
        painter.setPen(ToQColor(theme.GetSkin()->ColorOf("tooltip.balloontitle", "textcolor", Color::FromRgb(0x003399))));
    painter.drawText(TitleLeft(), s_titleLine - Raise(), QFontMetrics(titleFont).elidedText(m_content.title, Qt::ElideRight, width() - s_margin - TitleLeft() - (HasClosePicture() ? CloseButton().width() : 0)));
    painter.setPen(ToQColor(theme[R::InfoText]));
    // During the animation, the text is uncovered.
    int const end = height() - 4 - (m_content.actions.isEmpty() ? 0 : s_actionHeight + s_spacing);
    painter.setClipRect(0, 0, width(), end);
    LayOutText(m_content.text, textFont, { TextLeft(), TextLine() - Raise(), width() - TextLeft() - s_margin, 0 }, &painter, height() <= HeightFor(s_mostLines) ? (m_content.isCritical ? 10000 : s_mostLines) : 10000);
    painter.setClipping(false);

    // Windows 2000 has none, so it only appears with the pointer.
    if (HasClosePicture()) {
        theme.GetSkin()->Draw(canvas, FromQRect(CloseButton()), "tooltip.close", m_closePressed ? 2 : m_closeHovered ? 1 : 0);
    } else if (m_expanded) {
        auto const close = CloseButton();
        painter.fillRect(close, ToQColor(theme[R::InfoWindow]));
        if (m_closeHovered)
            StylePainter::DrawButton(canvas, FromQRect(close), theme, ButtonStyle::Tool, { .hovered = true, .pressed = m_closePressed });
        painter.setPen(ToQColor(theme[R::InfoText]));
        painter.drawLine(close.topLeft() + QPoint(4, 4), close.topLeft() + QPoint(8, 8));
        painter.drawLine(close.topLeft() + QPoint(4, 8), close.topLeft() + QPoint(8, 4));
    }

    painter.setFont(textFont);
    QFontMetrics const textMetrics(textFont);
    auto const buttons = ActionButtons();
    painter.setPen(ToQColor(theme[R::ButtonText]));
    for (int i = 0; i < buttons.size(); ++i) {
        StylePainter::DrawButton(canvas, FromQRect(buttons[i]), theme, ButtonStyle::Push, { .pressed = m_actionPressed == i });
        painter.drawText(buttons[i].adjusted(4, 0, -4, 0), Qt::AlignCenter, textMetrics.elidedText(m_content.actions[i].second, Qt::ElideRight, buttons[i].width() - 8));
    }
}

}
