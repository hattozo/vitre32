// SPDX-License-Identifier: BSD-2-Clause
// "Performance Monitor": some counters as lines, with their numbers below
#include "Console.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QHeaderView>
#include <QLocale>
#include <QPainter>
#include <QPainterPath>
#include <QSplitter>
#include <QTimer>
#include <QTreeWidget>


#include <LibVitreCore/SysInfo.h>

#include <algorithm>
#include <cmath>

namespace Vitre {

namespace {

QString Tr(char const* text) { return QCoreApplication::translate("Vitre::Performance", text); }

constexpr int s_seconds = 100;

struct Counter {
    QString name;
    QString object;
    QColor color;
    double scale { 1 }; // on the graph, which goes to 100
    std::function<double()> read;
    QList<double> values {};
};

class Graph final : public QWidget {
public:
    QList<Counter> const* counters { nullptr };
    int chosen { -1 };
    QList<bool> shown;

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.fillRect(rect(), palette().base());
        auto const area = rect().adjusted(34, 10, -12, -14);
        painter.setPen(QColor(220, 220, 220));
        for (int i = 0; i <= 10; ++i) {
            int const y = area.bottom() - area.height() * i / 10;
            painter.drawLine(area.left(), y, area.right(), y);
        }
        for (int i = 0; i <= 10; ++i)
            painter.drawLine(area.left() + area.width() * i / 10, area.top(), area.left() + area.width() * i / 10, area.bottom());
        painter.setPen(palette().color(QPalette::Text));
        for (int i = 0; i <= 100; i += 20)
            painter.drawText(QRect(0, area.bottom() - area.height() * i / 100 - 8, 29, 16), Qt::AlignRight | Qt::AlignVCenter, QString::number(i));
        painter.setRenderHint(QPainter::Antialiasing);
        for (int number = 0; counters && number < counters->size(); ++number) {
            auto const& counter = (*counters)[number];
            if (!shown.value(number, true) || counter.values.size() < 2)
                continue;
            QPainterPath path;
            for (int i = 0; i < counter.values.size(); ++i) {
                QPointF const at(area.left() + double(area.width()) * i / s_seconds, area.bottom() - area.height() * std::clamp(counter.values[i] * counter.scale, 0.0, 100.0) / 100);
                i ? path.lineTo(at) : path.moveTo(at);
            }
            painter.setPen(QPen(counter.color, number == chosen ? 3 : 1));
            painter.drawPath(path);
        }
    }
};

class PerformancePage final : public ConsolePage {
public:
    PerformancePage()
        : ConsolePage(false)
    {
        m_clock.start();
        auto cpu = [this, before = SysInfo::ReadCpuTimes()]() mutable {
            auto const now = SysInfo::ReadCpuTimes();
            double const usage = before && now ? SysInfo::CpuUsage(*before, *now) * 100 : 0;
            before = now;
            return usage;
        };
        m_counters << Counter { Tr("% Processor Time"), Tr("Processor"), Qt::red, 1, cpu };
        m_counters << Counter { Tr("% Committed Bytes In Use"), Tr("Memory"), QColor(0, 128, 0), 1, [] {
            auto const memory = SysInfo::ReadMemory();
            return memory && memory->totalBytes ? 100 - 100 * double(memory->availableBytes) / double(memory->totalBytes) : 0;
        } };
        // Megabytes for each second
        m_counters << Counter { Tr("Disk MB/sec"), Tr("Physical Disk"), Qt::blue, 0.1, Rate([] {
            double sectors = 0;
            QFile file(QStringLiteral("/proc/diskstats"));
            if (file.open(QIODevice::ReadOnly)) {
                for (auto const& line : file.readAll().split('\n')) {
                    auto const words = line.simplified().split(' ');
                    // Whole disks only, not their parts or what lies on them
                    if (words.size() > 9 && QFile::exists(QStringLiteral("/sys/block/") + QString::fromLatin1(words[2]) + QStringLiteral("/device")))
                        sectors += words[5].toDouble() + words[9].toDouble();
                }
            }
            return sectors * 512 / 1048576;
        }) };
        m_counters << Counter { Tr("Network MB/sec"), Tr("Network Interface"), QColor(200, 0, 200), 1, Rate([] {
            double bytes = 0;
            QFile file(QStringLiteral("/proc/net/dev"));
            if (file.open(QIODevice::ReadOnly)) {
                for (auto const& line : file.readAll().split('\n')) {
                    auto const colon = line.indexOf(':');
                    if (colon < 0 || line.left(colon).trimmed() == "lo")
                        continue;
                    auto const words = line.mid(colon + 1).simplified().split(' ');
                    if (words.size() > 8)
                        bytes += words[0].toDouble() + words[8].toDouble();
                }
            }
            return bytes / 1048576;
        }) };
        m_graph = new Graph;
        m_graph->counters = &m_counters;
        m_list = new QTreeWidget;
        m_list->setHeaderLabels({ Tr("Show"), Tr("Color"), Tr("Scale"), Tr("Counter"), Tr("Object"), Tr("Last"), Tr("Average"), Tr("Minimum"), Tr("Maximum") });
        m_list->setRootIsDecorated(false);
        m_list->setAllColumnsShowFocus(true);
        m_list->setAccessibleName(Tr("Counters"));
        for (int number = 0; int const width : { 50, 50, 50, 170, 110, 60, 60, 60, 60 })
            m_list->setColumnWidth(number++, width);
        for (auto const& counter : std::as_const(m_counters)) {
            auto* item = new QTreeWidgetItem(m_list, { QString(), QString(), QLocale().toString(counter.scale), counter.name, counter.object });
            item->setCheckState(0, Qt::Checked);
            QPixmap line(30, 12);
            line.fill(Qt::transparent);
            QPainter(&line).fillRect(0, 5, 30, 2, counter.color);
            item->setData(1, Qt::DecorationRole, line);
        }
        auto* split = new QSplitter(Qt::Vertical);
        split->addWidget(m_graph);
        split->addWidget(m_list);
        split->setStretchFactor(0, 1);
        split->setSizes({ 330, 130 });
        split->setChildrenCollapsible(false);
        SetContent(split);
        connect(m_list, &QTreeWidget::itemSelectionChanged, this, [this] {
            m_graph->chosen = m_list->indexOfTopLevelItem(m_list->selectedItems().value(0));
            m_graph->update();
        });
        connect(m_list, &QTreeWidget::itemChanged, this, [this] {
            m_graph->shown.clear();
            for (int i = 0; i < m_counters.size(); ++i)
                m_graph->shown << (m_list->topLevelItem(i)->checkState(0) == Qt::Checked);
            m_graph->update();
        });
        auto* freeze = Add(Tr("&Freeze Display"), "media-playback-pause", [] {});
        freeze->setCheckable(true);
        freeze->setProperty(OnBar, true);
        connect(freeze, &QAction::toggled, this, [this](bool is) { is ? m_timer.stop() : m_timer.start(); });
        Add(Tr("&Clear Display"), "edit-clear", [this] { Clear(); })->setProperty(OnBar, true);
        m_timer.setInterval(1000);
        connect(&m_timer, &QTimer::timeout, this, [this] { Look(); });
        m_timer.start();
    }

private:
    std::function<double()> Rate(std::function<double()> total)
    {
        return [this, total, before = total(), then = m_clock.elapsed()]() mutable {
            double const now = total();
            auto const time = m_clock.elapsed();
            double const rate = time > then ? std::max(0.0, now - before) * 1000 / double(time - then) : 0;
            before = now;
            then = time;
            return rate;
        };
    }

    void Clear()
    {
        for (auto& counter : m_counters)
            counter.values.clear();
        m_graph->update();
    }

    void Look()
    {
        QSignalBlocker const quiet(m_list);
        for (int i = 0; i < m_counters.size(); ++i) {
            auto& counter = m_counters[i];
            if (counter.values.size() > s_seconds)
                counter.values.clear(); // it begins at the left again
            counter.values << counter.read();
            auto const [least, most] = std::minmax_element(counter.values.begin(), counter.values.end());
            double sum = 0;
            for (double const value : std::as_const(counter.values))
                sum += value;
            auto* item = m_list->topLevelItem(i);
            for (int column = 5; double const value : { counter.values.last(), sum / double(counter.values.size()), *least, *most })
                item->setText(column++, QLocale().toString(value, 'f', 2));
        }
        m_graph->update();
    }

    QElapsedTimer m_clock;
    QTimer m_timer;
    QList<Counter> m_counters;
    Graph* m_graph;
    QTreeWidget* m_list;
};

}

ConsolePage* MakePerformancePage() { return new PerformancePage; }

}
