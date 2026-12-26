// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QElapsedTimer>
#include <QHash>
#include <QPixmap>
#include <QTimer>
#include <QWidget>

#include <functional>

class QAction;
class QMenu;

namespace Vitre {

// What Windows Media Player 12 shows above a video or the cover of an album: the title
// and the controls, which fade in with the pointer and out some time after it is gone.
class NowPlaying final : public QWidget {
    Q_OBJECT
public:
    struct Actions {
        QAction* shuffle;
        QAction* repeat;
        QAction* stop;
        QAction* previous;
        QAction* rewind;
        QAction* toggle; // plays or pauses
        QAction* next;
        QAction* forward;
        QAction* mute;
        QAction* fullScreen;
        QAction* library;
    };
    static bool IsAvailable(); // with the pictures of an import only

    NowPlaying(QWidget* parent, Actions const&);
    struct State {
        QStringList texts; // which take turns: the title, the artist, the album
        bool isVideo { false };
        bool isPlaying { false };
        bool isLoaded { false };
        qint64 position { 0 };
        qint64 duration { 0 };
        int volume { 100 };
        bool isMuted { false };
    };
    void Set(State const&);
    void Wake(); // the pointer has moved
    bool AreControlsShown() const { return m_goal > 0; }
    std::function<void(QPoint)> openMenu;

Q_SIGNALS:
    void SeekWanted(qint64 position);
    void VolumeWanted(int percent);
    void ShownChanged(bool);

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void leaveEvent(QEvent*) override;
    void contextMenuEvent(QContextMenuEvent*) override;
    bool event(QEvent*) override;

private:
    enum Part { Nothing, Library, Seek, Shuffle, Repeat, Stop, Back, Play, Ahead, Speaker, Arrow, Volume, FullScreen, PopupVolume, PartCount };
    QPixmap const& Picture(char const* name) const;
    // Which of the three arrangements has room
    bool IsWide() const { return width() >= 560; }
    bool HasPanel() const { return width() >= 350; }
    bool HasTime() const { return width() >= 480; }
    double Middle() const { return (width() - 1) / 2.0; }
    int Line() const { return height() - 27; } // of the controls
    QRect AreaOf(Part) const;
    Part PartAt(QPoint) const;
    QAction* ActionOf(Part) const;
    QString NameOf(Part) const;
    bool IsEnabled(Part) const;
    void Drag(QPoint);
    void DrawShades(QPainter&) const;
    void DrawTexts(QPainter&) const;
    void DrawPanel(QPainter&) const;
    void DrawControls(QPainter&) const;
    void DrawSeek(QPainter&) const;
    void DrawVolume(QPainter&, QRect const& line, Part) const;
    void Tick();

    Actions m_actions;
    State m_state;
    mutable QHash<QByteArray, QPixmap> m_pictures;
    Part m_hovered { Nothing };
    Part m_pressed { Nothing };
    bool m_isPopupOpen { false };
    double m_shown { 0 };
    double m_goal { 0 };
    double m_glow { 0 };  // around the button that plays
    int m_text { 0 };     // which of them
    double m_turn { 1 };  // how much of it is there, the rest is the one before
    qint64 m_lastTick { 0 };
    QTimer m_frames;
    QTimer m_rest;
    QTimer m_turns;
};

}
