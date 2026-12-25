// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>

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

    explicit BarButton(bool withText = false)
    {
        setAutoRaise(true);
        setToolButtonStyle(withText ? Qt::ToolButtonTextBesideIcon : Qt::ToolButtonIconOnly);
        setIconSize({ 16, 16 });
        setFixedHeight(Height);
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    }

    // For buttons that are a menu, but do not look like one.
    void HideArrow() { m_hideArrow = true; }

    QSize sizeHint() const override
    {
        int const text = HasText() ? fontMetrics().horizontalAdvance(Text()) : 0;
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
    static constexpr int s_arrow = 13; // the part with the arrow

    bool HasText() const { return toolButtonStyle() == Qt::ToolButtonTextBesideIcon; }
    // Without the & of the menu
    QString Text() const { return text().remove(QLatin1Char('&')); }

    bool m_hideArrow { false };
};

// The line between groups of them.
class BarSeparator final : public QWidget {
public:
    BarSeparator() { setFixedSize(6, BarButton::Height); }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        auto const& theme = ThemeWatcher::Instance().Current();
        painter.fillRect(2, 2 + BarButton::Top, 1, 20, ToQColor(theme[ColorRole::ButtonShadow]));
        painter.fillRect(3, 2 + BarButton::Top, 1, 20, ToQColor(theme[ColorRole::ButtonHilight]));
    }
};

}
