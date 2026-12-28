// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "GlassPopup.h"

#include <LibVitreShell/Launcher.h>
#include <LibVitreWayland/ShellClient.h>

#include <QIcon>

#include <functional>

namespace Vitre {

// What a click with the right button opens above a program in Windows 7: files that
// were opened with it lately, what else it can do, and what concerns its button.
// A row of one, or a heading, which does nothing
struct JumpEntry {
    QIcon icon;
    QString text;
    std::function<void()> act;
};
QList<JumpEntry> JumpEntriesFor(Launcher&, QString const& id, QIcon const&);

class JumpList final : public GlassPopup {
    Q_OBJECT
public:
    JumpList(Launcher&, QString const& id, QString const& name, QIcon const&, QList<ShellWindow*> const&, bool isPinned, QWidget* taskbar);

    void Open(QRect const& button); // its place on the screen
    // While the button of the mouse is held, which was pressed on the taskbar
    void PointAt(QPoint global);
    void LetGo(QPoint global);

Q_SIGNALS:
    void PinWanted(bool);

protected:
    void PaintContent(QPainter&, QRect const&) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void leaveEvent(QEvent*) override;
    void keyPressEvent(QKeyEvent*) override;

private:
    struct Item {
        QRect area; // within the content
        QIcon icon;
        QString text;
        std::function<void()> act; // null for a heading
    };
    void Choose(int);
    int ItemAt(QPoint) const;

    QList<Item> m_items;
    int m_line { 0 }; // above what concerns the button
    int m_selected { -1 };
};

}
