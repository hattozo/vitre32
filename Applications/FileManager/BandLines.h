// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreTheme/StylePainter.h>

#include <QEvent>
#include <QPainter>
#include <QWidget>

namespace Vitre {

// The etched lines around the menu and the toolbars of Explorer. It lies on
// top of one of them, which must leave two pixels at its edges.
class BandLines final : public QWidget {
public:
    static constexpr int Height = 24; // of a bar, with the line above it

    BandLines(QWidget* bar, bool isLast)
        : QWidget(bar)
        , m_isLast(isLast)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        bar->setFixedHeight(Height + (isLast ? 2 : 0));
        bar->installEventFilter(this);
        setGeometry(bar->rect());
    }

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
        painter.setPen(ToQColor(theme[ColorRole::ButtonShadow]));
        painter.drawLine(0, 0, width() - 2, 0);
        painter.drawLine(0, 0, 0, height() - 1);
        painter.drawLine(width() - 2, 0, width() - 2, height() - 1);
        if (m_isLast)
            painter.drawLine(0, height() - 2, width() - 2, height() - 2);
        painter.setPen(ToQColor(theme[ColorRole::ButtonHilight]));
        painter.drawLine(1, 1, width() - 3, 1);
        painter.drawLine(1, 1, 1, height() - (m_isLast ? 3 : 1));
        painter.drawLine(width() - 1, 0, width() - 1, height() - 1);
        if (m_isLast)
            painter.drawLine(0, height() - 1, width() - 1, height() - 1);
    }

private:
    bool m_isLast;
};

}
