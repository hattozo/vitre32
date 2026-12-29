// SPDX-License-Identifier: BSD-2-Clause
#include "Welcome.h"
#include "Banner.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/LanguageTexts.h>
#include <LibVitreQtTheme/QtTheme.h>
#include <LibVitreQtTheme/SoftText.h>
#include <LibVitreQtTheme/ThemeWatcher.h>

#include <QBitmap>
#include <QCoreApplication>
#include <QPainter>

namespace Vitre::Welcome {

// Measured from Windows XP
static constexpr int s_band = 78; // at the top
static constexpr QColor s_dark { 0x00, 0x30, 0x9c };
static constexpr QColor s_middle { 0x5a, 0x7e, 0xdc };

static constexpr QColor s_letters { 239, 247, 255 };

static QFont LargeFont(char const* family) { return SoftFont(FamilyForLanguage(family), 19); }

QPixmap Picture(char const* name)
{
    auto picture = ImportedBitmap(name);
    if (!picture.isNull())
        picture.setMask(picture.createMaskFromColor(QColor(255, 0, 255)));
    return picture;
}

bool IsAvailable()
{
    // Whatever the color scheme is
    return XdgPaths::Edition() == "XP" && !ImportedBitmap("WelcomeSelected").isNull();
}

bool IsWanted()
{
    return ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}).GetBool("Shell", "WelcomeScreen").value_or(true) && IsAvailable();
}

QPoint Middle(QSize screen) { return { screen.width() / 2 - 2, (s_band + screen.height() - Foot) / 2 }; }

static void PaintAreas(QPainter& painter, QSize screen)
{
    int const width = screen.width();
    painter.fillRect(QRect(QPoint(0, 0), screen), s_middle);
    painter.drawPixmap(0, s_band + 2, ImportedBitmap("WelcomeLight"));
    painter.fillRect(0, 0, width, s_band, s_dark);
    painter.drawPixmap(QRect(0, s_band, width, 2), ImportedBitmap("WelcomeLine"));
    // The foot is violet at the left.
    QRect const foot(0, screen.height() - Foot, width, Foot);
    QLinearGradient shade(0, 0, width, 0);
    shade.setColorAt(0, QColor(0x3e, 0x34, 0xad));
    shade.setColorAt(1, s_dark);
    painter.fillRect(foot, shade);
    painter.drawPixmap(QRect(0, foot.top(), width, 3), ImportedBitmap("WelcomeOrange"));
}

void PaintGreeting(QPainter& painter, QSize screen)
{
    PaintAreas(painter, screen);
    auto font = SoftFont(QStringLiteral("Arial"), 48, true);
    font.setBold(true);
    painter.setFont(font);
    auto const middle = Middle(screen);
    QRect const area(0, middle.y() - 40, screen.width() / 2 + 165, 80);
    auto const text = QCoreApplication::translate("Vitre::Welcome", "welcome");
    painter.setPen(QColor(49, 81, 181));
    painter.drawText(area.translated(2, 3), Qt::AlignVCenter | Qt::AlignRight, text);
    painter.setPen(s_letters);
    painter.drawText(area, Qt::AlignVCenter | Qt::AlignRight, text);
}

static void PaintLogo(QPainter& painter, QPoint middle, QString const& text)
{
    auto const logo = ImportedBitmap("WelcomeLogo");
    painter.drawPixmap(middle.x() - 20 - logo.width(), middle.y() - 63, logo);
    painter.setPen(s_letters);
    painter.setFont(LargeFont("Arial"));
    painter.drawText(QRect(10, middle.y() + 44, middle.x() - 53, 60), Qt::AlignRight | Qt::AlignTop | Qt::TextWordWrap, text);
}

void PaintBackground(QPainter& painter, QSize screen, QString const& instruction)
{
    PaintAreas(painter, screen);
    auto const middle = Middle(screen);
    auto const divider = ImportedBitmap("WelcomeDivider");
    int const height = std::min(divider.height() + 60, screen.height() - Foot - s_band - 20);
    painter.drawPixmap(QRect(middle.x(), middle.y() - height / 2, 1, height), divider);

    PaintLogo(painter, middle, instruction);
}

void PaintStatus(QPainter& painter, QSize screen, QString const& text)
{
    PaintAreas(painter, screen);
    PaintLogo(painter, Middle(screen) + QPoint(194, 0), text);
}

void PaintTile(QPainter& painter, QPoint corner, Tile const& tile)
{
    if (tile.isSelected)
        painter.drawPixmap(corner, ImportedBitmap("WelcomeSelected"));
    painter.drawPixmap(corner + QPoint(4, 4), ImportedBitmap(tile.isSelected || tile.isHovered ? "WelcomePictureHot" : "WelcomePicture"));
    painter.drawPixmap(corner + QPoint(9, 9), tile.picture);
    painter.setPen(s_letters);
    painter.setFont(LargeFont("Tahoma"));
    painter.drawText(QRect(corner + QPoint(71, 3), QSize(230, 24)), Qt::AlignVCenter | Qt::AlignLeft, painter.fontMetrics().elidedText(tile.name, Qt::ElideRight, 230));
    if (!tile.message.isEmpty()) {
        painter.setFont(LoadFont(FontKind::System));
        painter.drawText(QRect(corner + QPoint(71, 26), QSize(230, 15)), Qt::AlignVCenter | Qt::AlignLeft, painter.fontMetrics().elidedText(tile.message, Qt::ElideRight, 230));
    }
    if (tile.isSelected && tile.hasField) {
        painter.drawPixmap(corner + QPoint(68, 42), Picture("WelcomeField"));
    }
}

}
