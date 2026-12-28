// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QColor>
#include <QPixmap>
#include <QWidget>

namespace Vitre {

// A small monitor that shows a wallpaper.
class MonitorPicture final : public QWidget {
    Q_OBJECT
public:
    MonitorPicture();

    void SetWallpaper(QString const& path);
    QString const& Wallpaper() const { return m_path; }
    void SetMode(QString const& mode);
    void SetColor(QColor const&);
    QColor const& Color() const { return m_color; }
    QRect const& Glass() const { return m_glass; } // where something else can be shown
    void SetResolution(QSize);
    // The desktop in the picture of Windows XP and Vista, instead of the color
    void ShowSample(bool show = true)
    {
        m_showsSample = show;
        update();
    }

    void SetSample(QPixmap const& picture) { m_sample = picture; }

protected:
    void paintEvent(QPaintEvent*) override;

private:
    QPixmap m_frame;
    QRect m_glass;
    QPixmap m_sample;
    bool m_showsSample { false };
    QPixmap m_wallpaper;
    QString m_path;
    QString m_mode { QStringLiteral("Fill") };
    QColor m_color;
    QSize m_resolution;
};

}
