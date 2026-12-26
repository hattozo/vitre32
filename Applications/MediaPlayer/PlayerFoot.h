// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreGlass/GlassBars.h>
#include <LibVitreMedia/JumpSlider.h>

namespace Vitre {

class Covers;

// The position or the volume in Media Player 11, as a thin line with a blue thumb
class GlassSlider final : public JumpSlider {
    Q_OBJECT
public:
    enum class Kind { Position, Volume };
    explicit GlassSlider(Kind);

protected:
    void paintEvent(QPaintEvent*) override;
    void enterEvent(QEnterEvent*) override { update(); }
    void leaveEvent(QEvent*) override { update(); }

private:
    Kind m_kind;
};

// The controls of Media Player 11 on the glass at the bottom
class PlayerFoot final : public GlassFoot {
    Q_OBJECT
public:
    struct Actions {
        QAction* shuffle;
        QAction* repeat;
        QAction* stop;
        QAction* previous;
        QAction* toggle; // plays or pauses
        QAction* next;
        QAction* mute;
        QAction* fullScreen;
        QAction* compact;
    };
    static constexpr int Height = 59;
    // Takes over the sliders.
    PlayerFoot(QWidget& window, JumpSlider& position, JumpSlider& volume, Actions const&);
    void SetPlaying(bool);
    void SetTexts(QString const& title, QString const& time);
    void SetCover(QString const& file, Covers&); // of what is played, in Windows 7

protected:
    void PaintBelow(QPainter&) override;
    void resizeEvent(QResizeEvent*) override;

private:
    void UpdateVolume();

    JumpSlider& m_position;
    JumpSlider& m_volume;
    QAction& m_mute;
    QList<std::pair<PictureButton*, QPoint>> m_buttons; // from the middle and the top
    PictureButton* m_play;
    PictureButton* m_speaker;
    PictureButton* m_full;
    PictureButton* m_small;
    Covers* m_covers { nullptr };
    QString m_file;
    QString m_title;
    QString m_time;
};

}
