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

// The processor and the memory, small and large
constexpr struct {
    char const* back;
    char const* needles[2];
    QPointF middles[2];
    char const* dot;
    char const* glass;
    QPoint texts[2];
    int more[2];
    int size;
} s_looks[] = {
    { "back", { "dial", "dial_sml" }, { { 42, 58 }, { 96, 33 } }, "dialdot", "glass", { { 33, 76 }, { 89, 43 } }, { 3, 3 }, 10 },
    { "back_lrg", { "dial_lrg", "dial_lrg_sml" }, { { 68, 83 }, { 142, 51 } }, "dialdot_lrg", "glass_lrg", { { 56, 108 }, { 133, 66 } }, { 3, 5 }, 12 },
};
constexpr double s_zero = -125; // degrees; the whole scale has 250

class CpuGadget final : public Gadget {
public:
    explicit CpuGadget(int number)
        : Gadget(number, { 130, 101 }, { 198, 159 })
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
        auto const& look = s_looks[IsLarge()];
        auto const picture = [](char const* name) { return GadgetPicture(QStringLiteral("Cpu/") + QLatin1String(name) + QStringLiteral(".png")); };
        painter.drawPixmap(0, 0, picture(look.back));
        for (int i : { 0, 1 }) {
            auto const text = QStringLiteral("%1%").arg(int(std::lround(m_values[i])), 2, 10, QLatin1Char('0'));
            // With three digits, it begins further to the left.
            DrawLine(painter, QRect(look.texts[i] - QPoint(text.size() > 3 ? look.more[i] : 0, 0), QSize(60, 20)), Qt::AlignLeft, text, { look.size, Qt::white, false, "Calibri" });
        }
        for (int i : { 0, 1 })
            DrawHand(painter, picture(look.needles[i]), look.middles[i], s_zero + m_shown[i] * 2.5);
        painter.drawPixmap(0, 0, picture(look.dot));
        painter.drawPixmap(0, 0, picture(look.glass));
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
