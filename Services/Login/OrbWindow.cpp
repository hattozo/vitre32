// SPDX-License-Identifier: BSD-2-Clause
#include "OrbWindow.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/Banner.h>
#include <LibVitreShell/LogonView.h>

#include <QPainter>
#include <QSysInfo>

#include <algorithm>

#include <time.h>

namespace Vitre {

// When each picture has replaced the one before, in milliseconds
static constexpr struct {
    int from;
    int to;
} s_steps[] = { { 0, 350 }, { 350, 850 }, { 1050, 1400 }, { 1450, 1950 }, { 2000, 2450 } };
static constexpr int s_end = 2600;
// That of Windows 7: 15 pictures in a second
static constexpr int s_flagStep = 67;
static constexpr int s_flagEnd = 5200;
static constexpr int s_flagFade = 500;

static constexpr int s_justStarted = 60; // seconds
#ifdef CLOCK_BOOTTIME
static constexpr clockid_t s_sinceStart = CLOCK_BOOTTIME;
#else
static constexpr clockid_t s_sinceStart = CLOCK_MONOTONIC;
#endif

bool OrbWindow::IsWanted()
{
    if (!LogonView::IsAvailable() || (ImportedBitmap("Orb1").isNull() && ImportedBitmap("BootFlag").isNull()))
        return false;
    // What Windows 7 shows in its place belongs to the boot screen, which may have done so.
    if (XdgPaths::IsSince("7") && qEnvironmentVariableIsSet("VITRE_HAD_BOOT_SCREEN"))
        return false;
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    return settings.GetBool("Login", "ShowOrb").value_or(XdgPaths::Edition() == "Vista");
}

bool OrbWindow::IsFirst(QString const& state)
{
    if (qEnvironmentVariableIsSet("VITRE_SECOND_LOGIN"))
        return false;
    auto const start = QSysInfo::bootUniqueId().toStdString();
    auto file = ConfigFile::Load(state.toStdString()).value_or(ConfigFile {});
    if (start.empty() || file.Get("Last", "Start").value_or("") == start)
        return false;
    file.Set("Last", "Start", start);
    if (file.Save(state.toStdString()))
        return true;
    // Nobody would remember it, and it would come back after each session.
    timespec running {};
    return ::clock_gettime(s_sinceStart, &running) == 0 && running.tv_sec < s_justStarted;
}

OrbWindow::OrbWindow()
{
    setWindowTitle(QStringLiteral("Vitre32"));
    setCursor(Qt::BlankCursor);
    setAttribute(Qt::WA_OpaquePaintEvent);
    if (XdgPaths::IsSince("7"))
        m_flag = ImportedBitmap("BootFlag");
    for (auto const* name : { "Orb1", "Orb2", "Orb3", "Orb4" })
        m_pictures << ImportedBitmap(name);
    QPixmap nothing(300, 300);
    nothing.fill(Qt::black);
    m_pictures << nothing;
    m_timer.setInterval(16);
    connect(&m_timer, &QTimer::timeout, this, [this] {
        if (m_clock.elapsed() >= (m_flag.isNull() ? s_end : s_flagEnd))
            Finish();
        else
            update();
    });
    m_timer.start();
}

void OrbWindow::Finish()
{
    if (!m_timer.isActive())
        return;
    m_timer.stop();
    Q_EMIT Done();
}

void OrbWindow::paintEvent(QPaintEvent*)
{
    if (!m_clock.isValid())
        m_clock.start(); // now that it can be seen
    QPainter painter(this);
    painter.fillRect(rect(), Qt::black);
    auto const now = m_clock.elapsed();
    if (!m_flag.isNull()) {
        // Four lights that become the flag, which then glows
        int const side = m_flag.width();
        int const frame = std::min(int(now / s_flagStep), m_flag.height() / side - 1);
        QPoint const corner((width() - side) / 2, height() / 2 - side + 20);
        painter.setOpacity(std::clamp(double(s_flagEnd - now) / s_flagFade, 0.0, 1.0));
        painter.drawPixmap(corner, m_flag, QRect(0, frame * side, side, side));
        auto large = font();
        large.setPixelSize(24);
        painter.setFont(large);
        painter.setPen(Qt::white);
        painter.drawText(QRect(0, corner.y() + side + 26, width(), 40), Qt::AlignHCenter | Qt::AlignTop, tr("Starting Windows"));
        return;
    }
    QImage mixed(300, 300, QImage::Format_ARGB32_Premultiplied);
    mixed.fill(Qt::black);
    QPainter mixer(&mixed);
    for (int i = 0; i < m_pictures.size(); ++i) {
        if (now < s_steps[i].from)
            break;
        mixer.setOpacity(std::min(1.0, double(now - s_steps[i].from) / (s_steps[i].to - s_steps[i].from)));
        mixer.drawPixmap(0, 0, m_pictures[i]);
    }
    mixer.end();
    painter.drawImage((width() - 300) / 2, (height() - 300) / 2, mixed);
}

}
