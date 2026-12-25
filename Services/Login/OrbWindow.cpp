// SPDX-License-Identifier: BSD-2-Clause
#include "OrbWindow.h"

#include <LibVitreCore/ConfigFile.h>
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

static constexpr int s_justStarted = 60; // seconds
#ifdef CLOCK_BOOTTIME
static constexpr clockid_t s_sinceStart = CLOCK_BOOTTIME;
#else
static constexpr clockid_t s_sinceStart = CLOCK_MONOTONIC;
#endif

bool OrbWindow::IsWanted(QString const& state)
{
    if (!LogonView::IsAvailable() || ImportedBitmap("Orb1").isNull() || qEnvironmentVariableIsSet("VITRE_SECOND_LOGIN"))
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
    for (auto const* name : { "Orb1", "Orb2", "Orb3", "Orb4" })
        m_pictures << ImportedBitmap(name);
    QPixmap nothing(300, 300);
    nothing.fill(Qt::black);
    m_pictures << nothing;
    m_timer.setInterval(16);
    connect(&m_timer, &QTimer::timeout, this, [this] {
        if (m_clock.elapsed() >= s_end)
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
