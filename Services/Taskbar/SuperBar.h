// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreShell/Launcher.h>
#include <LibVitreWayland/ShellClient.h>

#include <QAbstractButton>
#include <QHash>
#include <QPointer>
#include <QTimer>
#include <QVariantMap>
#include <QWidget>

namespace Vitre {

class JumpList;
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

private Q_SLOTS:
    // What programs tell of their progress, as Unity had it
    void HearProgress(QString const& id, QVariantMap const&);

private:
    struct Item {
        QString key; // the id of its .desktop file, or else the name that its windows have
        QString slot; // the same, or with a window, if each of them has a button
        QString id;  // empty without such a file
        QString name;
        QIcon icon;
        qint64 ownIcon { 0 }; // the key of that of the window, if its program is unknown
        QColor light;
        QList<ShellWindow*> windows;
        bool hasLabel { false }; // it is for one window, with the title
        double glow { 0 };       // how far the pointer has lit it up, from 0 to 1
        double shown { 0 };      // new ones fade in, and those that go out
        double launch { -1 };    // milliseconds since the user started it, or less than 0
        bool isLeaving { false };
        int slide { 0 };         // how far beside its place it was at `slidSince`, from where it glides there
        qint64 slidSince { 0 };
    };

    void Load();
    void Rebuild();
    void Fill(Item&) const;
    void TellPlaces();
    void Animate();
    static bool IsFlashing(Item const&);
    static int SlideOf(Item const&);
    static bool IsSliding(Item const&);
    void Drag();
    int DraggedPlace() const;
    void StartAnimation();
    int LabelWidth() const;
    QRect AreaOf(int) const;
    int ItemAt(QPoint) const;
    void SetHovered(int);
    void Click(int);
    void StartAgain(Item&);
    void ShowWindows(int, bool atOnce);
    void OpenJumpList(int);
    void PaintButton(QPainter&, Item const&, QRect const&, bool isHot, bool isPressed);
    QString KeyOf(ShellWindow const&) const;

    Launcher& m_launcher;
    ShellClient& m_shell;
    QWidget& m_taskbar;
    ThumbnailBar* m_thumbnails;
    QStringList m_pinned;
    QList<Item> m_items;
    QHash<QString, double> m_progress; // by id
    QTimer m_rebuild;
    QTimer m_animation;
    QPoint m_pointer;
    QPoint m_pressedAt;
    bool m_hasLabels { false };
    bool m_isSmall { false };
    bool m_isFirst { true };
    int m_hovered { -1 };
    int m_pressed { -1 };
    int m_openMenu { -1 };
    QPointer<JumpList> m_list; // while a button that was pressed is dragged up to it
    bool m_isDragging { false };
    int m_dragStart { 0 };  // where the button was then
    QPoint m_dragOrigin;    // and the pointer
    QString m_dropped;      // the slot of the last one, which stays above the others
};

// At the end of the taskbar. A click hides all windows, or brings them back, and
// resting there looks through them.
class ShowDesktopButton final : public QAbstractButton {
public:
    explicit ShowDesktopButton(ShellClient&);
    QSize sizeHint() const override;

    static bool Peeks();

protected:
    void paintEvent(QPaintEvent*) override;
    void enterEvent(QEnterEvent*) override;
    void leaveEvent(QEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void contextMenuEvent(QContextMenuEvent*) override;

private:
    ShellClient& m_shell;
    QTimer m_rests;
};

}
