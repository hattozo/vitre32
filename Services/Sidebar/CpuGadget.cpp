// SPDX-License-Identifier: BSD-2-Clause
#include "Gadget.h"

#include <LibVitreCore/SysInfo.h>
#include <LibVitreShell/Launcher.h>

#include <QCoreApplication>
#include <QMouseEvent>
#include <QPainter>
#include <QTimer>

#include <algorithm>
#include <cmath>

namespace Vitre {

namespace {

constexpr QPointF s_processor(43, 56.5);
constexpr QPointF s_memory(96, 31.5);
constexpr double s_zero = -125; // degrees; the whole scale has 250

class CpuGadget final : public Gadget {
public:
    explicit CpuGadget(int number)
        : Gadget(number, { 130, 101 })
        , m_times(SysInfo::ReadCpuTimes().value_or(SysInfo::CpuTimes {}))
    {
        connect(&m_second, &QTimer::timeout, this, &CpuGadget::Measure);
        connect(&m_move, &QTimer::timeout, this, &CpuGadget::Move);
        m_move.setInterval(33);
        m_second.start(1000);
        Measure();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        painter.drawPixmap(0, 0, GadgetPicture(QStringLiteral("Cpu/back.png")));
        for (int i : { 0, 1 }) {
            auto const needle = GadgetPicture(i == 0 ? QStringLiteral("Cpu/dial.png") : QStringLiteral("Cpu/dial_sml.png"));
            painter.save();
            painter.translate(i == 0 ? s_processor : s_memory);
            painter.rotate(s_zero + m_shown[i] * 2.5);
            painter.drawPixmap(QPointF(-needle.width() / 2.0, -needle.height() / 2.0), needle);
            painter.restore();
        }
        painter.drawPixmap(0, 0, GadgetPicture(QStringLiteral("Cpu/dialdot.png")));
        auto letters = font();
        letters.setFamily(QStringLiteral("Calibri"));
        letters.setPixelSize(12);
        painter.setFont(letters);
        painter.setPen(Qt::white);
        painter.drawText(QRectF(s_processor.x() - 16, 76, 32, 14), Qt::AlignCenter, QStringLiteral("%1%").arg(int(std::lround(m_values[0])), 2, 10, QLatin1Char('0')));
        painter.drawText(QRectF(s_memory.x() - 15, 43, 32, 14), Qt::AlignCenter, QStringLiteral("%1%").arg(int(std::lround(m_values[1])), 2, 10, QLatin1Char('0')));
        painter.drawPixmap(0, 0, GadgetPicture(QStringLiteral("Cpu/glass.png")));
    }

    void mouseDoubleClickEvent(QMouseEvent*) override { Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/SystemMonitor") }); }

private:
    void Measure()
    {
        if (auto const now = SysInfo::ReadCpuTimes()) {
            m_values[0] = std::clamp(SysInfo::CpuUsage(m_times, *now) * 100, 0.0, 100.0);
            m_times = *now;
        }
        if (auto const memory = SysInfo::ReadMemory(); memory && memory->totalBytes)
            m_values[1] = 100 - 100 * double(memory->availableBytes) / double(memory->totalBytes);
        setToolTip(tr("CPU usage %1%\nRandom access memory (RAM) %2%").arg(std::lround(m_values[0])).arg(std::lround(m_values[1])));
        m_move.start();
        update();
    }

    // The needles need a moment.
    void Move()
    {
        bool isMoving = false;
        for (int i : { 0, 1 }) {
            double const left = m_values[i] - m_shown[i];
            m_shown[i] = std::abs(left) < 0.5 ? m_values[i] : m_shown[i] + left / 5;
            isMoving = isMoving || m_shown[i] != m_values[i];
        }
        if (!isMoving)
            m_move.stop();
        update();
    }

    QTimer m_second;
    QTimer m_move;
    SysInfo::CpuTimes m_times;
    double m_values[2] {}; // percent
    double m_shown[2] {};
};

}

Gadget* MakeCpuGadget(int number) { return new CpuGadget(number); }

}
