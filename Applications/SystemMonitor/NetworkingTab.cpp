// SPDX-License-Identifier: BSD-2-Clause
#include "NetworkingTab.h"

#include <QFile>
#include <QGroupBox>
#include <QHeaderView>
#include <QLabel>
#include <QNetworkInterface>
#include <QPainter>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace Vitre {

bool UtilizationGraph::s_shows[3] = { true, false, false };
bool UtilizationGraph::s_hasScale = true;
bool UtilizationGraph::s_adjusts = true;

static constexpr int s_step = 2;
static constexpr int s_grid = 13;
static constexpr int s_scale = 38; // the width of the numbers

UtilizationGraph::UtilizationGraph(QWidget* parent)
    : QWidget(parent)
{
    setMinimumHeight(60);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}

double UtilizationGraph::ScaleFor(double most)
{
    for (double const scale : { 1.0, 5.0, 10.0, 25.0, 50.0 }) {
        if (most <= scale)
            return scale;
    }
    return 100;
}

void UtilizationGraph::Add(double sent, double received)
{
    m_values.append({ sent + received, sent, received });
    if (m_values.size() > 2000)
        m_values.removeFirst();
    m_offset = (m_offset + s_step) % s_grid;
    // By what can be seen
    double most = 0;
    for (qsizetype i = std::max<qsizetype>(0, m_values.size() - width() / s_step); i < m_values.size(); ++i)
        most = std::max(most, m_values[i][0]);
    m_maximum = s_adjusts ? ScaleFor(most) : 100;
    update();
}

void UtilizationGraph::Reset()
{
    m_values.clear();
    m_maximum = 1;
    update();
}

void UtilizationGraph::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.fillRect(rect(), Qt::black);
    painter.setPen(QColor(0xaca899));
    painter.drawLine(0, 0, width() - 1, 0);
    painter.drawLine(0, 0, 0, height() - 1);
    painter.setPen(Qt::white);
    painter.drawLine(0, height() - 1, width() - 1, height() - 1);
    painter.drawLine(width() - 1, 0, width() - 1, height() - 1);
    QRect const area = rect().adjusted(s_hasScale ? s_scale : 1, 2, -2, -2);
    if (s_hasScale) {
        painter.setPen(QColor(255, 255, 0));
        auto const write = [&](double percent, int y, Qt::Alignment at) {
            auto const text = tr("%1 %").arg(QLocale().toString(percent));
            painter.drawText(QRect(0, y, s_scale - 4, 14), int(at | Qt::AlignRight), text);
        };
        write(m_maximum, area.top() - 1, Qt::AlignTop);
        write(m_maximum / 2, area.center().y() - 7, Qt::AlignVCenter);
        write(0, area.bottom() - 13, Qt::AlignBottom);
        painter.drawLine(s_scale - 1, area.top(), s_scale - 1, area.bottom());
    }
    painter.setClipRect(area);
    painter.setPen(QColor(128, 128, 128));
    for (int x = area.right() - m_offset; x >= area.left(); x -= s_grid)
        painter.drawLine(x, area.top(), x, area.bottom());
    painter.setPen(QColor(0, 128, 64));
    for (int i = 1; i < 7; ++i) {
        int const y = area.top() + i * area.height() / 7;
        painter.drawLine(area.left(), y, area.right(), y);
    }
    static constexpr QColor colors[] = { QColor(0, 255, 0), QColor(255, 0, 0), QColor(255, 255, 0) };
    for (int const line : { Sent, Received, Total }) {
        if (!s_shows[line])
            continue;
        QPolygon points;
        for (qsizetype i = m_values.size() - 1, x = area.right(); i >= 0 && x >= area.left() - s_step; --i, x -= s_step)
            points << QPoint(int(x), area.bottom() - int(std::clamp(m_values[i][std::size_t(line)] / m_maximum, 0.0, 1.0) * (area.height() - 1)));
        painter.setPen(colors[line]);
        painter.drawPolyline(points);
    }
}

