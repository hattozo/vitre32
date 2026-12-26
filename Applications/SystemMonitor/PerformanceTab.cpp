// SPDX-License-Identifier: BSD-2-Clause
#include "Tabs.h"

#include <LibVitreShell/HumanSize.h>

#include <QComboBox>
#include <QDateTime>
#include <QGridLayout>
#include <QGroupBox>
#include <QLabel>
#include <QLocale>
#include <QRegularExpression>
#include <QStackedLayout>
#include <QVBoxLayout>

#include <cstdlib>
#include <cstring>
#include <ctime>

namespace Vitre {

static constexpr QColor s_green(0, 255, 0);
static constexpr QColor s_red(255, 0, 0);
static constexpr QColor s_yellow(255, 255, 0);

// As Windows writes it
static QString Size(double bytes) { return HumanSize(qint64(bytes)).replace(QLatin1String("iB"), QLatin1String("B")); }

// One at least, for all processors together.
static std::vector<SysInfo::CpuTimes> ReadTimes()
{
    auto times = SysInfo::ReadCoreTimes();
    if (times.empty())
        times.push_back(SysInfo::ReadCpuTimes().value_or(SysInfo::CpuTimes {}));
    return times;
}

// A box with one widget, whose measures are those of Windows 2000.
static QGroupBox* Around(QString const& title, QWidget* widget)
{
    auto* box = new QGroupBox(title);
    auto* layout = new QVBoxLayout(box);
    layout->setContentsMargins(8, 4, 8, 7);
    layout->addWidget(widget);
    return box;
}

static void AddRow(QVBoxLayout& page, QString const& now, MeterWidget* meter, QString const& before, QWidget* history)
{
    auto* row = new QHBoxLayout;
    row->setSpacing(14);
    auto* left = Around(now, meter);
    left->setFixedWidth(90);
    row->addWidget(left);
    row->addWidget(Around(before, history), 1);
    page.addLayout(row, 1);
}

InfoBox::InfoBox(QString const& title, QStringList const& names)
    : QGroupBox(title)
{
    auto* grid = new QGridLayout(this);
    grid->setContentsMargins(8, 3, 10, 5);
    grid->setHorizontalSpacing(6);
    grid->setVerticalSpacing(1);
    grid->setColumnStretch(1, 1);
    for (auto const& name : names) {
        auto* value = new QLabel;
        value->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        value->setMinimumWidth(1); // long ones are cut off
        grid->addWidget(new QLabel(name), int(m_values.size()), 0);
        grid->addWidget(value, int(m_values.size()), 1);
        m_values << value;
    }
    setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
}

void InfoBox::Set(int row, QString const& text)
{
    auto* value = m_values[row];
    auto const shown = value->fontMetrics().elidedText(text, Qt::ElideRight, std::max(20, value->width()));
    value->setText(shown);
    value->setToolTip(shown == text ? QString() : text);
}

// "Intel(R) Core(TM) i7-9700K CPU @ 3.60GHz" is too long for anyone.
static QString ShortCpuName()
{
    auto name = QString::fromStdString(SysInfo::CpuName());
    static QRegularExpression const s_noise(QStringLiteral("\\((R|TM|tm)\\)| CPU\\b| Processor\\b| \\d+-Core\\b| @.*$|\\b\\d+th Gen "));
    name = name.remove(s_noise).simplified();
    for (auto const* maker : { "Intel ", "AMD " }) {
        if (name.startsWith(QLatin1String(maker)))
            name = name.mid(qsizetype(std::strlen(maker)));
    }
    return name;
}

static QString UpTime()
{
#ifdef CLOCK_BOOTTIME
    constexpr auto clock = CLOCK_BOOTTIME;
#else
    constexpr auto clock = CLOCK_MONOTONIC;
#endif
    timespec time {};
    if (::clock_gettime(clock, &time) != 0)
        return {};
    auto const minutes = qint64(time.tv_sec) / 60;
    auto const days = minutes / (24 * 60);
    auto const hours = minutes / 60 % 24;
    if (days > 0)
        return PerformanceTab::tr("%1 d %2 h").arg(days).arg(hours);
    return hours > 0 ? PerformanceTab::tr("%1 h %2 min").arg(hours).arg(minutes % 60) : PerformanceTab::tr("%1 min").arg(minutes);
}

PerformanceTab::PerformanceTab()
    : m_last(ReadTimes())
    , m_cpuMeter(new MeterWidget)
    , m_memoryMeter(new MeterWidget)
    , m_all(new GraphWidget({ s_green, s_red }))
    , m_memory(new GraphWidget({ s_yellow }))
    , m_processor(new InfoBox(tr("Processor"), { tr("Model"), tr("Cores"), tr("Running for") }))
    , m_programs(new InfoBox(tr("Activity"), { tr("Processes"), tr("Threads"), tr("Load") }))
    , m_ram(new InfoBox(tr("Memory"), { tr("Installed"), tr("In use"), tr("Available") }))
    , m_swap(new InfoBox(tr("Page File (Swap)"), { tr("Size"), tr("In use"), tr("Cached files") }))
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(15, 8, 15, 12);
    layout->setSpacing(8);

