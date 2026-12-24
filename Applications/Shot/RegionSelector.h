// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QImage>
#include <QList>
#include <QWidget>

#include <optional>

class QScreen;

namespace Vitre32 {

// Covers a screen with its own picture, for the user to mark a part of it.
class RegionSelector final : public QWidget {
    Q_OBJECT
public:
    explicit RegionSelector(QImage);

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

    QImage m_picture;
    std::optional<QPoint> m_anchor;
    std::optional<QPoint> m_mouse;
};

// Lets the user choose on any of the screens.
QImage SelectRegion(QList<std::pair<QScreen*, QImage>> const&);

}
