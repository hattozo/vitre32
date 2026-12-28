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

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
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
// Filmed in Windows Vista, whose text begins right of the icon, too
static constexpr int s_vistaText = 33;
static constexpr int s_vistaTitleLine = 25;
static constexpr int s_vistaTextLine = 41;
static constexpr int s_fadeIn = 1000; // milliseconds
static constexpr int s_xpFade = 250; // both ways, as filmed
static constexpr int s_buttonsOfSeven = 34; // beside the title
static constexpr int s_fadeOut = 5000;

static Theme const& CurrentTheme() { return ThemeWatcher::Instance().Current(); }
bool NotificationView::IsVista() { return CurrentTheme().GetSkin() && CurrentTheme().GetSkin()->Has("startmiddle::button"); }
bool NotificationView::IsSeven() { return IsVista() && CurrentTheme().GetSkin()->Has("tooltip.wrench"); }

QRegion NotificationView::SevenShape(QRect const& balloon, int tip, bool isLeft)
{
    static constexpr int corner[] = { 5, 3, 2, 1, 1 };
    static constexpr int rows = int(std::size(corner));
    QRegion shape(balloon.adjusted(0, rows, 0, -rows));
    for (int i = 0; i < rows; ++i) {
        shape += QRect(balloon.x() + corner[i], balloon.y() + i, balloon.width() - 2 * corner[i], 1);
        shape += QRect(balloon.x() + corner[i], balloon.bottom() - i, balloon.width() - 2 * corner[i], 1);
    }
    for (int i = 0; tip >= 0 && i < SevenTail; ++i) {
        int const width = SevenTail - i;
        shape += QRect(isLeft ? tip : tip - width + 1, balloon.bottom() + 1 + i, width, 1);
    }
    return shape;
}

void NotificationView::PaintSeven(QPainter& painter, QRegion const& shape)
{
    auto const all = shape.boundingRect();
    QLinearGradient fill(0, all.top(), 0, all.bottom());
    fill.setColorAt(0, Qt::white);
    fill.setColorAt(1, QColor(228, 229, 240));
    auto inside = shape;
    for (int x = -1; x <= 1; ++x) {
        for (int y = -1; y <= 1; ++y)
            inside &= shape.translated(x, y);
    }
    for (auto const& part : inside)
        painter.fillRect(part, fill);
    for (auto const& part : shape - inside)
        painter.fillRect(part, Qt::black);
}

// The letters of Windows Vista are larger.
static int LineHeight() { return NotificationView::IsVista() ? 15 : 13; }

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
// With a classic scheme, it has the same balloon with a gray button (as photographed in the
// real one).
static bool IsClassicXp() { return !CurrentTheme().GetSkin() && XdgPaths::Edition() == "XP"; }
static bool HasClose() { return HasClosePicture() || IsClassicXp(); }
bool NotificationView::IsXp() { return HasClose(); }
// Not that of titlebars there
static QFont TitleFont()
{
    auto font = LoadFont(HasClose() ? FontKind::System : FontKind::Title);
    if (NotificationView::IsVista()) {
        font.setPixelSize(16);
        return font;
    }
    font.setBold(true);
    return font;
}
static int Raise() { return HasClose() ? s_higher : 0; }
static int IconTop() { return NotificationView::IsVista() ? s_margin : s_top - Raise(); }
static int TitleLine() { return NotificationView::IsSeven() ? s_vistaTitleLine + 1 : NotificationView::IsVista() ? s_vistaTitleLine : s_titleLine - Raise(); }
static int TextLine() { return NotificationView::IsSeven() ? s_vistaTextLine + 2 : NotificationView::IsVista() ? s_vistaTextLine : 42 - Raise(); }

bool NotificationView::FadesOut() { return IsXp() && !IsVista() && IsFading(); }

bool NotificationView::IsFading()
{
    return (IsVista() || IsXp()) && ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}).GetBool("Appearance", "AnimateWindows").value_or(true);
}

