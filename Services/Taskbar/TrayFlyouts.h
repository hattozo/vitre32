// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "GlassPopup.h"

#include <QIcon>

class QSlider;

namespace Vitre {

class Volume;

// The slider that the loudspeaker in the tray of Windows Vista opens
class VolumeFlyout final : public GlassPopup {
    Q_OBJECT
public:
    VolumeFlyout(Volume&, QWidget* parent);

    static char const* IconFor(Volume const&);

protected:
    void PaintContent(QPainter&, QRect const&) override;
    void showEvent(QShowEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void wheelEvent(QWheelEvent*) override;

private:
    QRect MuteButton() const;
    void Update();

    Volume& m_volume;
    QSlider* m_slider;
    GlassLink* m_mixer;
};

// What the network icon there opens: what the computer is connected to
class NetworkFlyout final : public GlassPopup {
    Q_OBJECT
public:
    explicit NetworkFlyout(QWidget* parent);

    struct Contents {
        QString title;
        QString name;
        QString access;
        QIcon icon;
        bool hasWireless { false };
    };
    void Show(Contents const&, QWidget& icon);

Q_SIGNALS:
    void ViewNetworks();

protected:
    void PaintContent(QPainter&, QRect const&) override;
    void showEvent(QShowEvent*) override;

private:
    Contents m_contents;
    GlassLink* m_connect;
    GlassLink* m_center;
};

}
