// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QColor>
#include <QPixmap>

namespace Vitre {

// The colors and pictures that Windows XP gives its folders, for each color of the
// visual style. With a classic scheme, only the pictures count.
struct ShellStyle {
    char const* directory;
    QColor paneTop;     // the pane beside the files, from here
    QColor paneBottom;  // to here
    QColor page;        // of the Control Panel
    QColor edge;        // at its left, which becomes the color of the page
    QColor banner;      // above a category
    QColor title;       // "Pick a task..."
    QColor link;
    QColor hotLink;
    QColor specialHot;  // on a dark title
    QColor strip;       // around the picture of a filmstrip

    static ShellStyle const& Current();
    enum Picture { MusicIcon = 10, Music, MusicLarge, PicturesIcon, Pictures, PicturesLarge, SearchIcon, Search, SearchLarge, VideoIcon, Video, VideoLarge, ControlIcon, Computer = 25, Control };
    // Without a new import, there is none.
    static QPixmap Get(Picture);
};

}
