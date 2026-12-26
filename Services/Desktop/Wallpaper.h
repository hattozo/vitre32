// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreShell/Launcher.h>

#include <QColor>
#include <QPixmap>
#include <QTimer>
#include <QVariantAnimation>
#include <QWidget>

#include <functional>

class QPainter;

namespace Vitre {

// The background of the desktop. From the settings file:
//
//   [Desktop]
//   Wallpaper=/path/to/picture.png
//   WallpaperMode=Fill      or Stretched, Centered, Tiled
//   Color=#505050           instead of the theme's
//   Slides=/a/picture.jpg,/another.jpg   several, one after another (since Windows 7),
//                           each with %2C for a comma
//   SlideInterval=1800      seconds for each
//   Shuffle=false
// Which of several pictures is shown now, the same on all screens
class SlideShow final : public QObject {
    Q_OBJECT
public:
    static SlideShow& Instance();
    void Load(ConfigFile const&);
    bool IsOn() const { return m_slides.size() > 1; }
    QString Current() const { return m_current; }
    void Next();

Q_SIGNALS:
    void Changed();

private:
    SlideShow();
    QStringList m_slides;
    QString m_current;
    bool m_shuffles { false };
    int m_interval { 0 };
    QTimer m_timer;
};

class Wallpaper {
public:
    // `changed` is called for each step of the way from one picture to the next.
    explicit Wallpaper(std::function<void()> changed);
    // Reads the settings again.
    void Load();
    QColor Color() const; // behind the picture
    bool HasLabelShadows() const { return m_labelShadows; }
    void Paint(QPainter&, QRect const& area);
    QString const& Path() const { return m_path; }

private:
    void Draw(QPainter&, QRect const& area);

    QVariantAnimation m_fade; // since Windows 7
    QPixmap m_before;         // all of the area with the last picture
    QSize m_shownIn;
    QString m_path;
    QString m_mode;
    QColor m_color;
    bool m_labelShadows { false };
    QPixmap m_original;
    QPixmap m_fitted;
    QSize m_fittedTo;
};

// Only the background with its menu, for the screens without icons.
class WallpaperView final : public QWidget {
    Q_OBJECT
public:
    WallpaperView();

protected:
    void paintEvent(QPaintEvent*) override;
    void contextMenuEvent(QContextMenuEvent*) override;

private:
    Wallpaper m_wallpaper;
    Launcher m_launcher;
};

}
