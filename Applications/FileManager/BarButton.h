// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreTheme/StylePainter.h>

#include <QPainter>
#include <QStyleOptionToolButton>
#include <QToolButton>

namespace Vitre {

// A button of Explorer's toolbar, whose measures come from Windows 2000: they
// differ from those of other toolbars. It is as high as the bar, of which the
// first pixels belong to the lines above.
class BarButton final : public QToolButton {
public:
    static constexpr int Height = 24;
    static constexpr int Top = 2;

    // Those of Windows XP have icons of 24 pixels, whatever the color scheme is.
    static bool IsLarge()
    {
        static bool const s_isLarge = (ThemeWatcher::Instance().Current().GetSkin() || XdgPaths::Edition() == "XP") && !QIcon::fromTheme(QStringLiteral("toolbar-back")).pixmap(24, 24).isNull() && QIcon::fromTheme(QStringLiteral("toolbar-back")).availableSizes().contains(QSize(24, 24));
        return s_isLarge;
    }
    static int HeightOf(bool mayBeLarge) { return mayBeLarge && IsLarge() ? 40 : Height; }

    explicit BarButton(bool withText = false, bool mayBeLarge = false)
        : m_isLarge(mayBeLarge && IsLarge())
    {
        setAutoRaise(true);
        setToolButtonStyle(withText ? Qt::ToolButtonTextBesideIcon : Qt::ToolButtonIconOnly);
        setIconSize(m_isLarge ? QSize(24, 24) : QSize(16, 16));
        setFixedHeight(HeightOf(mayBeLarge));
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    }

    // For buttons that are a menu, but do not look like one.
    void HideArrow() { m_hideArrow = true; }

