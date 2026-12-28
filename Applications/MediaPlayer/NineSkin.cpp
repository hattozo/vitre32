// SPDX-License-Identifier: BSD-2-Clause
#include "NineSkin.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/Banner.h>

#include <QBitmap>
#include <QHash>
#include <QPainter>

namespace Vitre {

static QImage Load(QString const& name)
{
    return ImportedBitmap(("Player9/" + name).toLatin1().constData()).toImage().convertToFormat(QImage::Format_ARGB32);
}

static QImage Clear(QImage image)
{
    for (int y = 0; y < image.height(); ++y) {
        auto* line = reinterpret_cast<QRgb*>(image.scanLine(y));
        for (int x = 0; x < image.width(); ++x) {
            if ((line[x] & 0xffffff) == 0xff00ff)
                line[x] = 0;
        }
    }
    return image;
}

bool NineSkin::IsAvailable()
{
    static bool const isThere = XdgPaths::Edition() == "XP" && XdgPaths::FindResource("Bitmaps/Player9/1952.png") && XdgPaths::FindResource("Bitmaps/Player9/Tools.png")
        && ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}).Get("MediaPlayer", "Look").value_or("") != "Classic";
    return isThere;
}

void NineSkin::SetWanted(bool isWanted)
{
    auto settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    settings.Set("MediaPlayer", "Look", isWanted ? "" : "Classic");
    settings.Save(XdgPaths::SettingsFile());
}

QPixmap const& NineSkin::Piece(int number)
{
    static QHash<int, QPixmap> all;
    auto known = all.find(number);
    if (known == all.end())
        known = all.insert(number, QPixmap::fromImage(Clear(Load(QString::number(number)))));
    return *known;
}

QImage const& NineSkin::Map(int number)
{
    static QHash<int, QImage> all;
    auto known = all.find(number);
    if (known == all.end())
        known = all.insert(number, Load(QString::number(number)));
    return *known;
}

QRgb NineSkin::ColorAt(QImage const& map, QPoint at)
{
    QRgb const color = map.rect().contains(at) ? map.pixel(at) & 0xffffff : 0xff00ff;
    return color == 0xff00ff ? 0 : color;
}

static QPixmap Cut(char const* strip, int number)
{
    static QHash<QString, QImage> all;
    auto& image = all[QLatin1String(strip)];
    if (image.isNull())
        image = Clear(Load(QLatin1String(strip)));
    return QPixmap::fromImage(image.copy(number * 16, 0, 16, 16));
}

QIcon NineSkin::Tool(int number)
{
    QIcon icon(Cut("Tools", number));
    icon.addPixmap(Cut("ToolsOff", number), QIcon::Disabled);
    return icon;
}

QIcon NineSkin::Small(int number) { return Cut("Tree", number); }

NineSlider::NineSlider(Kind kind)
    : m_kind(kind)
{
    setOrientation(Qt::Horizontal);
    setAttribute(Qt::WA_Hover);
    setFocusPolicy(Qt::NoFocus);
    if (kind == Kind::Volume)
        setFixedSize(73, 18);
    else
        setFixedHeight(13);
}

void NineSlider::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    bool const isVolume = m_kind == Kind::Volume;
    auto const& thumb = NineSkin::Piece(isVolume ? (isSliderDown() ? 1887 : underMouse() ? 1886 : 1885) : (isSliderDown() ? 1884 : underMouse() ? 1883 : 1882));
    auto const& full = NineSkin::Piece(isVolume ? 1895 : 1881);
    double const part = maximum() > minimum() ? double(sliderPosition() - minimum()) / (maximum() - minimum()) : 0;
    int const left = int(part * (width() - thumb.width()) + 0.5);
    if (isEnabled()) {
        // Green up to where it is
        int const filled = left + thumb.width() / 2;
        for (int x = 0; x < filled; x += full.width())
            painter.drawPixmap(x, 0, full, 0, 0, std::min(filled - x, full.width()), full.height());
        painter.drawPixmap(left, (height() - thumb.height()) / 2, thumb);
    } else if (isVolume) {
        painter.drawPixmap(left, (height() - thumb.height()) / 2, thumb);
    }
}

}
