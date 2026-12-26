// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreGlass/GlassBars.h>

namespace Vitre {

// The buttons of the Photo Gallery on the glass below a picture
class PhotoFoot final : public GlassFoot {
    Q_OBJECT
public:
    struct Actions {
        QAction* in;
        QAction* out;
        QAction* original;
        QAction* fit;
        QAction* previous;
        QAction* next;
        QAction* left;
        QAction* right;
        QAction* trash;
    };
    explicit PhotoFoot(QWidget& window);
    void Connect(Actions const&);
    void SetScale(double, bool hasPicture);

Q_SIGNALS:
    void SlideShowWanted();
    void Zoomed(double scale);

protected:
    void PaintBelow(QPainter&) override;
    void resizeEvent(QResizeEvent*) override;

private:
    void OpenZoom(); // a slider above the button

    QList<std::pair<PictureButton*, int>> m_buttons; // and how far from the middle
    PictureButton* m_zoom;
    PictureButton* m_play;
    double m_scale { 1 };
};

}
