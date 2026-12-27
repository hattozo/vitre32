// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QList>
#include <QPixmap>
#include <QWidget>

#include <functional>

class QMenu;

namespace Vitre {

// The ribbon of WordPad in Windows 7, all places measured in the real one. It only shows
// what the window says and calls it.
class WordRibbon final : public QWidget {
    Q_OBJECT
public:
    enum class Kind { Large, Small, Text, Check };
    struct Item {
        Kind kind;
        int tab;
        QRect area;
        QString text;  // below, or beside
        QString hint;
        QString icon;
        std::function<void()> act;
        std::function<bool()> isOn {};
        std::function<bool()> isUseful {};
        std::function<void(QMenu&)> menu {}; // with an arrow
        bool isSplit { false };              // only the arrow opens it
        std::function<QColor()> color {};    // a bar of it below the picture
    };
    struct Entry { // of the menu behind the button at the left
        QString icon;
        QString text;
        std::function<void()> act; // a line without
    };

    WordRibbon(QWidget& font, QWidget& size);
    static bool IsPossible(); // whether the pictures were imported
    static QPixmap Picture(QString const& name);
    void SetItems(QList<Item>);
    void SetEntries(QList<Entry> entries) { m_entries = std::move(entries); }
    std::function<QStringList()> recent;
    std::function<void(QString const&)> openRecent;
    static constexpr int Height = 117;

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override { mousePressEvent(event); }
    void mouseMoveEvent(QMouseEvent*) override;
    void leaveEvent(QEvent*) override;
    bool event(QEvent*) override;

private:
    int ItemAt(QPoint) const;
    bool IsOnArrow(Item const&, QPoint) const;
    void PaintItem(QPainter&, Item const&, bool isHot, bool isPressed) const;
    void ShowTab(int);
    void OpenEntries();

    QWidget& m_font;
    QWidget& m_size;
    QList<Item> m_items;
    QList<Entry> m_entries;
    int m_tab { 0 };
    int m_hot { -1 };
    int m_hotTab { -1 };
    bool m_isPressed { false };
};

}