NetworkingTab::NetworkingTab()
    : m_graphs(new QVBoxLayout)
    , m_nothing(new QLabel(tr("No Active Network Adapters Found.")))
    , m_list(new QTreeWidget)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(8, 4, 8, 8);
    layout->setSpacing(6);
    m_graphs->setSpacing(4);
    layout->addLayout(m_graphs, 1);
    static_cast<QLabel*>(m_nothing)->setAlignment(Qt::AlignCenter);
    m_graphs->addWidget(m_nothing, 1);
    m_list->setHeaderLabels({ tr("Adapter Name"), tr("Network Utiliz..."), tr("Link Sp..."), tr("State") });
    m_list->setRootIsDecorated(false);
    m_list->setUniformRowHeights(true);
    m_list->setAccessibleName(tr("Network adapters"));
    m_list->setFixedHeight(78);
    m_list->header()->setStretchLastSection(false);
    int const widths[] = { 97, 87, 60, 97 };
    for (int i = 0; i < 4; ++i)
        m_list->setColumnWidth(i, widths[i]);
    for (int i = 1; i < 4; ++i)
        m_list->headerItem()->setTextAlignment(i, Qt::AlignRight | Qt::AlignVCenter);
    layout->addWidget(m_list);
    Update();
}

void NetworkingTab::Reset()
{
    for (auto const& adapter : std::as_const(m_adapters))
        adapter.graph->Reset();
}

void NetworkingTab::Update()
{
    double const seconds = m_sinceLast.isValid() ? std::max(0.05, double(m_sinceLast.restart()) / 1000) : (m_sinceLast.start(), 0.0);
    QStringList there;
    auto const chosen = m_list->currentItem() ? m_list->currentItem()->data(0, Qt::UserRole).toString() : QString();
    int row = 0;
    QHash<QString, int> counts;
    for (auto const& interface : QNetworkInterface::allInterfaces()) {
        auto const name = interface.name();
        if (interface.flags() & QNetworkInterface::IsLoopBack || !QFile::exists(QStringLiteral("/sys/class/net/%1/device").arg(name)))
            continue;
        auto const count = [&](char const* what) -> QString {
            QFile file(QStringLiteral("/sys/class/net/%1/%2").arg(name, QLatin1String(what)));
            return file.open(QIODevice::ReadOnly) ? QString::fromLatin1(file.readAll().trimmed()) : QString();
        };
        auto const base = interface.type() == QNetworkInterface::Wifi ? tr("Wireless Network Connection") : tr("Local Area Connection");
        int const number = ++counts[base];
        auto const title = number > 1 ? base + QLatin1Char(' ') + QString::number(number) : base;
        bool const isUp = interface.flags() & QNetworkInterface::IsRunning;
        if (!isUp)
            continue;
        there << name;
        auto& adapter = m_adapters[name];
        auto const sent = count("statistics/tx_bytes").toULongLong();
        auto const received = count("statistics/rx_bytes").toULongLong();
        // Wireless ones don't say how fast they are there.
        double const megabits = std::max(0.0, count("speed").toDouble());
        double const speed = (megabits > 0 ? megabits : 100) * 1e6 / 8;
        double sentPercent = 0, receivedPercent = 0;
        if (!adapter.box) {
            adapter.box = new QGroupBox(title);
            auto* inside = new QVBoxLayout(adapter.box);
            inside->setContentsMargins(6, 4, 6, 6);
            adapter.graph = new UtilizationGraph;
            inside->addWidget(adapter.graph);
            m_graphs->addWidget(adapter.box, 1);
        } else if (seconds > 0) {
            sentPercent = std::min(100.0, double(sent - adapter.sent) / seconds / speed * 100);
            receivedPercent = std::min(100.0, double(received - adapter.received) / seconds / speed * 100);
            adapter.graph->Add(sentPercent, receivedPercent);
        }
        adapter.sent = sent;
        adapter.received = received;
        auto* item = row < m_list->topLevelItemCount() ? m_list->topLevelItem(row) : new QTreeWidgetItem(m_list);
        ++row;
        double const percent = sentPercent + receivedPercent;
        QStringList const texts { title, tr("%1 %").arg(QLocale().toString(percent, 'f', percent >= 10 || percent < 0.005 ? 0 : 2)), megabits >= 1000 ? tr("%1 Gbps").arg(megabits / 1000) : megabits > 0 ? tr("%1 Mbps").arg(megabits) : tr("Unknown"), tr("Operational") };
        item->setData(0, Qt::UserRole, name);
        for (int i = 0; i < texts.size(); ++i) {
            if (item->text(i) != texts[i])
                item->setText(i, texts[i]);
            item->setTextAlignment(i, (i ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignVCenter);
        }
        if (name == chosen)
            m_list->setCurrentItem(item);
    }
    while (m_list->topLevelItemCount() > row)
        delete m_list->takeTopLevelItem(row);
    for (auto const& name : m_adapters.keys()) {
        if (!there.contains(name))
            delete m_adapters.take(name).box;
    }
    m_nothing->setVisible(m_adapters.isEmpty());
}

}
