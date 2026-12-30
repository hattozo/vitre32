// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "ProgramMenu.h"

#include "StartMenu.h"

#include <QMenu>

namespace Vitre {

// The start menu of Windows XP: the user on top, programs at the left and places
// at the right. "All Programs" and the documents come from the other one. With a classic
// scheme it is gray, and the user's name stands in a title without a picture.
class StartPanel final : public QMenu {
    Q_OBJECT
public:
    StartPanel(Launcher&, ShellClient&, StartMenu&, QWidget* parent);

    QSize sizeHint() const override;
    void Refresh(); // before it opens

protected:
    void showEvent(QShowEvent*) override;
    void paintEvent(QPaintEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void leaveEvent(QEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    void contextMenuEvent(QContextMenuEvent*) override;

private:
    enum class Kind { Program, Place, Line, AllPrograms, LogOff, TurnOff, User };
    struct Item {
        Kind kind;
        QRect area;
        QIcon icon {};
        QString text {};
        QString subtitle {};
        bool isBold { false };
        bool isLeft { true };
        std::function<void()> start {};
        std::function<void()> properties {}; // of a place, for its menu
        StartPlace place {};
        QMenu* menu { nullptr };
        QString id {}; // of a program
    };
    static bool IsClassic();
    void PaintClassic(QPainter&);
    void Fill();
    int ItemAt(QPoint) const;
    void Select(int item, bool opens);
    void OpenMenu(Item const&);
    void Choose(Item const&);

    Launcher& m_launcher;
    ShellClient& m_shell;
    StartMenu& m_other;
    QList<Item> m_items;
    int m_selected { -1 };
    int m_height { 0 };
    bool m_isClassic { false }; // as it was filled
    QTimer* m_opens; // a menu, once the pointer rests
};

}
