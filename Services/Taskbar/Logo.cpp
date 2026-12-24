// SPDX-License-Identifier: BSD-2-Clause
#include "Logo.h"

#include <QImage>
#include <QPixmap>

namespace Vitre32 {

QIcon LogoIcon()
{
    static constexpr char const* rows[] = {
        "................",
        "................",
        ".....kkkkkk.....",
        "....kyyyyyyk....",
        "...kywwyyyyok...",
        "..kywwyyyyyook..",
        "..kywyyyyyyook..",
        "..kyyyyyyyyook..",
        "..kyyyyyyyoook..",
        ".kkkkkkkkkkkkkk.",
        "kbbbccbbbbccbbbk",
        "kbccbbbccbbbbcck",
        "kkkkkkkkkkkkkkkk",
        "..kbbbccbbbbbk..",
        "...kkkkkkkkkk...",
        "................",
    };
    QImage image(16, 16, QImage::Format_ARGB32);
    image.fill(Qt::transparent);
    for (int y = 0; y < 16; ++y) {
        for (int x = 0; x < 16; ++x) {
            switch (rows[y][x]) {
            case 'k':
                image.setPixelColor(x, y, QColor(0x2a1a10));
                break;
            case 'y':
                image.setPixelColor(x, y, QColor(0xf4a030));
                break;
            case 'w':
                image.setPixelColor(x, y, QColor(0xffe8a0));
                break;
            case 'o':
                image.setPixelColor(x, y, QColor(0xc85a18));
                break;
            case 'b':
                image.setPixelColor(x, y, QColor(0x2878a8));
                break;
            case 'c':
                image.setPixelColor(x, y, QColor(0x90d0f0));
                break;
            default:
                break;
            }
        }
    }
    return QIcon(QPixmap::fromImage(image));
}

}
