// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "PaintCanvas.h"

#include <QHash>
#include <QPixmap>
#include <QWidget>

class QAction;
class QMenu;
class QScrollArea;

namespace Vitre {

// The ribbon of Paint in Windows 7, which replaces the menus, the tools and the colors.
// It only shows what the window can do and calls it.
class Ribbon final : public QWidget {
    Q_OBJECT
public:
    struct Commands {
        std::function<void()> paste, pasteFrom, cut, copy, resize, rotate, editColors, newPicture, open, save, saveAs, print, pageSetup, properties, about, exit, fullScreen;
        std::function<void(int degrees)> turn;
        std::function<void(bool horizontal)> flip;
        std::function<void(char const* mode)> background;
        std::function<void(QString const&)> openRecent;
    };
    static bool IsPossible();

    Ribbon(PaintCanvas&, Commands);
    void SetColor(QColor, bool foreground);

    bool HasRulers() const { return m_rulers; }

Q_SIGNALS:
    void RulersShown(bool);
    void StatusBarShown(bool);
    void ThumbnailShown(bool);

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void leaveEvent(QEvent*) override;
    bool event(QEvent*) override;

private:
    enum class Kind { Large, Small, Tool, Check, Color, Swatch };
    struct Item {
        Kind kind;
        QRect area;
        QString text;
        QString hint;
        QString icon;
        std::function<void()> act;
        std::function<bool()> isOn {};
        std::function<bool()> isUseful {};
        std::function<void(QPoint)> menu {};
        bool isSplit { false }; // the lower half is the menu
    };
    struct Group {
        QString name;
        int left;
        int right;
    };
    void Arrange();
    int ItemAt(QPoint) const;
    void Choose(QColor, bool foreground);
    void PaintItem(QPainter&, Item const&, bool isHot, bool isPressed);
    void PaintMenuButton(QPainter&);
    void OpenFileMenu();
    void OpenMenu(QMenu&, QPoint);
    void OpenGallery(QPoint, QStringList const& icons, QStringList const& names, int columns, int size, int chosen, std::function<void(int)>);
    void OpenSizes(QPoint);
    int CurrentSize() const;
    void SetSize(int);

    PaintCanvas& m_canvas;
    Commands m_commands;
    QList<Item> m_items;
    QList<Group> m_groups;
    QList<QColor> m_own; // the third row
    int m_tab { 0 };
    int m_hot { -1 };
    int m_hotTab { -1 };
    bool m_isPressed { false };
    bool m_isLowerHalf { false };
    bool m_second { false }; // whether "Color 2" is what the colors change
    bool m_rulers { false };
    bool m_grid { false };
    bool m_status { true };
    bool m_thumbnail { false };
};

// Numbers at two sides of the picture
class Ruler final : public QWidget {
public:
    Ruler(Qt::Orientation, PaintCanvas&, QScrollArea&);
    static constexpr int Thickness = 18;

protected:
    void paintEvent(QPaintEvent*) override;

private:
    Qt::Orientation m_orientation;
    PaintCanvas& m_canvas;
    int m_pointer { -1 };
};

// The percentage, two buttons and a slider
class ZoomControl final : public QWidget {
public:
    explicit ZoomControl(PaintCanvas&);

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;

private:
    void Drag(int x);
    PaintCanvas& m_canvas;
};

}
