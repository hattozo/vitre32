// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "GlassPopup.h"

#include <LibVitreShell/Launcher.h>
#include <LibVitreWayland/ShellClient.h>

#include <QIcon>
#include <QPointer>

#include <functional>

class QMenu;

namespace Vitre {

// What a click with the right button opens above a program in Windows 7: files that
// were opened with it lately, what else it can do, and what concerns its button.
// A row of one, or a heading, which does nothing
struct JumpEntry {
    QIcon icon;
    QString text;
    std::function<void()> act;
    QString file {}; // or folder, which can be pinned to the list
    bool isPinned { false };
    bool isRecent { false };
    QString Hint() const;
};
QList<JumpEntry> JumpEntriesFor(Launcher&, QString const& id, QIcon const&);
void PinToJumps(QString const& id, QString const& file, bool isPinned);
// `run` closes everything before it does something, `changed` shows the list anew.
void FillJumpMenu(QMenu&, QString const& id, JumpEntry const&, std::function<void(std::function<void()>)> run, std::function<void()> changed);

// The same in the taskbar and in the start menu
struct JumpLook {
    static constexpr int width = 204;  // of a row
    static constexpr int row = 22;     // with a line of space above and below
    static constexpr int heading = 26;
    static constexpr int between = 2;  // by which a second heading is nearer
    static constexpr int pin = 27;     // at the right of a row

    static void PaintHeading(QPainter&, QRect const& area, QString const& text);
    static void PaintRow(QPainter&, QRect const& area, JumpEntry const&, bool isSelected, bool isOnPin, QColor text);
    static bool IsOnPin(QRect const& area, JumpEntry const&, QPoint);
};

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
    void contextMenuEvent(QContextMenuEvent*) override;
    bool event(QEvent*) override;
    void keyPressEvent(QKeyEvent*) override;

private:
    struct Item {
        QRect area; // within the content
        JumpEntry entry;
    };
    void Fill();
    void Choose(int);
    void SetSelected(QPoint);
    int ItemAt(QPoint) const;

    Launcher& m_launcher;
    QString m_id;
    QString m_name;
    QIcon m_icon;
    QList<QPointer<ShellWindow>> m_windows;
    bool m_isPinned;
    QRect m_button;
    QList<Item> m_items;
    int m_line { 0 }; // above what concerns the button
    int m_selected { -1 };
    bool m_isOnPin { false };
};

}
