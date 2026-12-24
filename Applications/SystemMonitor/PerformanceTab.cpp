// SPDX-License-Identifier: BSD-2-Clause
#include "Tabs.h"

#include <LibVitre32Shell/HumanSize.h>

#include <QDateTime>
#include <QGridLayout>
#include <QGroupBox>
#include <QLabel>
#include <QLocale>
#include <QVBoxLayout>

#include <cstdlib>
#include <ctime>

namespace Vitre32 {

static QString Size(double bytes) { return HumanSize(qint64(bytes)); }

// One at least, for all processors together.
static std::vector<SysInfo::CpuTimes> ReadTimes()
{
    auto times = SysInfo::ReadCoreTimes();
    if (times.empty())
        times.push_back(SysInfo::ReadCpuTimes().value_or(SysInfo::CpuTimes {}));
    return times;
}

PerformanceTab::PerformanceTab()
    : m_last(ReadTimes())
    , m_memory(new GraphWidget({ { ColorRole::SyntaxComment, [](double bytes) { return tr("Used and cached: %1").arg(Size(bytes)); } },
          { ColorRole::SyntaxPreprocessorStatement, [](double bytes) { return tr("Used: %1").arg(Size(bytes)); } } }))
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 4, 4, 4);
    auto* cpu = new QGroupBox(tr("CPU usage"));
    auto* grid = new QGridLayout(cpu);
    grid->setSpacing(6);
    int const count = int(m_last.size());
    int const perRow = count <= 16 ? 4 : 8;
    for (int i = 0; i < count; ++i) {
        auto* graph = new GraphWidget({ { ColorRole::SyntaxPreprocessorStatement, [](double percent) { return tr("Total: %1%").arg(qRound(percent)); } },
            { ColorRole::SyntaxPreprocessorValue, [](double percent) { return tr("Kernel: %1%").arg(qRound(percent)); } } });
        graph->setMinimumHeight(count <= 4 ? 80 : 44);
        graph->setToolTip(count == 1 ? tr("All processors") : tr("Processor %1").arg(i + 1));
        grid->addWidget(graph, i / perRow, i % perRow);
        m_cores << graph;
    }
    auto* memory = new QGroupBox(tr("Memory usage"));
    auto* column = new QVBoxLayout(memory);
    m_memory->setMinimumHeight(70);
    column->addWidget(m_memory);
    layout->addWidget(cpu, 1);
    layout->addWidget(memory, 1);

    auto* numbers = new QWidget;
    numbers->setFixedWidth(275);
    auto* rows = new QVBoxLayout(numbers);
    rows->setContentsMargins(0, 8, 0, 4);
    rows->setSpacing(3);
    m_physical = AddLabel(*numbers, tr("Physical memory:"));
    m_cached = AddLabel(*numbers, tr("Cached files:"));
    m_swap = AddLabel(*numbers, tr("Swap:"));
    m_load = AddLabel(*numbers, tr("Load average:"));
    m_uptime = AddLabel(*numbers, tr("Running since:"));
    layout->addWidget(numbers, 0, Qt::AlignHCenter);
}

QLabel* PerformanceTab::AddLabel(QWidget& parent, QString const& text)
{
    auto* row = new QHBoxLayout;
    auto* name = new QLabel(text);
    auto font = name->font();
    font.setBold(true);
    name->setFont(font);
    auto* value = new QLabel;
    value->setAlignment(Qt::AlignRight);
    row->addWidget(name);
    row->addWidget(value, 1);
    static_cast<QVBoxLayout*>(parent.layout())->addLayout(row);
    return value;
}

void PerformanceTab::Update()
{
    // Too short a time says nothing.
    if (m_sinceLast.isValid() && m_sinceLast.elapsed() < 200)
        return;
    bool const first = !m_sinceLast.isValid();
    m_sinceLast.start();
    auto const times = ReadTimes();
    double sum = 0;
    for (std::size_t i = 0; i < times.size() && !first && i < m_last.size() && i < std::size_t(m_cores.size()); ++i) {
        double const usage = SysInfo::CpuUsage(m_last[i], times[i]) * 100;
        auto system = times[i];
        auto before = m_last[i];
        system.busy = system.system;
        before.busy = before.system;
        m_cores[qsizetype(i)]->Add({ usage, SysInfo::CpuUsage(before, system) * 100 });
        sum += usage;
    }
    m_percent = qRound(sum / double(std::max(std::size_t(1), times.size())));
    m_last = times;

    if (auto const memory = SysInfo::ReadMemory()) {
        auto const used = double(memory->totalBytes - memory->availableBytes);
        m_memory->SetMaximum(double(memory->totalBytes));
        m_memory->Add({ std::min(double(memory->totalBytes), used + double(memory->cachedBytes)), used });
        m_physical->setText(tr("%1/%2").arg(Size(used), Size(double(memory->totalBytes))));
        m_cached->setText(memory->cachedBytes ? Size(double(memory->cachedBytes)) : tr("Unknown"));
        m_swap->setText(memory->swapTotalBytes ? tr("%1/%2").arg(Size(double(memory->swapTotalBytes - memory->swapFreeBytes)), Size(double(memory->swapTotalBytes))) : tr("None"));
    }
    if (double load[3]; ::getloadavg(load, 3) == 3)
        m_load->setText(QStringLiteral("%1  %2  %3").arg(load[0], 0, 'f', 2).arg(load[1], 0, 'f', 2).arg(load[2], 0, 'f', 2));
#ifdef CLOCK_BOOTTIME
    constexpr auto clock = CLOCK_BOOTTIME;
#else
    constexpr auto clock = CLOCK_MONOTONIC;
#endif
    if (timespec time {}; ::clock_gettime(clock, &time) == 0)
        m_uptime->setText(QLocale().toString(QDateTime::currentDateTime().addSecs(-qint64(time.tv_sec)), QLocale::ShortFormat));
}

}
