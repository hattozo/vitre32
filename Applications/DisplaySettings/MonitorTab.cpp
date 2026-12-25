// SPDX-License-Identifier: BSD-2-Clause
#include "MonitorPicture.h"
#include "Tabs.h"

#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>

#include <QBoxLayout>
#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QLabel>
#include <QMessageBox>
#include <QRadioButton>
#include <QTimer>

#include <algorithm>
#include <cmath>
#include <numeric>

namespace Vitre {

enum Side { RightOf, LeftOf, Above, Below };

MonitorTab::MonitorTab()
    : m_picture(new MonitorPicture)
    , m_screens(new QComboBox)
    , m_main(new QCheckBox(tr("&Main screen, with the taskbar and icons")))
    , m_resolution(new QComboBox)
    , m_refresh(new QComboBox)
    , m_dpi(new QLabel)
    , m_scale1(new QRadioButton(tr("1x")))
    , m_scale2(new QRadioButton(tr("2x")))
    , m_place(new QWidget)
    , m_side(new QComboBox)
    , m_other(new QComboBox)
{
    m_side->addItems({ tr("Right of"), tr("Left of"), tr("Above"), tr("Below") });
    m_dpi->setFixedWidth(50);
    m_screens->setAccessibleName(tr("Screen"));

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(8, 8, 8, 8);
    m_picture->ShowSample();
    layout->addWidget(m_picture, 0, Qt::AlignHCenter);
    auto* row = new QHBoxLayout;
    row->setContentsMargins(8, 4, 6, 0);
    auto* label = new QLabel(tr("Screen:"));
    label->setFixedWidth(55);
    row->addWidget(label);
    row->addWidget(m_screens, 1);
    layout->addLayout(row);
    layout->addStretch(1);

    auto* group = new QGroupBox(tr("Screen settings"));
    auto* form = new QFormLayout(group);
    form->setVerticalSpacing(6);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    auto* resolution = new QHBoxLayout;
    resolution->addWidget(m_resolution, 1);
    resolution->addWidget(m_dpi);
    form->addRow(tr("Resolution:"), resolution);
    form->addRow(tr("Refresh rate:"), m_refresh);
    auto* scale = new QHBoxLayout;
    scale->addWidget(m_scale1);
    scale->addWidget(m_scale2);
    scale->addStretch(1);
    form->addRow(tr("Display scale:"), scale);
    auto* place = new QHBoxLayout(m_place);
    place->setContentsMargins(0, 0, 0, 0);
    place->addWidget(m_side, 2);
    place->addWidget(m_other, 3);
    form->addRow(tr("Position:"), m_place);
    form->addRow(m_main);
    layout->addWidget(group);

    connect(m_screens, &QComboBox::activated, this, &MonitorTab::ShowMonitor);
    connect(m_resolution, &QComboBox::activated, this, [this] {
        auto* monitor = Selected();
        if (!monitor)
            return;
        // The fastest it can do at this size.
        MonitorMode best { m_resolution->currentData().toSize(), 0 };
        for (auto const& mode : monitor->modes) {
            if (mode.size == best.size && mode.refresh > best.refresh)
                best = mode;
        }
        monitor->mode = best;
        PlaceBeside();
        Changed();
    });
    connect(m_refresh, &QComboBox::activated, this, [this] {
        if (auto* monitor = Selected())
            monitor->mode.refresh = m_refresh->currentData().toInt();
        Changed();
    });
    for (auto* button : { m_scale1, m_scale2 }) {
        connect(button, &QRadioButton::clicked, this, [this, button] {
            if (auto* monitor = Selected())
                monitor->scale = button == m_scale2 ? 2 : 1;
            PlaceBeside();
            Changed();
        });
    }
    connect(m_main, &QCheckBox::clicked, this, [this] {
        // One must be it, so it can only be given to another.
        if (auto const* monitor = Selected())
            m_layout.main = monitor->name;
        Changed();
    });
    for (auto* box : { m_side, m_other }) {
        connect(box, &QComboBox::activated, this, [this] {
            PlaceBeside();
            Changed();
        });
    }
    connect(&m_client, &MonitorClient::Changed, this, [this] {
        // A screen came or went, or another program changed one.
        if (m_changed && m_layout.monitors.size() == m_client.Layout().monitors.size())
            return;
        m_layout = m_client.Layout();
        m_changed = false;
        ShowLayout();
    });
}

Monitor* MonitorTab::Selected()
{
    int const index = m_screens->currentIndex();
    return index >= 0 && index < m_layout.monitors.size() ? &m_layout.monitors[index] : nullptr;
}

void MonitorTab::Load(ConfigFile const&)
{
    auto const& theme = ThemeWatcher::Instance().Current();
    m_picture->SetColor(ToQColor(theme[ColorRole::Background]));
    m_layout = m_client.Layout();
    m_changed = false;
    ShowLayout();
}

void MonitorTab::ShowLayout()
{
    auto const selected = m_screens->currentData().toString();
    m_screens->clear();
    for (int i = 0; i < m_layout.monitors.size(); ++i) {
        auto const& monitor = m_layout.monitors[i];
        // The compositor's description ends with the connector's name.
        auto name = monitor.description;
        if (!name.contains(monitor.name))
            name += QStringLiteral(" (%1)").arg(monitor.name);
        m_screens->addItem(monitor.name == m_layout.main ? tr("%1: %2 (main screen)").arg(i + 1).arg(name) : tr("%1: %2").arg(i + 1).arg(name), monitor.name);
    }
    int const index = m_screens->findData(selected.isEmpty() ? m_layout.main : selected);
    m_screens->setCurrentIndex(std::max(0, index));
    setEnabled(m_client.IsAvailable() && !m_layout.monitors.isEmpty());
    ShowMonitor();
}

static QString SizeName(QSize size)
{
    int const divisor = std::max(1, std::gcd(size.width(), size.height()));
    return QStringLiteral("%1x%2 (%3:%4)").arg(size.width()).arg(size.height()).arg(size.width() / divisor).arg(size.height() / divisor);
}

void MonitorTab::ShowMonitor()
{
    auto const* monitor = Selected();
    if (!monitor)
        return;
    QList<QSize> sizes;
    for (auto const& mode : monitor->modes) {
        if (!sizes.contains(mode.size))
            sizes << mode.size;
    }
    if (!sizes.contains(monitor->mode.size))
        sizes << monitor->mode.size;
    std::sort(sizes.begin(), sizes.end(), [](QSize a, QSize b) { return std::pair(a.width(), a.height()) > std::pair(b.width(), b.height()); });
    m_resolution->clear();
    for (auto const& size : sizes)
        m_resolution->addItem(SizeName(size), size);
    m_resolution->setCurrentIndex(m_resolution->findData(monitor->mode.size));

    QList<int> rates;
    for (auto const& mode : monitor->modes) {
        if (mode.size == monitor->mode.size && !rates.contains(mode.refresh))
            rates << mode.refresh;
    }
    if (!rates.contains(monitor->mode.refresh))
        rates << monitor->mode.refresh;
    std::sort(rates.begin(), rates.end(), std::greater {});
    m_refresh->clear();
    for (int const rate : rates)
        m_refresh->addItem(rate ? tr("%1 Hz").arg(std::round(rate / 10.0) / 100) : tr("Default"), rate);
    m_refresh->setCurrentIndex(m_refresh->findData(monitor->mode.refresh));

    auto const mm = monitor->millimeters;
    m_dpi->setVisible(!mm.isEmpty());
    if (!mm.isEmpty()) {
        double const inches = std::hypot(mm.width(), mm.height()) / 25.4;
        m_dpi->setText(tr("%1 dpi").arg(std::lround(std::hypot(monitor->mode.size.width(), monitor->mode.size.height()) / inches)));
        m_dpi->setToolTip(tr("%1 inch display (%2cm x %3cm)").arg(std::lround(inches)).arg(mm.width() / 10).arg(mm.height() / 10));
    }
    (monitor->scale >= 1.5 ? m_scale2 : m_scale1)->setChecked(true);
    m_main->setChecked(monitor->name == m_layout.main);
    m_main->setEnabled(!m_main->isChecked());
    m_picture->SetResolution(monitor->mode.size);

    // Which side of which other screen it is on now.
    m_place->setEnabled(m_layout.monitors.size() > 1);
    m_other->clear();
    for (auto const& other : m_layout.monitors) {
        if (other.name != monitor->name)
            m_other->addItem(other.name);
    }
    auto const area = monitor->Area();
    for (auto const& other : m_layout.monitors) {
        if (other.name == monitor->name)
            continue;
        auto const beside = other.Area();
        int const side = area.x() == beside.x() + beside.width() ? RightOf
            : beside.x() == area.x() + area.width()              ? LeftOf
            : beside.y() == area.y() + area.height()             ? Above
            : area.y() == beside.y() + beside.height()           ? Below
                                                                 : -1;
        if (side < 0)
            continue;
        m_side->setCurrentIndex(side);
        m_other->setCurrentText(other.name);
        break;
    }
}

void MonitorTab::PlaceBeside()
{
    auto* monitor = Selected();
    auto& all = m_layout.monitors;
    auto const other = std::find_if(all.begin(), all.end(), [&](auto const& m) { return m.name == m_other->currentText(); });
    if (!monitor || other == all.end())
        return;
    auto const beside = other->Area();
    auto const size = monitor->LogicalSize();
    switch (m_side->currentIndex()) {
    case RightOf:
        monitor->position = { beside.x() + beside.width(), beside.y() };
        break;
    case LeftOf:
        monitor->position = { beside.x() - size.width(), beside.y() };
        break;
    case Above:
        monitor->position = { beside.x(), beside.y() - size.height() };
        break;
    default:
        monitor->position = { beside.x(), beside.y() + beside.height() };
    }
}

void MonitorTab::Changed()
{
    m_changed = true;
    ShowLayout();
    Q_EMIT Modified();
}

bool MonitorTab::Confirm()
{
    if (!m_changed)
        return true;
    auto const before = m_client.Layout();
    if (!m_client.Apply(m_layout)) {
        QMessageBox::warning(this, tr("Display Settings"), tr("The screens cannot be used like this. Nothing was changed."));
        return false;
    }
    // The picture may be gone now, so it comes back by itself.
    QMessageBox box(QMessageBox::Question, tr("Confirm Settings"), {}, QMessageBox::Yes | QMessageBox::No, this);
    int seconds = 10;
    auto const update = [&] {
        box.setText(tr("Do you want to keep the new screen layout?\nReverting in %n second(s).", nullptr, seconds).replace(QLatin1String("second(s)"), seconds == 1 ? tr("second") : tr("seconds")));
    };
    update();
    QTimer timer;
    connect(&timer, &QTimer::timeout, &box, [&] {
        if (--seconds <= 0)
            box.reject();
        else
            update();
    });
    timer.start(1000);
    if (box.exec() == QMessageBox::Yes)
        return true;
    m_client.Apply(before);
    m_changed = false;
    m_layout = before;
    ShowLayout();
    return false;
}

void MonitorTab::Save(ConfigFile& settings)
{
    if (!m_changed)
        return;
    settings.Set("Display", "Main", m_layout.main.toStdString());
    // What the compositor made of it.
    for (auto const& monitor : m_client.Layout().monitors) {
        auto const section = "Monitor " + monitor.name.toStdString();
        settings.Set(section, "Mode", QStringLiteral("%1x%2@%3").arg(monitor.mode.size.width()).arg(monitor.mode.size.height()).arg(monitor.mode.refresh).toStdString());
        settings.Set(section, "Scale", QString::number(monitor.scale).toStdString());
        settings.Set(section, "Position", QStringLiteral("%1,%2").arg(monitor.position.x()).arg(monitor.position.y()).toStdString());
    }
    m_changed = false;
}

}