QColor NotificationView::FillColor() { return IsVista() ? QColor(228, 229, 240) : ToQColor(CurrentTheme()[ColorRole::InfoWindow]); }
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
    connect(&m_fade, &QVariantAnimation::valueChanged, this, [this](QVariant const& opacity) {
        m_opacity = opacity.toDouble();
        update();
        Q_EMIT Faded();
    });
    m_fadesOut.setSingleShot(true);
    connect(&m_fadesOut, &QTimer::timeout, this, [this] { FadeTo(0, m_timer.remainingTime()); });
    connect(&ThemeWatcher::Instance(), &ThemeWatcher::Changed, this, qOverload<>(&QWidget::update));
    if (IsFading()) {
        m_opacity = 0;
        FadeTo(1, IsVista() ? s_fadeIn : s_xpFade);
    }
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
    int wanted = QFontMetrics(TitleFont()).horizontalAdvance(m_content.title) + TitleLeft() - TextLeft() + (IsSeven() ? s_buttonsOfSeven : HasClose() ? CloseButton().width() : 0);
    for (auto const& line : m_content.text.split(QLatin1Char('\n')))
        wanted = std::max(wanted, metrics.horizontalAdvance(line) + 2);
    for (auto const& [key, label] : m_content.actions)
        wanted = std::max(wanted, int(m_content.actions.size()) * (metrics.horizontalAdvance(label) + 24 + s_spacing));
    int const most = IsVista() ? s_mostWidth - 13 : s_mostWidth;
    setFixedWidth(TextLeft() + std::clamp(wanted, s_leastWidth - (IsVista() ? s_vistaText - s_margin : 0), most) + s_margin + (IsVista() ? 1 : 0));
    StartTimer();
    AnimateTo(m_expanded ? FullHeight() : RestingHeight());
    Q_EMIT Resized(); // the width may be another
    update();
}

void NotificationView::SetTail(int left)
{
    if (std::exchange(m_tail, left) != left)
        update();
}

void NotificationView::StartTimer()
{
    m_timer.stop();
    m_fadesOut.stop();
    if (m_content.timeout <= 0 || m_expanded)
        return;
    m_timer.start(m_content.timeout);
    if (IsVista() && IsFading())
        m_fadesOut.start(std::max(m_content.timeout - s_fadeOut, m_content.timeout / 2));
}

void NotificationView::Leave()
{
    m_isLeaving = true;
    m_timer.stop();
    m_fadesOut.stop();
    setAttribute(Qt::WA_TransparentForMouseEvents);
    connect(&m_fade, &QVariantAnimation::finished, this, &NotificationView::Left);
    FadeTo(0, s_xpFade);
}

void NotificationView::FadeTo(double opacity, int duration)
{
    m_fade.stop();
    m_fade.setStartValue(m_opacity);
    m_fade.setEndValue(opacity);
    m_fade.setDuration(std::max(1, duration));
    m_fade.start();
}

QRect NotificationView::CloseButton() const
{
    if (HasClosePicture()) {
        auto const size = CurrentTheme().GetSkin()->SizeOf("tooltip.close");
        if (IsVista())
            return { width() - size.width - (IsSeven() ? 10 : 5), IsSeven() ? 9 : 6, size.width, size.height };
        return { width() - size.width - 4, 4, size.width, size.height };
    }
    if (IsClassicXp())
        return { width() - 18 - 4, 4, 18, 18 };
    return { width() - s_closeSize - 5, 5, s_closeSize, s_closeSize };
}

QRect NotificationView::Wrench() const
{
    if (!IsSeven())
        return {};
    auto const size = CurrentTheme().GetSkin()->SizeOf("tooltip.wrench");
    return { CloseButton().x() - size.width - 1, CloseButton().y(), size.width, size.height };
}

// Pictures, such as those of people, are larger than icons, and beside all of the
// text.
bool NotificationView::HasPicture() const { return m_content.icon.width() > 16; }
int NotificationView::TextLeft() const { return HasPicture() ? s_margin + m_content.icon.width() + s_spacing : IsVista() && !m_content.icon.isNull() ? s_vistaText : s_margin; }
int NotificationView::TitleLeft() const { return TextLeft() + (m_content.icon.isNull() || HasPicture() || IsVista() ? 0 : s_iconSpace); }

int NotificationView::HeightFor(int mostLines) const
{
    int const text = m_content.text.isEmpty() ? TitleLine() : TextLine() - LineHeight() + LayOutText(m_content.text, LoadFont(FontKind::System), { 0, 0, width() - TextLeft() - s_margin, 0 }, nullptr, mostLines);
    int const picture = HasPicture() ? IconTop() + m_content.icon.height() : 0;
    return std::max(text, picture) + s_below + (IsVista() && !IsSeven() ? 1 : 0) + (m_content.actions.isEmpty() ? 0 : s_actionHeight + s_spacing);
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
    if (m_isLeaving)
        return;
    m_expanded = true;
    StartTimer(); // stops it, as nobody can read it otherwise
    if (m_opacity < 1)
        FadeTo(1, 150);
    AnimateTo(FullHeight());
    if (m_content.hasDefaultAction)
        setCursor(Qt::PointingHandCursor);
}

