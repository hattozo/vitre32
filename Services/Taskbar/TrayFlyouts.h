// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "GlassPopup.h"

#include <LibVitreShell/Battery.h>
#include <LibVitreShell/Brightness.h>

#include <QIcon>

#include <memory>


class QRadioButton;

namespace Vitre {

class LevelMeter;
class Volume;
class VolumeSlider;

// The slider that the loudspeaker in the tray of Windows Vista opens
class VolumeFlyout final : public GlassPopup {
    Q_OBJECT
public:
    VolumeFlyout(Volume&, QWidget* parent);
    ~VolumeFlyout() override;

    static char const* IconFor(Volume const&);

protected:
    void PaintContent(QPainter&, QRect const&) override;
    void showEvent(QShowEvent*) override;
    void hideEvent(QHideEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void wheelEvent(QWheelEvent*) override;

private:
    QRect MuteButton() const;
    QRect DeviceIcon() const;
    void Update();

    Volume& m_volume;
    VolumeSlider* m_slider;
    GlassLink* m_mixer;
    std::unique_ptr<LevelMeter> m_meter; // only while someone looks
    bool m_isPressed { false };
};

// What the battery there opens: how full it is, and the power plans
class BatteryFlyout final : public GlassPopup {
    Q_OBJECT
public:
    explicit BatteryFlyout(QWidget* parent);

    void SetStatus(Battery::Status const&);
    // The picture for how full it is, of 32 pixels
    static QPixmap LargePicture(Battery::Status const&);

protected:
    void PaintContent(QPainter&, QRect const&) override;
    void showEvent(QShowEvent*) override;

private:
    class Check;
    int LinkArea() const;

    Check* m_warn;
    Battery::Status m_status;
    Brightness* m_brightness { nullptr }; // since Windows 7
    bool m_hasBrightness { false };
    QList<QRadioButton*> m_plans;
    QList<GlassLink*> m_links;
};

// The card that Windows Vista shows instead of a tooltip for the battery and the
// network, once the pointer rests there
class TrayCard final : public QWidget {
public:
    explicit TrayCard(QWidget& icon);

    // `label` and `value` stand below, and may be empty.
    void SetContents(QPixmap const& picture, QString const& title, QString const& text, QString const& label = {}, QString const& value = {});
    void Open();

protected:
    void paintEvent(QPaintEvent*) override;

private:
    QWidget& m_icon;
    QPixmap m_picture;
    QString m_title;
    QString m_text;
    QString m_label;
    QString m_value;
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
