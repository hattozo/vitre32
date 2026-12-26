// SPDX-License-Identifier: BSD-2-Clause
#include "Common.h"

#include <LibVitreCore/XdgPaths.h>

#include <QAction>
#include <QMenu>

#include <algorithm>

namespace Vitre {

static std::filesystem::path GamesFile() { return XdgPaths::SettingsFile().parent_path() / "Games.ini"; }

ConfigFile LoadGames() { return ConfigFile::Load(GamesFile()).value_or(ConfigFile {}); }

void SaveGames(char const* section, std::initializer_list<std::pair<char const*, std::string>> values)
{
    auto file = LoadGames();
    for (auto const& [key, value] : values)
        file.Set(section, key, value);
    file.Save(GamesFile());
}

QImage GameSheet(char const* name)
{
    auto const base = std::string("Bitmaps/Games/") + name;
    if (auto const drawn = XdgPaths::FindResource(base + ".png"))
        return QImage(QString::fromStdString(drawn->string())).convertToFormat(QImage::Format_ARGB32_Premultiplied);
    auto const colors = XdgPaths::FindResource(base + ".jpg");
    if (!colors)
        return {};
    auto image = QImage(QString::fromStdString(colors->string())).convertToFormat(QImage::Format_ARGB32_Premultiplied);
    auto const holes = XdgPaths::FindResource(base + "Alpha.png");
    if (!holes)
        return image;
    auto const alpha = QImage(QString::fromStdString(holes->string())).convertToFormat(QImage::Format_Grayscale8);
    if (alpha.size() != image.size())
        return {};
    // The colors are black where it is transparent, but JPEG is not exact.
    for (int y = 0; y < image.height(); ++y) {
        auto* line = reinterpret_cast<QRgb*>(image.scanLine(y));
        auto const* opacity = alpha.constScanLine(y);
        for (int x = 0; x < image.width(); ++x) {
            int const a = opacity[x];
            line[x] = qRgba(std::min(qRed(line[x]), a), std::min(qGreen(line[x]), a), std::min(qBlue(line[x]), a), a);
        }
    }
    return image;
}

QAction* AddAction(QMenu& menu, QString const& text, QKeySequence const& shortcut, QObject* receiver, std::function<void()> const& action)
{
    auto* added = menu.addAction(text);
    added->setShortcut(shortcut);
    QObject::connect(added, &QAction::triggered, receiver, [action] { action(); });
    return added;
}

}
