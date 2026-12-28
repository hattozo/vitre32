// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QFileInfo>
#include <QImage>
#include <QWidget>

namespace Vitre {

// The upper part of the view Filmstrip of Windows XP: the chosen picture, and below it
// buttons for the one before and after it and to turn it
class FilmPreview final : public QWidget {
    Q_OBJECT
public:
    explicit FilmPreview(QWidget* parent);
    static constexpr int Strip = 160; // the height that is left for the small pictures
    void SetPicture(QFileInfo const&);

    // Turns the file itself, without loss if a program for that is there. False if it could
    // not be written.
    static bool Turn(QString const& path, bool clockwise);

Q_SIGNALS:
    void StepWanted(int by);
    void OpenWanted();
    void Turned();

protected:
    void paintEvent(QPaintEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void leaveEvent(QEvent*) override;
    bool event(QEvent*) override;

private:
    enum Button { Before, After, TurnRight, TurnLeft, Count };
    QRect PlaceOf(int button) const;
    QRect PictureArea() const;
    int At(QPoint) const;
    void TurnIt(bool clockwise);

    QFileInfo m_file;
    QImage m_picture;
    int m_wanted { 0 }; // counts what is read in the background
    int m_hovered { -1 };
    int m_pressed { -1 };
};

}
