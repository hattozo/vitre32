// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QColor>
#include <QImage>
#include <QObject>
#include <QPolygonF>
#include <QRect>
#include <QWidget>

#include <memory>
#include <optional>
#include <vector>

namespace Vitre {

enum class SnipKind { FreeForm, Rectangular, Window, FullScreen };

class SnipVeil;

// Everything stands still while something is chosen: each screen shows its own picture,
// with a white veil above it, as in the original.
class SnipSelector final : public QObject {
    Q_OBJECT
public:
    SnipSelector(SnipKind, QColor ink, bool hasVeil);
    ~SnipSelector() override;

    // False if this desktop doesn't let programs see the screen
    bool Begin();
    void SetKind(SnipKind);
    void SetInk(QColor ink, bool hasVeil);
    SnipKind Kind() const { return m_kind; }
    // Outline: the line that was drawn, in the picture
    struct Snip {
        QImage picture;
        QPoint place; // on the screens
        QPolygonF outline;
    };
    Snip WholeScreen() const;

Q_SIGNALS:
    void Started(); // to draw
    void Selected(Vitre::SnipSelector::Snip const&);
    void Cancelled();

private:
    friend class SnipVeil;

    SnipKind m_kind;
    QColor m_ink;
    bool m_hasVeil;
    QList<QRect> m_windows; // from the front
    std::vector<std::unique_ptr<SnipVeil>> m_veils;
};

// On one screen
class SnipVeil final : public QWidget {
    Q_OBJECT
public:
    SnipVeil(SnipSelector&, QScreen&, QImage);
    void KindChanged();
    QImage const& Picture() const { return m_picture; }

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    void leaveEvent(QEvent*) override;

private:
    QRect Region() const;
    QRect WindowAt(QPoint) const;
    void Take(QRect const&, QPolygonF const& line = {});
    void Reset();

    SnipSelector& m_selector;
    QRect const m_area; // of the screen
    QImage const m_picture;
    QPixmap m_veiled;
    std::optional<QPoint> m_anchor;
    QPoint m_mouse;
    QPolygonF m_line;
    QRect m_window;
};

}
