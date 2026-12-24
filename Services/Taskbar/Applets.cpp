// SPDX-License-Identifier: BSD-2-Clause
#include "Applets.h"

#include <LibVitre32Core/SysInfo.h>
#include <LibVitre32QtTheme/QtCanvas.h>
#include <LibVitre32QtTheme/ThemeWatcher.h>
#include <LibVitre32Theme/BevelPainter.h>

#include <QMouseEvent>
#include <QPainter>
#include <QTimer>

#include <algorithm>
#include <cmath>
#include <deque>

namespace Vitre32 {

namespace {

class GraphApplet final : public IApplet {
public:
    enum class Kind { Cpu, Memory };
    explicit GraphApplet(Kind kind)
        : m_kind(kind)
        , m_lastTimes(SysInfo::ReadCpuTimes().value_or(SysInfo::CpuTimes {}))
    {
        Update();
    }

    int WidthForHeight(int) const override { return s_samples + 2; }
    std::chrono::milliseconds UpdateInterval() const override { return std::chrono::seconds(1); }

    std::string Tooltip() const override
    {
        auto const percent = std::to_string(std::lround((m_values.empty() ? 0 : m_values.back()) * 100)) + '%';
        return (m_kind == Kind::Cpu ? "CPU usage: " : "Memory usage: ") + percent;
    }

    bool Update() override
    {
        double value = 0;
        if (m_kind == Kind::Cpu) {
            if (auto const now = SysInfo::ReadCpuTimes()) {
                value = SysInfo::CpuUsage(m_lastTimes, *now);
                m_lastTimes = *now;
            }
        } else if (auto const memory = SysInfo::ReadMemory(); memory && memory->totalBytes) {
            value = 1 - double(memory->availableBytes) / double(memory->totalBytes);
        }
        m_values.push_back(std::clamp(value, 0.0, 1.0));
        if (m_values.size() > s_samples)
            m_values.pop_front();
        return true;
    }

    void Paint(Canvas& canvas, Rect const& rect, Theme const& theme) override
    {
        BevelPainter::DrawFrame(canvas, rect, theme, FrameStyle::SunkenPanel);
        auto const inner = rect.Shrunken(1);
        canvas.FillRect(inner, Color::FromRgb(0));
        auto const color = Color::FromRgb(m_kind == Kind::Cpu ? 0x00bb00 : 0x00bbbb);
        int x = inner.Right() - int(m_values.size());
        for (double value : m_values) {
            int const height = int(std::lround(value * inner.height));
            canvas.FillRect({ x++, inner.Bottom() - height, 1, height }, color);
        }
    }

private:
    static constexpr std::size_t s_samples = 28;
    Kind m_kind;
    SysInfo::CpuTimes m_lastTimes;
    std::deque<double> m_values;
};

}

std::vector<AppletInfo> SystemApplets::Applets() const { return { { "cpu", "CPU Usage" }, { "memory", "Memory Usage" } }; }

std::unique_ptr<IApplet> SystemApplets::CreateApplet(std::string const& id)
{
    if (id == "cpu")
        return std::make_unique<GraphApplet>(GraphApplet::Kind::Cpu);
    if (id == "memory")
        return std::make_unique<GraphApplet>(GraphApplet::Kind::Memory);
    return nullptr;
}

AppletWidget::AppletWidget(std::unique_ptr<IApplet> applet, int height, QWidget* parent)
    : QWidget(parent)
    , m_applet(std::move(applet))
{
    setFixedSize(m_applet->WidthForHeight(height), height);
    setToolTip(QString::fromStdString(m_applet->Tooltip()));
    if (auto const interval = m_applet->UpdateInterval(); interval.count() > 0) {
        auto* timer = new QTimer(this);
        connect(timer, &QTimer::timeout, this, [this] {
            if (m_applet->Update())
                update();
            setToolTip(QString::fromStdString(m_applet->Tooltip()));
        });
        timer->start(interval);
    }
}

void AppletWidget::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    QtCanvas canvas(painter);
    m_applet->Paint(canvas, FromQRect(rect()), ThemeWatcher::Instance().Current());
}

void AppletWidget::mousePressEvent(QMouseEvent* event)
{
    m_applet->OnClick(event->button() == Qt::RightButton ? MouseButton::Right
            : event->button() == Qt::MiddleButton        ? MouseButton::Middle
                                                         : MouseButton::Left);
}

}
