// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QAbstractButton>
#include <QPixmap>
#include <QSlider>

class QHBoxLayout;
class QMenu;

namespace Vitre {

// What the Photo Gallery and Media Player 11 of Windows Vista have in common: a
// black bar at the top, and controls on the glass below the content.

// Whether the version is Vista or later, with the pictures for it
bool HasGlassBars();
// What is behind pictures and lists there
inline constexpr QColor GlassContentColor { 238, 243, 250 };

// Several states of a button side by side in one picture: disabled, normal, with the
// pointer over it, and pressed.
class PictureButton final : public QAbstractButton {
    Q_OBJECT
public:
    PictureButton(QPixmap strip, QString const& name, QWidget* parent, int states = 4);
    // From a picture of its own for each state, in the same order. Null ones show the
    // normal one.
    PictureButton(QList<QPixmap> states, QString const& name, QWidget* parent);
    void SetPictures(QList<QPixmap> states);
    QSize sizeHint() const override;
    void Follow(QAction&); // it does the same, and is only enabled with it

protected:
    void paintEvent(QPaintEvent*) override;
    void enterEvent(QEnterEvent*) override { update(); }
    void leaveEvent(QEvent*) override { update(); }

private:
    QList<QPixmap> m_states;
};


class DarkBar final : public QWidget {
    Q_OBJECT
public:
    static constexpr int Height = 35;
    explicit DarkBar(QWidget* parent = nullptr);
    // At the left: back and forward, in a hollow of their own
    void AddTravel(QAction& back, QAction& forward);
    QAbstractButton* AddButton(QString const& text, QPixmap const& strip = {}, QMenu* = nullptr);
    // One of several pages, of which one is chosen
    QAbstractButton* AddTab(QString const& text);
    void AddStretch();

protected:
    void paintEvent(QPaintEvent*) override;

private:
    QHBoxLayout* m_row;
};

// The glass at the bottom of a window, which goes on from its border. There is one
// for each window. Its children lie on it.
class GlassFoot : public QWidget {
    Q_OBJECT
public:
    GlassFoot(QWidget& window, int height);
    // Without, the window has its usual border, such as on the whole screen.
    void Show(bool);

protected:
    void paintEvent(QPaintEvent*) override;
    bool eventFilter(QObject*, QEvent*) override;
    virtual void PaintBelow(QPainter&) { } // what is on the glass, but below the children

private:
    void Tell();

    QWidget& m_window;
};

}
