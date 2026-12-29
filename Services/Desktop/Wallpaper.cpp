// SPDX-License-Identifier: BSD-2-Clause
#include "Wallpaper.h"

#include "DesktopMenu.h"

#include <LibVitreCore/SafeMode.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>

#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QMenu>
#include <QPainter>
#include <QRandomGenerator>

#include <algorithm>
#include <filesystem>

namespace Vitre {

static std::filesystem::path SlidesFile() { return XdgPaths::SettingsFile().parent_path() / "Slides.ini"; }

SlideShow& SlideShow::Instance()
{
    static auto* const s_slides = new SlideShow;
    return *s_slides;
}

SlideShow::SlideShow()
{
    m_timer.setSingleShot(true);
    m_timer.setTimerType(Qt::VeryCoarseTimer);
    connect(&m_timer, &QTimer::timeout, this, &SlideShow::Next);
}

void SlideShow::Load(ConfigFile const& settings)
{
    QStringList slides;
    if (XdgPaths::IsSince("7")) {
        for (auto const& path : QString::fromStdString(settings.Get("Desktop", "Slides").value_or("")).split(QLatin1Char(','), Qt::SkipEmptyParts))
            slides << QString(path).replace(QLatin1String("%2C"), QLatin1String(",")).replace(QLatin1String("%25"), QLatin1String("%"));
    }
    int const interval = std::clamp(settings.GetInt("Desktop", "SlideInterval").value_or(1800), 10, 24 * 3600);
    m_shuffles = settings.GetBool("Desktop", "Shuffle").value_or(false);
    if (slides == m_slides && interval == m_interval)
        return;
    bool const isFirst = m_interval == 0;
    m_slides = slides;
    m_interval = interval;
    if (!IsOn()) {
        m_timer.stop();
        m_current.clear();
        return;
    }
    // A new session goes on where the last one was, and a new choice begins anew.
    if (auto const last = QString::fromStdString(ConfigFile::Load(SlidesFile()).value_or(ConfigFile {}).Get("Slides", "Current").value_or("")); isFirst && slides.contains(last))
        m_current = last;
    else if (!slides.contains(m_current))
        m_current = slides.first();
    m_timer.start(interval * 1000);
}

void SlideShow::Next()
{
    if (!IsOn())
        return;
    int const now = int(m_slides.indexOf(m_current));
    int next = (now + 1) % int(m_slides.size());
    if (m_shuffles)
        next = (now + 1 + QRandomGenerator::global()->bounded(int(m_slides.size()) - 1)) % int(m_slides.size());
    m_current = m_slides[next];
    ConfigFile file;
    file.Set("Slides", "Current", m_current.toStdString());
    file.Save(SlidesFile());
    m_timer.start(m_interval * 1000);
    Q_EMIT Changed();
}

static constexpr int s_fadeTime = 1000; // milliseconds

Wallpaper::Wallpaper(std::function<void()> changed)
{
    m_fade.setStartValue(0.0);
    m_fade.setEndValue(1.0);
    m_fade.setDuration(s_fadeTime);
    QObject::connect(&m_fade, &QVariantAnimation::valueChanged, &m_fade, changed);
    QObject::connect(&m_fade, &QVariantAnimation::finished, &m_fade, [this, changed] {
        m_before = {};
        changed();
    });
    QObject::connect(&SlideShow::Instance(), &SlideShow::Changed, &m_fade, [this, changed] {
        Load();
        changed();
    });
}

void Wallpaper::Load()
{
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    SlideShow::Instance().Load(settings);
    auto const path = SlideShow::Instance().IsOn() ? SlideShow::Instance().Current() : QString::fromStdString(XdgPaths::Wallpaper());
    // The last picture fades into the next one.
    if (XdgPaths::IsSince("7") && !m_shownIn.isEmpty() && (path != m_path || QString::fromStdString(settings.Get("Desktop", "WallpaperMode").value_or("Fill")) != m_mode || QColor::fromString(QString::fromStdString(settings.Get("Desktop", "Color").value_or(""))) != m_color)) {
        QPixmap before(m_shownIn);
        QPainter painter(&before);
        Draw(painter, before.rect());
        painter.end();
        m_before = before;
        m_fade.stop();
        m_fade.start();
    }
    if (path != m_path || m_original.isNull())
        m_original = path.isEmpty() ? QPixmap() : QPixmap(path);
    m_path = path;
    m_mode = QString::fromStdString(settings.Get("Desktop", "WallpaperMode").value_or("Fill"));
    m_color = QColor::fromString(QString::fromStdString(settings.Get("Desktop", "Color").value_or("")));
    m_labelShadows = settings.GetBool("Appearance", "IconLabelShadows").value_or(XdgPaths::IsSince("XP"))
        // A plain color needs none, as in the originals.
        && !(XdgPaths::IsSince("XP") && m_original.isNull());
    m_fittedTo = {};
}

QColor Wallpaper::Color() const { return m_color.isValid() ? m_color : ToQColor(ThemeWatcher::Instance().Current()[ColorRole::Background]); }

// Black, with "Safe Mode" in all corners, as in every version of Windows
static void PaintSafeMode(QPainter& painter, QRect const& area)
{
    painter.fillRect(area, Qt::black);
    painter.setPen(Qt::white);
    auto const text = QCoreApplication::translate("Desktop", "Safe Mode");
    auto const inside = area.adjusted(3, 2, -3, -2);
    for (auto const corner : { Qt::AlignTop | Qt::AlignLeft, Qt::AlignTop | Qt::AlignRight, Qt::AlignBottom | Qt::AlignLeft, Qt::AlignBottom | Qt::AlignRight })
        painter.drawText(inside, int(corner), text);
    painter.drawText(inside, int(Qt::AlignTop | Qt::AlignHCenter), QStringLiteral("Vitre32 " VITRE_VERSION));
}

void Wallpaper::Paint(QPainter& painter, QRect const& area)
{
    if (CurrentSafeMode() != SafeMode::None) {
        PaintSafeMode(painter, area);
        return;
    }
    m_shownIn = area.size();
    Draw(painter, area);
    if (m_before.isNull() || m_fade.state() != QAbstractAnimation::Running)
        return;
    painter.setOpacity(1 - m_fade.currentValue().toDouble());
    painter.drawPixmap(area.topLeft(), m_before);
    painter.setOpacity(1);
}

void Wallpaper::Draw(QPainter& painter, QRect const& area)
{
    painter.fillRect(area, Color());
    if (m_original.isNull())
        return;
    if (m_mode == QLatin1String("Tiled")) {
        painter.drawTiledPixmap(area, m_original);
        return;
    }
    if (m_fittedTo != area.size()) {
        m_fittedTo = area.size();
        m_fitted = m_mode == QLatin1String("Centered") ? m_original
                                                      : m_original.scaled(area.size(), m_mode == QLatin1String("Stretched") ? Qt::IgnoreAspectRatio : Qt::KeepAspectRatioByExpanding,
                                                            Qt::SmoothTransformation);
    }
    painter.drawPixmap(area.x() + (area.width() - m_fitted.width()) / 2, area.y() + (area.height() - m_fitted.height()) / 2, m_fitted);
}

WallpaperView::WallpaperView()
    : m_wallpaper([this] { update(); })
{
    setWindowTitle(QStringLiteral("Desktop"));
    m_wallpaper.Load();
    connect(&ThemeWatcher::Instance(), &ThemeWatcher::Changed, this, [this] {
        m_wallpaper.Load();
        update();
    });
}

void WallpaperView::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    m_wallpaper.Paint(painter, rect());
}


void WallpaperView::contextMenuEvent(QContextMenuEvent* event)
{
    QMenu menu(this);
    FillDesktopMenu(menu, m_launcher);
    menu.exec(event->globalPos());
}

}
