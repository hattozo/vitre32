// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreShell/Launcher.h>
#include <LibVitreWayland/ShellClient.h>

#include <QAbstractButton>
#include <QHash>
#include <QTimer>
#include <QWidget>

namespace Vitre {

class ThumbnailBar;

// The buttons of Windows 7: one for each program, with a large icon, whether it
// runs or is only pinned there.
class SuperBar final : public QWidget {
    Q_OBJECT
public:
    SuperBar(Launcher&, ShellClient&, QWidget& taskbar);

    bool IsPinned(QString const& id) const { return m_pinned.contains(id); }
    void SetPinned(QString const& id, bool);

    // How strong the light of a program is, as its icon has it
    static QColor ColorOf(QIcon const&);

Q_SIGNALS:
    void Dropped(); // after dragging, which is no click
    void WindowMenuRequested(Vitre::ShellWindow*, QPoint);

protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void showEvent(QShowEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void contextMenuEvent(QContextMenuEvent*) override;
    void leaveEvent(QEvent*) override;

private:
    struct Program {
        QString key; // the id of its .desktop file, or else the name that its windows have
        QString id;  // empty without such a file
        QString name;
        QIcon icon;
        QColor light;
        QList<ShellWindow*> windows;
        double glow { 0 }; // how far the pointer has lit it up, from 0 to 1
    };

    void Load();
    void Rebuild();
    void TellPlaces();
    int Step() const;
    QRect AreaOf(int) const;
    int ItemAt(QPoint) const;
    void SetHovered(int);
    void Click(int);
    void StartAgain(Program const&);
    void ShowWindows(int, bool atOnce);
    void OpenJumpList(int);
    void PaintButton(QPainter&, Program const&, QRect const&, bool isHot, bool isPressed);
    QString KeyOf(ShellWindow const&);

    Launcher& m_launcher;
    ShellClient& m_shell;
    QWidget& m_taskbar;
    ThumbnailBar* m_thumbnails;
    QStringList m_pinned;
    QList<Program> m_programs;
    QTimer m_rebuild;
    QTimer m_fade;
    QPoint m_pointer;
    QPoint m_pressedAt;
    int m_hovered { -1 };
    int m_pressed { -1 };
    int m_openMenu { -1 };
    bool m_isDragging { false };
};

// At the end of the taskbar. A click hides all windows, or brings them back.
class ShowDesktopButton final : public QAbstractButton {
public:
    ShowDesktopButton();
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent*) override;
};

}