    auto* history = new QWidget;
    m_histories = new QStackedLayout(history);
    m_histories->addWidget(m_all);
    auto* cores = new QWidget;
    auto* grid = new QGridLayout(cores);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setSpacing(3);
    int const count = int(m_last.size());
    // Next to each other as in Windows, until they get too narrow.
    int const rows = count <= 8 ? 1 : count <= 24 ? 2 : 4;
    int const perRow = (count + rows - 1) / rows;
    for (int i = 0; i < count; ++i) {
        auto* graph = new GraphWidget({ s_green, s_red });
        graph->setMinimumSize(4, 8);
        graph->setToolTip(tr("Processor %1").arg(i + 1));
        grid->addWidget(graph, i / perRow, i % perRow);
        m_cores << graph;
    }
    m_histories->addWidget(cores);
    AddRow(*layout, tr("CPU Usage"), m_cpuMeter, tr("CPU Usage History"), history);
    AddRow(*layout, tr("MEM Usage"), m_memoryMeter, tr("Memory Usage History"), m_memory);
    auto* numbers = new QGridLayout;
    numbers->setHorizontalSpacing(14);
    numbers->setVerticalSpacing(8);
    numbers->addWidget(m_processor, 0, 0);
    numbers->addWidget(m_ram, 0, 1);
    numbers->addWidget(m_programs, 1, 0);
    numbers->addWidget(m_swap, 1, 1);
    layout->addLayout(numbers);
    m_processor->Set(1, QString::number(count));
    ShowKernelTimes(false);
}

void PerformanceTab::ShowEachProcessor(bool each) { m_histories->setCurrentIndex(each && m_cores.size() > 1); }

void PerformanceTab::ShowKernelTimes(bool show)
{
    m_all->SetShown(1, show);
    for (auto* graph : m_cores)
        graph->SetShown(1, show);
}

void PerformanceTab::SetCounts(int processes, int threads)
{
    m_programs->Set(0, QLocale().toString(processes));
    m_programs->Set(1, QLocale().toString(threads));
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
    double kernel = 0;
    for (std::size_t i = 0; i < times.size() && !first && i < m_last.size() && i < std::size_t(m_cores.size()); ++i) {
        double const usage = SysInfo::CpuUsage(m_last[i], times[i]) * 100;
        auto system = times[i];
        auto before = m_last[i];
        system.busy = system.system;
        before.busy = before.system;
        double const inKernel = SysInfo::CpuUsage(before, system) * 100;
        m_cores[qsizetype(i)]->Add({ usage, inKernel });
        sum += usage;
        kernel += inKernel;
    }
    double const count = double(std::max(std::size_t(1), times.size()));
    m_percent = qRound(sum / count);
    if (!first)
        m_all->Add({ sum / count, kernel / count });
    m_cpuMeter->SetValue(m_percent, tr("%1 %").arg(m_percent));
    m_last = times;
    m_processor->Set(0, ShortCpuName());
    m_processor->Set(2, UpTime());

    if (auto const memory = SysInfo::ReadMemory()) {
        auto const total = double(memory->totalBytes);
        auto const used = double(memory->totalBytes - memory->availableBytes);
        m_memoryPercent = total > 0 ? int(used * 100 / total) : 0;
        m_memoryText = tr("%1 / %2").arg(Size(used), Size(total));
        m_memory->SetMaximum(total);
        m_memory->Add({ used });
        m_memoryMeter->SetValue(used / total * 100, Size(used));
        m_ram->Set(0, Size(total));
        m_ram->Set(1, Size(used));
        m_ram->Set(2, Size(double(memory->availableBytes)));
        bool const hasSwap = memory->swapTotalBytes > 0;
        m_swap->Set(0, hasSwap ? Size(double(memory->swapTotalBytes)) : tr("None"));
        m_swap->Set(1, hasSwap ? Size(double(memory->swapTotalBytes - memory->swapFreeBytes)) : QString());
        m_swap->Set(2, memory->cachedBytes ? Size(double(memory->cachedBytes)) : QString());
        m_swap->setToolTip(tr("Cached files are in memory to be quicker, and make room when programs need it."));
    }
    if (double load[1]; ::getloadavg(load, 1) == 1) {
        m_programs->Set(2, QLocale().toString(load[0], 'f', 2));
        m_programs->setToolTip(tr("The load is how many programs wanted to work at once in the last minute. More than the number of cores means that some had to wait."));
    }
}

