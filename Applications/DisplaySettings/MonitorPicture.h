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
    void SetResolution(QSize);

protected:
    void paintEvent(QPaintEvent*) override;

private:
    QPixmap m_frame;
    QRect m_glass;
    QPixmap m_wallpaper;
    QString m_path;
    QString m_mode { QStringLiteral("Fill") };
    QColor m_color;
    QSize m_resolution;
};

}
