// SPDX-License-Identifier: BSD-2-Clause
#include "Widgets.h"

#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QGroupBox>
#include <QProgressBar>
#include <QTimer>

namespace Vitre {

namespace {

// The schemes of Windows: minutes until the screen turns off and until standby.
constexpr struct {
    char const* name;
    int screen;
    int standby;
} s_schemes[] = {
    { QT_TRANSLATE_NOOP("Vitre::SchemesTab", "Home/Office Desk"), 20, 0 },
    { QT_TRANSLATE_NOOP("Vitre::SchemesTab", "Portable/Laptop"), 15, 20 },
    { QT_TRANSLATE_NOOP("Vitre::SchemesTab", "Presentation"), 0, 0 },
    { QT_TRANSLATE_NOOP("Vitre::SchemesTab", "Minimal Power Management"), 15, 0 },
    { QT_TRANSLATE_NOOP("Vitre::SchemesTab", "Max Battery"), 1, 2 },
};

class SchemesTab final : public SettingsTab {
    Q_OBJECT
public:
    SchemesTab()
    {
        Picture(this, "power-options", 12, 12);
        Text(this, tr("Select the power scheme with the most appropriate settings for this computer. Changing the settings below makes a scheme of your own."), 61, 13, 300, 42);
        (new QGroupBox(tr("Power schemes"), this))->setGeometry(13, 64, 355, 56);
        m_schemes = new QComboBox(this);
        m_schemes->setGeometry(23, 85, 335, 21);
        m_schemes->setAccessibleName(tr("Power schemes"));
        for (auto const& scheme : s_schemes)
            m_schemes->addItem(tr(scheme.name));
        m_schemes->addItem(tr("Custom"));
        (new QGroupBox(tr("Settings for this power scheme"), this))->setGeometry(13, 134, 355, 90);
        auto const times = [&](QString const& name, int y) {
            Text(this, name, 23, y + 4, 115);
            auto* box = new QComboBox(this);
            box->setGeometry(139, y, 219, 21);
            box->setAccessibleName(name);
            for (int const minutes : { 1, 2, 3, 5, 10, 15, 20, 25, 30, 45, 60, 120, 180, 240, 300 })
                box->addItem(minutes == 1 ? tr("After 1 min") : minutes < 60 ? tr("After %1 mins").arg(minutes) : minutes == 60 ? tr("After 1 hour") : tr("After %1 hours").arg(minutes / 60), minutes);
            box->addItem(tr("Never"), 0);
            connect(box, &QComboBox::activated, this, [this] {
                ShowScheme();
                Q_EMIT Modified();
            });
            return box;
        };
        m_screen = times(tr("Turn off monitor:"), 155);
        m_standby = times(tr("System standby:"), 187);
        connect(m_schemes, &QComboBox::activated, this, [this](int index) {
            if (index >= int(std::size(s_schemes)))
                return;
            m_screen->setCurrentIndex(m_screen->findData(s_schemes[index].screen));
            m_standby->setCurrentIndex(m_standby->findData(s_schemes[index].standby));
            Q_EMIT Modified();
        });
        Text(this, tr("Videos and presentations keep the monitor on. When the screen locks is in Display Properties."), 15, 236, 350, 30);
    }
    void Load(ConfigFile const& settings) override
    {
        auto const choose = [&](QComboBox* box, int minutes) {
            if (box->findData(minutes) < 0)
                box->insertItem(box->count() - 1, tr("After %1 mins").arg(minutes), minutes);
            box->setCurrentIndex(box->findData(minutes));
        };
        choose(m_screen, settings.GetInt("Power", "ScreenOff").value_or(20));
        choose(m_standby, settings.GetInt("Power", "Suspend").value_or(0));
        ShowScheme();
    }
    void Save(ConfigFile& settings) override
    {
        settings.Set("Power", "ScreenOff", std::to_string(m_screen->currentData().toInt()));
        settings.Set("Power", "Suspend", std::to_string(m_standby->currentData().toInt()));
    }

private:
    void ShowScheme()
    {
        int found = int(std::size(s_schemes));
        for (int i = int(std::size(s_schemes)) - 1; i >= 0; --i) {
            if (s_schemes[i].screen == m_screen->currentData().toInt() && s_schemes[i].standby == m_standby->currentData().toInt())
                found = i;
        }
        m_schemes->setCurrentIndex(found);
    }
    QComboBox* m_schemes;
    QComboBox* m_screen;
    QComboBox* m_standby;
};

// Only Linux has these files. Without a battery there is no such page.
QString Read(QString const& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()).trimmed() : QString();
}
QString Battery()
{
    QDir const supplies(QStringLiteral("/sys/class/power_supply"));
    for (auto const& name : supplies.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        // Mice and keyboards have some, too.
        if (Read(supplies.filePath(name) + QStringLiteral("/type")) == QLatin1String("Battery") && Read(supplies.filePath(name) + QStringLiteral("/scope")) != QLatin1String("Device"))
            return supplies.filePath(name);
    }
    return {};
}

class MeterTab final : public SettingsTab {
    Q_OBJECT
public:
    explicit MeterTab(QString path)
        : m_path(std::move(path))
    {
        (new QGroupBox(tr("Power status"), this))->setGeometry(13, 14, 355, 100);
        m_icon = Picture(this, "power-plug", 28, 40);
        Text(this, tr("Current power source:"), 80, 38, 130);
        m_source = Text(this, {}, 215, 38, 145);
        Text(this, tr("Total battery power remaining:"), 80, 60, 160);
        m_percent = Text(this, {}, 245, 60, 110);
        m_bar = new QProgressBar(this);
        m_bar->setGeometry(80, 82, 270, 17);
        m_bar->setTextVisible(false);
        auto* timer = new QTimer(this);
        connect(timer, &QTimer::timeout, this, &MeterTab::Show);
        timer->start(5000);
        Show();
    }
    void Load(ConfigFile const&) override { }
    void Save(ConfigFile&) override { }

private:
    void Show()
    {
        auto const status = Read(m_path + QStringLiteral("/status"));
        int const percent = Read(m_path + QStringLiteral("/capacity")).toInt();
        bool const isDraining = status == QLatin1String("Discharging");
        m_source->setText(isDraining ? tr("Batteries") : tr("AC power"));
        m_percent->setText(status == QLatin1String("Charging") ? tr("%1% (charging)").arg(percent) : tr("%1%").arg(percent));
        m_bar->setValue(percent);
    }
    QString m_path;
    QLabel* m_icon;
    QLabel* m_source;
    QLabel* m_percent;
    QProgressBar* m_bar;
};

}

void ShowPower()
{
    auto* window = new SettingsWindow(SchemesTab::tr("Power Options Properties"));
    window->setAttribute(Qt::WA_DeleteOnClose);
    window->setFixedSize(398, 423);
    window->AddTab(new SchemesTab, SchemesTab::tr("Power Schemes"), QStringLiteral("schemes"));
    if (auto const battery = Battery(); !battery.isEmpty())
        window->AddTab(new MeterTab(battery), SchemesTab::tr("Power Meter"), QStringLiteral("meter"));
    window->show();
}

}

#include "Power.moc"
