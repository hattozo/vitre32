// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QFrame>
#include <QImage>
#include <QTimer>

namespace Vitre {

// Shows a picture, which can be moved with the mouse and zoomed with its wheel.
class ImageView final : public QFrame {
    Q_OBJECT
public:
    enum class Scaling { Nearest, Smooth };

    explicit ImageView(QWidget* parent = nullptr);

    // Returns why it failed, or nothing. An empty path shows nothing.
    QString Open(QString const& path);
    QImage const& Image() const { return m_image; }
    bool IsEmpty() const { return m_image.isNull(); }

    double Scale() const { return m_scale; }
    void SetScale(double);
    void Fit(bool enlarge);
    void SetScaling(Scaling);
    void SetPlain() { m_isPlain = true; } // no squares below translucent pictures
    void Transform(QTransform const&);

    QSize sizeHint() const override { return { 300, 200 }; }

Q_SIGNALS:
    void Changed();
    void DoubleClicked();

protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;

private:
    struct Frame {
        QImage image;
        int duration; // in ms
    };
    void ShowFrame(int);
    void ZoomAt(double scale, QPointF point);
    void Clamp();

    QImage m_image;
    QList<Frame> m_frames; // of an animation
    int m_frame { 0 };
    QTimer m_timer;
    double m_scale { 1 };
    bool m_isPlain { false };
    bool m_fitted { true }; // follows the size of the window
    QPointF m_offset;       // of the center
    QPointF m_grabbedAt;
    Scaling m_scaling { Scaling::Smooth };
};

}
