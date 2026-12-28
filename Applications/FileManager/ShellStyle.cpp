// SPDX-License-Identifier: BSD-2-Clause
#include "ShellStyle.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/ThemeWatcher.h>

#include <QPixmapCache>

namespace Vitre {

// From the UIFILE resources of shellstyle.dll
static ShellStyle const s_blue { "Blue", 0x7ba2e7, 0x6375d6, 0x6375d6, 0x94bbff, 0x3366cc, 0xd6dff5, 0x215dc6, 0x428eff, 0x428eff, 0xeef2fb };
static ShellStyle const s_olive { "Olive", 0xccd9ad, 0xa5bd84, 0xa5bd84, 0xd7deba, 0x96a867, 0xe0e7b8, 0x56662d, 0x72921d, 0xe0e7b8, 0xf8f9f3 };
static ShellStyle const s_silver { "Silver", 0xc4c8d4, 0xb1b3c8, 0xb1b3c8, 0xcfd1dd, 0x777792, 0xdfe5f7, 0x3f3d3d, 0x7e7c7c, 0xe6e6e6, 0xeeeeee };

ShellStyle const& ShellStyle::Current()
{
    static ShellStyle const classic = [] {
        auto style = s_blue;
        style.directory = "Classic";
        return style;
    }();
    auto const& theme = ThemeWatcher::Instance().Current();
    if (!theme.GetSkin())
        return classic;
    auto const name = QString::fromStdString(theme.SkinName());
    return name.contains(QLatin1String("homestead"), Qt::CaseInsensitive) ? s_olive : name.contains(QLatin1String("metallic"), Qt::CaseInsensitive) ? s_silver : s_blue;
}

QPixmap ShellStyle::Get(Picture number)
{
    auto const name = QStringLiteral("Bitmaps/Shell/%1/%2.png").arg(QLatin1String(Current().directory)).arg(int(number));
    QPixmap picture;
    if (QPixmapCache::find(name, &picture))
        return picture;
    if (auto const file = XdgPaths::FindResource(name.toStdString()))
        picture.load(QString::fromStdString(file->string()));
    QPixmapCache::insert(name, picture);
    return picture;
}

}