    QSize sizeHint() const override
    {
        int const text = HasText() ? fontMetrics().horizontalAdvance(Text()) : 0;
        if (m_isLarge)
            return { 6 + 24 + (HasText() ? 4 + text : 0) + (popupMode() == MenuButtonPopup ? 6 + ArrowWidth() : menu() && !m_hideArrow ? s_arrow : 6), HeightOf(true) };
        if (popupMode() == MenuButtonPopup)
            return { (HasText() ? text + 27 : 24) + s_arrow, Height };
        if (menu() && !m_hideArrow)
            return { 37, Height };
        return { HasText() ? text + 31 : 24, Height };
    }
    QSize minimumSizeHint() const override { return sizeHint(); }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        if (m_isLarge || ThemeWatcher::Instance().Current().GetSkin()) {
            PaintSkin(painter);
            return;
        }
        painter.translate(0, Top);
        QtCanvas canvas(painter);
        int const height = Height - Top;
        auto const& theme = ThemeWatcher::Instance().Current();
        using R = ColorRole;
        QStyleOptionToolButton option;
        initStyleOption(&option);
        bool const pressed = option.state & QStyle::State_Sunken;
        bool const checked = isChecked();
        bool const hovered = isEnabled() && (option.state & QStyle::State_MouseOver);
        bool const split = popupMode() == MenuButtonPopup;
        auto const box = [&](Rect const& r, bool sunken) {
            canvas.FillRect({ r.x, r.y, r.width, 1 }, theme[sunken ? R::ButtonShadow : R::ButtonHilight]);
            canvas.FillRect({ r.x, r.y, 1, r.height }, theme[sunken ? R::ButtonShadow : R::ButtonHilight]);
            canvas.FillRect({ r.x, r.Bottom() - 1, r.width, 1 }, theme[sunken ? R::ButtonHilight : R::ButtonShadow]);
            canvas.FillRect({ r.Right() - 1, r.y, 1, r.height }, theme[sunken ? R::ButtonHilight : R::ButtonShadow]);
        };
        int const mainWidth = split ? width() - s_arrow : width();
        if (checked && !hovered)
            canvas.FillDither({ 2, 2, mainWidth - 4, height - 4 }, theme[R::ButtonFace], theme[R::ButtonHilight]);
        if (hovered || checked || pressed) {
            box({ 0, 0, mainWidth, height }, checked || pressed);
            if (split)
                box({ mainWidth, 0, s_arrow, height }, pressed && (option.activeSubControls & QStyle::SC_ToolButtonMenu));
        }
        int const shift = checked || pressed ? 1 : 0;
        int const left = (HasText() && !split ? 5 : 4) + shift;
        auto const mode = !isEnabled() ? QIcon::Disabled : hovered ? QIcon::Active : QIcon::Normal;
        painter.drawPixmap(left, 3 + shift, icon().pixmap(QSize(17, 17), devicePixelRatio(), mode, checked ? QIcon::On : QIcon::Off));
        if (HasText()) {
            QRect const place((split ? 22 : 23) + shift, shift, width(), height - 2);
            if (!isEnabled()) {
                painter.setPen(ToQColor(theme[R::ButtonHilight]));
                painter.drawText(place.translated(1, 1), Qt::AlignVCenter | Qt::AlignLeft, Text());
            }
            painter.setPen(ToQColor(theme[isEnabled() ? R::ButtonText : R::ButtonShadow]));
            painter.drawText(place, Qt::AlignVCenter | Qt::AlignLeft, Text());
        }
        if (split || (menu() && !m_hideArrow)) {
            int const x = split ? mainWidth + 4 : 22;
            auto const arrow = [&](int dx, int dy, Color color) {
                for (int i = 0; i < 3; ++i)
                    canvas.FillRect({ x + dx + i, 10 + dy + i, 5 - 2 * i, 1 }, color);
            };
            if (!isEnabled())
                arrow(1, 1, theme[R::ButtonHilight]);
            arrow(0, 0, theme[isEnabled() ? R::ButtonText : R::ButtonShadow]);
        }
    }

private:
    void PaintSkin(QPainter& painter)
    {
        QtCanvas canvas(painter);
        auto const& theme = ThemeWatcher::Instance().Current();
        QStyleOptionToolButton option;
        initStyleOption(&option);
        ButtonState state;
        state.enabled = isEnabled();
        state.hovered = isEnabled() && (option.state & QStyle::State_MouseOver);
        state.pressed = option.state & QStyle::State_Sunken;
        state.checked = isChecked();
        bool const split = popupMode() == MenuButtonPopup;
        int const arrow = ArrowWidth();
        int const mainWidth = split ? width() - arrow : width();
        int const room = m_isLarge ? height() - 2 : height(); // without the lines below
        Rect const all { 0, 0, width(), room };
        StylePainter::DrawButton(canvas, { all.x, all.y, mainWidth, all.height }, theme, ButtonStyle::Tool, state);
        if (split)
            StylePainter::DrawButton(canvas, { mainWidth, all.y, arrow, all.height }, theme, ButtonStyle::Tool, state);
        int const size = iconSize().width();
        int const left = m_isLarge ? 6 : 4;
        auto const mode = !isEnabled() ? QIcon::Disabled : state.hovered ? QIcon::Active : QIcon::Normal;
        auto const pixmap = icon().pixmap(QSize(size, size), devicePixelRatio(), mode);
        painter.drawPixmap(left, (room - size) / 2, pixmap);
        painter.setPen(ToQColor(theme[isEnabled() ? ColorRole::ButtonText : ColorRole::GrayText]));
        if (HasText())
            painter.drawText(QRect(left + size + (size == 18 ? 5 : 4), 0, width(), room - (size == 18 ? 2 : 0)), Qt::AlignVCenter | Qt::AlignLeft, Text());
        if (split || (menu() && !m_hideArrow))
            StylePainter::DrawArrow(canvas, { width() - arrow - (split ? 0 : 2), 0, s_arrow, room }, Arrow::Down, 3, theme[isEnabled() ? ColorRole::ButtonText : ColorRole::GrayText]);
    }

    bool const m_isLarge;
    static constexpr int s_arrow = 13; // the part with the arrow
    // Beside a text, the original has more space.
    int ArrowWidth() const { return m_isLarge && HasText() ? 16 : s_arrow; }

    bool HasText() const { return toolButtonStyle() == Qt::ToolButtonTextBesideIcon; }
    // Without the & of the menu
    QString Text() const { return text().remove(QLatin1Char('&')); }

    bool m_hideArrow { false };
};

// The line between groups of them.
class BarSeparator final : public QWidget {
public:
    BarSeparator() { setFixedSize(BarButton::IsLarge() ? 2 : 6, BarButton::HeightOf(true)); }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        auto const& theme = ThemeWatcher::Instance().Current();
        if (auto const* skin = theme.GetSkin()) {
            painter.fillRect(BarButton::IsLarge() ? 0 : 2, 1, 1, height() - 2, ToQColor(skin->ColorOf("rebar.band", "edgeshadowcolor", theme[ColorRole::ButtonShadow])));
            return;
        }
        int const high = BarButton::IsLarge() ? height() - 9 : 20;
        int const left = BarButton::IsLarge() ? 0 : 2;
        painter.fillRect(left, 2 + BarButton::Top, 1, high, ToQColor(theme[ColorRole::ButtonShadow]));
        painter.fillRect(left + 1, 2 + BarButton::Top, 1, high, ToQColor(theme[ColorRole::ButtonHilight]));
    }
};

}
