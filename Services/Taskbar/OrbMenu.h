// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "JumpList.h"
#include "ProgramMenu.h"
#include "StartMenu.h"

#include <QMenu>
#include <QPixmap>
#include <QScrollBar>
#include <QSet>
#include <QTimer>
#include <QVariantAnimation>

class QLineEdit;

namespace Vitre {

class FileSearch;

// One that can come slowly
class FadingScrollBar final : public QScrollBar {
public:
    explicit FadingScrollBar(QWidget* parent)
        : QScrollBar(Qt::Vertical, parent)
    {
    }
    void SetFade(double fade)
    {
        m_fade = fade;
        // Qt takes scroll bars for opaque, and would leave out what lies below.
        setAttribute(Qt::WA_OpaquePaintEvent, fade >= 1);
        update();
    }
    double Fade() const { return m_fade; }

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    double m_fade { 1 };
};

// The start menu of Windows Vista: programs at the left, which "All Programs" and
// the search replace in their place, and folders at the right on dark glass, with a
// picture above them that changes. What there is comes from StartMenu. With a classic
// scheme it is gray, with other measures.
class OrbMenu final : public QMenu {
    Q_OBJECT
public:
    OrbMenu(Launcher&, ShellClient&, StartMenu&, QWidget* parent);

    QSize sizeHint() const override;
    void Refresh(); // before it opens
    // How much of it is above the panel, for the picture
    static int Overhang();

protected:
    void showEvent(QShowEvent*) override;
    void hideEvent(QHideEvent*) override;
    void paintEvent(QPaintEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void leaveEvent(QEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void contextMenuEvent(QContextMenuEvent*) override;
    bool event(QEvent*) override;
    bool eventFilter(QObject*, QEvent*) override;

private:
    enum class View { Main, Programs, Results };
    enum class Kind { JumpHeading, JumpRow, Program, Row, Heading, Message, Place, Line, Switch, Sleep, Lock, More, User };
    struct Item {
        Kind kind;
        QRect area;
        QIcon icon {};
        QString text {};
        QString subtitle {};
        QString hint {}; // the tooltip
        std::function<void()> start {};
        std::function<void()> properties {}; // of a place, for its menu
        StartPlace place {};
        QMenu* menu { nullptr };
        QString id {};     // of a program
        ProgramShortcut shortcut {};
        QString file {};   // that was found
        QString folder {}; // in All Programs: that it opens
        int depth { 0 };
        bool scrolls { false }; // with the list
        bool hasJumps { false }; // files and tasks beside it, in Windows 7
        JumpEntry jump {};       // one of those
    };
    void Fill();
    void AddPlaces();
    void AddMain();
    void AddPrograms();
    void AddFolder(QMenu const&, QString const& path, int depth, int& y);
    void AddResults();
    // The jump list of a program takes the place of the folders.
    void OpenJumps(QString const& id);
    int Width() const;
    void TellPlace(); // where there is glass
    void SetWide(); // at once
    QPixmap Fitted(QPixmap const&, int from) const;
    void SetView(View);
    void SetSelected(int item);
    void UpdateScrollBar(int bottom); // of what there is
    void EnsureVisible(int item);
    QRect Shown(Item const&) const; // where it is after scrolling
    int ItemAt(QPoint) const;
    bool IsForKeys(Item const&) const;
    bool HandleKey(QKeyEvent&);
    void Step(int by);
    void Choose(int item);
    void OpenRecent(Item const&);
    void OpenPowerMenu(Item const&);
    void SwitchPicture(QIcon const&);
    void Paint(QPainter&);
    void PaintNow(QPainter&); // with what fades
    QPixmap Rendered();
    void PaintItem(QPainter&, Item const&, bool isSelected);
    void PaintPicture(QPainter&);
    void PaintClassic();
    void PaintClassicItem(QPainter&, Item const&, bool isSelected);
    void TakeMeasures(); // of the visual style
    QStringList Pinned() const;
    void SetPinned(QStringList const&);

    Launcher& m_launcher;
    ShellClient& m_shell;
    StartMenu& m_other;
    FileSearch* m_files;
    QList<QAction*> m_aliases; // for the results
    QLineEdit* m_search;
    FadingScrollBar* m_scrollBar;
    View m_view { View::Main };
    QList<Item> m_items;
    int m_selected { -1 };
    bool m_isPressed { false };
    QString m_jumps; // the program whose jump list is open
    bool m_isOnPin { false };
    QVariantAnimation m_jumpFade; // to a jump list, between two and back
    QPixmap m_jumpBefore;
    int m_beforeWidth { 0 };
    double m_wide { 0 }; // how much is there now of the space for it
    double m_wideFrom { 0 };
    bool m_hidesPicture { false };
    QSet<QString> m_openFolders;
    QTimer m_opens;   // a menu, once the pointer rests
    QTimer m_changes; // the picture, in the same way
    QVariantAnimation m_fade;
    QVariantAnimation m_viewFade; // from one list to another
    QPixmap m_viewBefore;
    QRect m_fades; // where it does so, or everywhere
    QPixmap m_picture; // null for that of the user
    QPixmap m_pictureBefore;
    QPixmap m_user; // of whoever has logged on
    QIcon m_nextPicture;
};

}
