// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Camera.h"

#include <QImage>
#include <QList>
#include <QPolygonF>
#include <QWidget>

#include <optional>

class QScreen;

namespace Vitre {

// Covers a screen with its own picture, for the user to mark a part of it.
class RegionSelector final : public QWidget {
    Q_OBJECT
public:
    RegionSelector(QImage, ShotOptions const&);

Q_SIGNALS:
    void Selected(QImage const&); // null if cancelled

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    void leaveEvent(QEvent*) override;

private:
    QRect Region() const;
    QImage FreeForm() const; // white around the line

    QImage m_picture;
    ShotOptions m_options;
    QPolygonF m_line;
    std::optional<QPoint> m_anchor;
    std::optional<QPoint> m_mouse;
};

// Lets the user choose on any of the screens.
QImage SelectRegion(QList<std::pair<QScreen*, QImage>> const&, ShotOptions const&);

}
