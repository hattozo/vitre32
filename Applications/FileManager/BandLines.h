// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreTheme/StylePainter.h>

#include <QEvent>
#include <QPainter>
#include <QWidget>

namespace Vitre {

// The etched lines around the menu and the toolbars of Explorer, and the grip
// at their left. It lies on top of one of them, which must leave room.
class BandLines final : public QWidget {
public:
    static constexpr int Height = 24; // of a bar, with the line above it
    static constexpr int Left = 11;   // where its contents may begin
    static constexpr int Below = 5;  // the end of the last one, and some space
    static constexpr int FlagWidth = 38;

    BandLines(QWidget* bar, bool isLast, int height = Height)
        : QWidget(bar)
        , m_isLast(isLast)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        if (IsSkinned())
            bar->setFixedHeight(isLast ? 22 : height); // the lines are at the bottom
        else
            bar->setFixedHeight(height + (isLast ? Below : 0));
        bar->installEventFilter(this);
        setGeometry(bar->rect());
    }

    // Those of Windows XP are the same with a classic scheme, in other colors.
    static bool IsSkinned() { return ThemeWatcher::Instance().Current().GetSkin() || XdgPaths::Edition() == "XP"; }

    // Windows' flag at the right, which has a line of its own.
    void SetFlag(QPixmap const& flag) { m_flag = flag; }

protected:
    bool eventFilter(QObject* object, QEvent* event) override
    {
        if (event->type() == QEvent::Resize || event->type() == QEvent::Show || event->type() == QEvent::ChildAdded) {
            setGeometry(parentWidget()->rect());
            raise();
        }
        return QWidget::eventFilter(object, event);
    }

    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        auto const& theme = ThemeWatcher::Instance().Current();
        int const flag = width() - (IsSkinned() ? 0 : 2) - FlagWidth;
        if (!m_flag.isNull())
            painter.drawPixmap(flag, IsSkinned() ? 0 : 2, m_flag);
        if (IsSkinned()) {
            // One pale line below each. Windows XP locks them, so they have no grip.
            auto const* skin = theme.GetSkin();
            auto const shadow = ToQColor(skin ? skin->ColorOf("rebar.band", "edgeshadowcolor", theme[ColorRole::ButtonShadow]) : theme[ColorRole::ButtonShadow]);
            if (!m_isLast) {
                painter.fillRect(0, height() - 2, width(), 1, shadow);
                painter.fillRect(0, height() - 1, width(), 1, Qt::white);
            }
            if (!m_flag.isNull())
                painter.fillRect(flag - 1, 0, 1, height() - 2, shadow);
            return;
        }
        painter.setPen(ToQColor(theme[ColorRole::ButtonShadow]));
        painter.drawLine(0, 0, width() - 2, 0);
        painter.drawLine(0, 0, 0, Height - 1);
        painter.drawLine(width() - 2, 0, width() - 2, Height - 1);
        if (m_isLast)
            painter.drawLine(0, Height, width() - 2, Height);
        if (!m_flag.isNull())
            painter.drawLine(flag - 2, 2, flag - 2, Height - 1);
        painter.setPen(ToQColor(theme[ColorRole::ButtonHilight]));
        painter.drawLine(1, 1, width() - 3, 1);
        painter.drawLine(1, 1, 1, Height - 1);
        painter.drawLine(width() - 1, 0, width() - 1, Height - 1 + m_isLast);
        if (m_isLast)
            painter.drawLine(0, Height + 1, width() - 1, Height + 1);
        if (!m_flag.isNull())
            painter.drawLine(flag - 1, 2, flag - 1, Height - 1);
        // The grip
        painter.drawLine(4, 4, 5, 4);
        painter.drawLine(4, 4, 4, 20);
        painter.setPen(ToQColor(theme[ColorRole::ButtonShadow]));
        painter.drawLine(6, 4, 6, 21);
        painter.drawLine(4, 21, 6, 21);
    }

private:
    bool m_isLast;
    QPixmap m_flag;
};

}
