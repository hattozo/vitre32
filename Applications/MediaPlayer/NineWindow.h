// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "NineLibrary.h"
#include "NineSkin.h"

#include <QImage>
#include <QTimer>
#include <QWidget>

class QMenu;

namespace Vitre {

// All of Media Player 9 in Windows XP: a window with a shape of its own, or within an
// ordinary one with a menu. The places are those of the page in wmploc.dll that
// describes it, and the pictures its own.
class NineWindow final : public QWidget {
    Q_OBJECT
public:
    struct Actions {
        QAction* play; // or pause
        QAction* stop;
        QAction* previous;
        QAction* next;
        QAction* mute;
        QAction* rewind;
        QAction* forward;
        QAction* shuffle;
        QAction* fullScreen;
        QMenu* menu; // everything
        QMenu* visualizations;
        std::function<void(int by)> changeVisualization;
        std::function<QString()> visualization;
        std::function<void(QString const& address)> openAddress;
        std::function<void()> useOtherLook;
    };
    enum class Page { Now, Guide, FromDisc, Library, Radio, ToDisc, Premium, Skins };

    // Takes over all of the widgets.
    NineWindow(QWidget& screen, QWidget& list, JumpSlider& position, JumpSlider& volume, Actions, NineLibrary::Commands);
    static constexpr QSize Usual { 678, 482 };

    void ShowPage(Page);
    Page Shown() const { return m_page; }
    NineLibrary& Library() { return *m_library; }
    void SetPlace(QString const& name, bool isMusic); // where the files come from

    struct State {
        bool isLoaded { false };
        bool isPlaying { false };
        bool isPaused { false };
        bool isVideo { false };
        bool isMuted { false };
        QString status;
        QString title;
        QString artist;
        QString album;
        QString time;
    };
    void Set(State const&);
    void SetCover(QImage const&);
    void ShowControls(bool); // in full screen

Q_SIGNALS:
    void FrameWanted(bool); // an ordinary window or not

protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override { Arrange(); }
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void contextMenuEvent(QContextMenuEvent*) override;
    void leaveEvent(QEvent*) override;
    void changeEvent(QEvent*) override;
    bool event(QEvent*) override;

private:
    enum class Part { None, Frame, Tasks, Handle, More, Task, Places, Minimize, Maximize, Close, Rewind, Forward, Play, Stop, Previous, Next, Mute, Shuffle, Colors, Mode, Resize, Options, VisualizationBack, VisualizationNext, Info, Full, ListMenu };
    struct Hot {
        Part part { Part::None };
        int number { 0 }; // of the task
        bool operator==(Hot const&) const = default;
    };
    int Left() const { return m_hasTasks && !IsFull() ? 0 : -84; } // of the picture with the tasks
    QRect Content() const;
    int VisibleTasks() const;
    Hot At(QPoint) const;
    QRect PlaceOf(Hot const&) const;
    QString TipOf(Hot const&) const;
    void Press(Hot const&);
    void Arrange();
    void PaintFrame(QPainter&);
    void PaintTasks(QPainter&);
    void PaintFoot(QPainter&);
    void PaintNow(QPainter&);
    void PaintOther(QPainter&);
    bool HasFrame() const { return !(window()->windowFlags() & Qt::FramelessWindowHint); }
    bool IsFull() const { return window()->isFullScreen(); }

    QWidget& m_screen;
    QWidget& m_list;
    JumpSlider& m_position;
    JumpSlider& m_volume;
    Actions m_actions;
    NineLibrary* m_library;
    QWidget* m_radio;
    QWidget* m_skins;
    Page m_page { Page::Now };
    bool m_hasTasks { true };
    bool m_hasInfo { true }; // the cover and the list at the right
    bool m_hasControls { true };
    State m_state;
    QPixmap m_cover;
    QString m_place;
    bool m_isMusic { false };
    Hot m_hot;
    Hot m_pressed;
    QTimer m_words; // of the status, which take turns
    int m_word { 0 };
};

}