void NotificationView::leaveEvent(QEvent*)
{
    m_expanded = false;
    m_closeHovered = m_wrenchHovered = false;
    StartTimer();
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
    bool const isOnWrench = Wrench().contains(event->position().toPoint());
    if (std::exchange(m_wrenchHovered, isOnWrench) != isOnWrench)
        update();
}

void NotificationView::mousePressEvent(QMouseEvent* event)
{
    auto const point = event->position().toPoint();
    m_closePressed = CloseButton().contains(point);
    m_wrenchPressed = Wrench().contains(point);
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
    if (std::exchange(m_wrenchPressed, false)) {
        update();
        if (Wrench().contains(point))
            Q_EMIT Customize();
        return;
    }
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
    QPainter painter(this);
    if (m_opacity >= 1) {
        Paint(painter);
        return;
    }
    QPixmap all(size() * devicePixelRatioF());
    all.setDevicePixelRatio(devicePixelRatioF());
    all.fill(Qt::transparent);
    QPainter inside(&all);
    Paint(inside);
    inside.end();
    painter.setOpacity(m_opacity);
    painter.drawPixmap(0, 0, all);
}

void NotificationView::Paint(QPainter& painter)
{
    using R = ColorRole;
    QtCanvas canvas(painter);
    auto const& theme = CurrentTheme();
    bool const isVista = IsVista();
    if (IsSeven()) {
        // The tail goes on below this widget, where the stack paints it.
        PaintSeven(painter, SevenShape(rect(), m_tail, m_tail < width() / 2));
    } else if (isVista) {
        theme.GetSkin()->Draw(canvas, { 0, 0, width(), height() }, "tooltip.balloon");
    } else {
        painter.setPen(ToQColor(theme[R::WindowFrame]));
        painter.setBrush(ToQColor(theme[R::InfoWindow]));
        painter.drawRoundedRect(rect().adjusted(0, 0, -1, -1), HasClose() ? 8 : s_radius, HasClose() ? 8 : s_radius);
    }
    if (m_tail >= 0 && !IsSeven())
        painter.fillRect(m_tail + 1, height() - 1, TailWidth() - 2, 1, FillColor());
    painter.setPen(ToQColor(theme[R::InfoText]));
    if (!m_content.icon.isNull())
        painter.drawPixmap(s_margin, IconTop(), m_content.icon);
    auto const titleFont = TitleFont();
    auto const textFont = LoadFont(FontKind::System);
    painter.setFont(titleFont);
    if (isVista)
        painter.setPen(ToQColor(theme.GetSkin()->ColorOf("tooltip.balloontitle", "textcolor", Color::FromRgb(0x003399))));
    painter.drawText(TitleLeft(), TitleLine(), QFontMetrics(titleFont).elidedText(m_content.title, Qt::ElideRight, width() - s_margin - TitleLeft() - (IsSeven() ? s_buttonsOfSeven - 2 : HasClose() ? CloseButton().width() : 0)));
    painter.setPen(ToQColor(theme[R::InfoText]));
    // During the animation, the text is uncovered.
    int const end = height() - 4 - (m_content.actions.isEmpty() ? 0 : s_actionHeight + s_spacing);
    painter.setClipRect(0, 0, width(), end);
    LayOutText(m_content.text, textFont, { TextLeft(), TextLine(), width() - TextLeft() - s_margin, 0 }, &painter, height() <= HeightFor(s_mostLines) ? (m_content.isCritical ? 10000 : s_mostLines) : 10000);
    painter.setClipping(false);

    // Windows 2000 has none, so it only appears with the pointer.
    if (IsClassicXp()) {
        auto const close = CloseButton();
        painter.fillRect(close, ToQColor(theme[R::ButtonShadow]));
        painter.fillRect(close.adjusted(1, 1, -1, -1), ToQColor(theme[R::ButtonFace]));
        int const by = m_closePressed; // it moves as it is pressed
        for (int row = -4; row <= 4; ++row) {
            // Two slanted lines, three pixels wide
            for (int const middle : { 8 + row, 8 - row }) {
                int const from = std::max(4, middle - 1);
                painter.fillRect(close.x() + from + by, close.y() + 9 + row + by, std::min(12, middle + 1) - from + 1, 1, ToQColor(theme[R::ButtonText]));
            }
        }
    } else if (HasClose()) {
        theme.GetSkin()->Draw(canvas, FromQRect(CloseButton()), "tooltip.close", m_closePressed ? 2 : m_closeHovered ? 1 : 0);
        if (IsSeven())
            theme.GetSkin()->Draw(canvas, FromQRect(Wrench()), "tooltip.wrench", m_wrenchPressed ? 2 : m_wrenchHovered ? 1 : 0);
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
