/*
 * Copyright (c) 2020, Andreas Kling <kling@serenityos.org>
 * Copyright (c) 2024, Sam Atkins <atkinssj@serenityos.org>
 * Copyright (c) 2021-2022, Filiph Sandström <filiph.sandstrom@filfatstudios.com>
 * Copyright (c) 2026, the Serene developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * The measurements are those of SerenityOS's NotificationServer and
 * ClassicWindowTheme.
 */
#include "NotificationView.h"

#include <LibVitre32QtTheme/QtCanvas.h>
#include <LibVitre32QtTheme/QtTheme.h>
#include <LibVitre32QtTheme/ThemeWatcher.h>
#include <LibVitre32Theme/BevelPainter.h>

#include <QMouseEvent>
#include <QPainter>
#include <QTextLayout>

namespace Vitre32 {

static constexpr int s_width = 220; // without the frame
static constexpr int s_height = 60;
static constexpr int s_border = 3;
static constexpr int s_margin = 8;
static constexpr int s_spacing = 6;
static constexpr int s_iconSize = 32;
static constexpr int s_actionHeight = 22;
static constexpr int s_textMargin = 6; // at the right
static constexpr int s_titleOffset = 5;
static constexpr int s_lineHeight = 14;

// Lays out the text, and draws it if there is a painter. Returns the height.
static int LayOutText(QString text, QFont const& font, QRect const& area, QPainter* painter)
{
    QTextLayout layout(text.replace(QLatin1Char('\n'), QChar::LineSeparator), font);
    QTextOption option(Qt::AlignLeft);
    option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    layout.setTextOption(option);
    layout.beginLayout();
    int y = 0;
    for (auto line = layout.createLine(); line.isValid(); line = layout.createLine()) {
        line.setLineWidth(area.width());
        line.setPosition(QPointF(0, y));
        y += s_lineHeight;
    }
    layout.endLayout();
    if (painter)
        layout.draw(painter, area.topLeft());
    return y;
}

static Theme const& CurrentTheme() { return ThemeWatcher::Instance().Current(); }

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
    setFixedSize(FrameWidth(), SmallHeight());
}

int NotificationView::FrameWidth() { return s_width + 2 * s_border + CurrentTheme()[MetricRole::TitleHeight]; }

void NotificationView::SetContent(Notification content)
{
    m_content = std::move(content);
    setAccessibleName(m_content.title);
    setAccessibleDescription(m_content.text);
    if (m_content.timeout > 0 && !m_expanded)
        m_timer.start(m_content.timeout);
    else
        m_timer.stop();
    if (m_expanded)
        AnimateTo(FullHeight());
    update();
}

QRect NotificationView::Content(int height) const { return { s_border, s_border, s_width, height - 2 * s_border }; }

QRect NotificationView::CloseButton() const
{
    auto const& theme = CurrentTheme();
    int const size = theme[MetricRole::TitleButtonHeight];
    return { s_border + s_width + (theme[MetricRole::TitleHeight] - size) / 2, s_border + 2, size, size };
}

int NotificationView::TextHeight() const
{
    return LayOutText(m_content.text, LoadFont(FontKind::System), TextArea(1000), nullptr);
}

QRect NotificationView::TextArea(int contentHeight) const
{
    int const left = s_border + s_margin + (m_content.icon.isNull() ? 0 : s_iconSize + s_spacing);
    int const actions = ActionSpace();
    return { left, s_border + s_margin, s_border + s_width - s_margin - s_textMargin - left, contentHeight - 2 * s_margin - actions };
}

int NotificationView::ActionSpace() const { return m_content.actions.isEmpty() ? 0 : s_actionHeight + s_spacing; }

int NotificationView::SmallHeight() const { return s_height + 2 * s_border + ActionSpace(); }

int NotificationView::FullHeight() const
{
    int const title = QFontMetrics(LoadFont(FontKind::Title)).height();
    int const text = m_content.text.isEmpty() ? 0 : s_spacing + TextHeight();
    int const actions = ActionSpace();
    return std::max(SmallHeight(), title + text + actions + 2 * (s_margin + s_border));
}