GraphicsTab::GraphicsTab()
    : m_choice(new QComboBox)
    , m_pages(new QStackedLayout)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(15, 8, 15, 12);
    layout->setSpacing(8);
    m_choice->setAccessibleName(tr("Graphics card"));
    layout->addWidget(m_choice);
    layout->addLayout(m_pages, 1);
    connect(m_choice, &QComboBox::currentIndexChanged, m_pages, &QStackedLayout::setCurrentIndex);
}

void GraphicsTab::Update()
{
    if (!m_started) {
        // Not before someone wants to see it, as this can wake up a card.
        if (!isVisible())
            return;
        m_started = true;
    }
    if (m_sinceLast.isValid() && m_sinceLast.elapsed() < 200)
        return;
    m_sinceLast.start();
    m_reader.Start([gpus = m_gpus] { return gpus->Read(); }, [this](std::vector<GpuInfo> const& gpus) { Show(gpus); });
}

void GraphicsTab::Show(std::vector<GpuInfo> const& gpus)
{
    for (auto const& gpu : gpus) {
        auto const address = QString::fromStdString(gpu.address);
        if (!m_cards.contains(address)) {
            auto* page = new QWidget;
            auto* column = new QVBoxLayout(page);
            column->setContentsMargins(0, 0, 0, 0);
            column->setSpacing(8);
            Card card { new MeterWidget, new MeterWidget, new GraphWidget({ s_green }), new GraphWidget({ s_yellow }),
                new InfoBox(tr("Graphics Card"), { tr("Usage"), tr("Temperature") }), new InfoBox(tr("Graphics Memory"), { tr("Installed"), tr("In use") }) };
            AddRow(*column, tr("GPU Usage"), card.meter, tr("GPU Usage History"), card.usage);
            AddRow(*column, tr("MEM Usage"), card.memoryMeter, tr("Graphics Memory Usage History"), card.memory);
            auto* numbers = new QHBoxLayout;
            numbers->setSpacing(14);
            numbers->addWidget(card.info);
            numbers->addWidget(card.memoryInfo);
            column->addLayout(numbers);
            m_cards.insert(address, card);
            m_pages->addWidget(page);
            m_choice->addItem(QString::fromStdString(gpu.name));
        }
        auto const& card = m_cards[address];
        auto const unknown = tr("Unknown");
        double const percent = std::max(0.0, gpu.percent);
        card.meter->SetValue(percent, gpu.percent < 0 ? tr("Unknown") : tr("%1 %").arg(qRound(percent)));
        card.usage->Add({ percent });
        card.info->Set(0, gpu.percent < 0 ? unknown : tr("%1%").arg(qRound(percent)));
        card.info->Set(1, gpu.temperature < 0 ? unknown : tr("%1 \u00b0C").arg(qRound(gpu.temperature)));
        bool const hasMemory = gpu.totalBytes > 0;
        card.memory->SetMaximum(hasMemory ? double(gpu.totalBytes) : 1);
        card.memory->Add({ double(gpu.usedBytes) });
        card.memoryMeter->SetValue(hasMemory ? double(gpu.usedBytes) / double(gpu.totalBytes) * 100 : 0, hasMemory ? Size(double(gpu.usedBytes)) : tr("Shared"));
        card.memoryInfo->Set(0, hasMemory ? Size(double(gpu.totalBytes)) : tr("Shares the computer's"));
        card.memoryInfo->Set(1, hasMemory ? Size(double(gpu.usedBytes)) : QString());
    }
}

}
