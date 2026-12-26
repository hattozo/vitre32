// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QImage>
#include <QThreadPool>
#include <QVideoFrame>
#include <QVideoSink>
#include <QWidget>

namespace Vitre {

// A video that is an ordinary part of the window, so that others can lie above it, also
// half transparent. QVideoWidget has a surface of its own, which is above everything.
class VideoPicture final : public QWidget {
    Q_OBJECT
public:
    explicit VideoPicture(QWidget* parent);
    ~VideoPicture() override;
    QVideoSink* Sink() { return &m_sink; }
    void SetAspect(Qt::AspectRatioMode);

protected:
    void paintEvent(QPaintEvent*) override;

private:
    void Convert();

    QVideoSink m_sink;
    QVideoFrame m_next; // while another is converted. Those between are left out.
    QImage m_picture;
    Qt::AspectRatioMode m_aspect { Qt::KeepAspectRatio };
    bool m_isBusy { false };
    QThreadPool m_thread; // one, as Qt keeps what it needs for each
};

}