QList<QRect> NotificationView::ActionButtons() const
{
    QList<QRect> buttons;
    int const count = int(m_content.actions.size());
    int const width = (s_width - 2 * s_margin - (count - 1) * s_spacing) / std::max(1, count);
    for (int i = 0; i < count; ++i)
        buttons << QRect(s_border + s_margin + i * (width + s_spacing), height() - s_border - s_margin - s_actionHeight, width, s_actionHeight);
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
    AnimateTo(SmallHeight());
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
    BevelPainter::DrawWindowFrame(canvas, FromQRect(rect()), theme);
    auto const content = Content(height());
    painter.fillRect(content, ToQColor(theme[R::Window]));

    // The titlebar stands upright.
    QRect const bar(content.right() + 1, content.top(), theme[MetricRole::TitleHeight], content.height());
    QLinearGradient gradient(bar.topLeft(), bar.bottomLeft());
    gradient.setColorAt(0, ToQColor(theme[R::ActiveWindowBorder1]));
    gradient.setColorAt(1, ToQColor(theme[R::ActiveWindowBorder2]));
    painter.fillRect(bar, gradient);
    auto const close = CloseButton();
    if (auto const stripes = theme[R::ActiveWindowTitleStripes]; stripes.a > 0) {
        int const top = close.bottom() + 4;
        for (int x = 2; x <= bar.width() - 2; x += 2)
            canvas.FillRect({ bar.x() + x, top, 1, bar.bottom() - 3 - top }, stripes);
    }
    BevelPainter::DrawTitleButton(canvas, FromQRect(close), theme, PixelGlyph::Close, { .hovered = m_closeHovered, .pressed = m_closePressed });

    if (!m_content.icon.isNull())
        painter.drawPixmap(content.x() + s_margin, content.y() + (TextArea(content.height()).height() + 2 * s_margin - s_iconSize) / 2, m_content.icon);

    auto area = TextArea(content.height());
    auto const titleFont = LoadFont(FontKind::Title);
    auto const textFont = LoadFont(FontKind::System);
    QFontMetrics const titleMetrics(titleFont);
    QFontMetrics const textMetrics(textFont);
    // One line while small. During the animation, the text is uncovered.
    bool const small = height() <= SmallHeight();
    if (m_content.text.isEmpty())
        area.setTop(area.top() + (SmallHeight() - 2 * s_border - ActionSpace() - 2 * s_margin - titleMetrics.height()) / 2);
    else
        area.setTop(area.top() + s_titleOffset); // the same in both sizes
    painter.setClipRect(area.adjusted(0, 0, 1, s_titleOffset));
    painter.setPen(ToQColor(theme[R::WindowText]));
    painter.setFont(titleFont);
    painter.drawText(area, Qt::AlignLeft | Qt::AlignTop | Qt::TextSingleLine, titleMetrics.elidedText(m_content.title, Qt::ElideRight, area.width()));
    painter.setFont(textFont);
    area.setTop(area.top() + titleMetrics.height() + s_spacing);
    auto elided = textMetrics.elidedText(m_content.text.simplified(), Qt::ElideRight, area.width());
    elided.replace(QStringLiteral(" \u2026"), QStringLiteral("\u2026"));
    if (small)
        painter.drawText(area, Qt::AlignLeft | Qt::AlignTop | Qt::TextSingleLine, elided);
    else
        LayOutText(m_content.text, textFont, area, &painter);
    painter.setClipping(false);

    auto const buttons = ActionButtons();
    for (int i = 0; i < buttons.size(); ++i) {
        BevelPainter::DrawButton(canvas, FromQRect(buttons[i]), theme, ButtonStyle::Normal, { .pressed = m_actionPressed == i });
        painter.drawText(buttons[i].adjusted(4, 0, -4, 0), Qt::AlignCenter, textMetrics.elidedText(m_content.actions[i].second, Qt::ElideRight, buttons[i].width() - 8));
    }
}

}
