// SPDX-License-Identifier: BSD-2-Clause
#include "Widgets.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/Battery.h>
#include <LibVitreShell/Power.h>
#include <LibVitreShell/PowerOptions.h>
#include <LibVitreShell/PowerSchemes.h>
#include <LibVitreWayland/ShellClient.h>

#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDialog>
#include <QGroupBox>
#include <QLabel>
#include <QProgressBar>

namespace Vitre {

namespace {

class SchemesTab final : public SettingsTab {
    Q_OBJECT
public:
    explicit SchemesTab(Battery& battery)
    {
        Picture(this, "power-options", 12, 12);
        Text(this, tr("Select the power scheme with the most appropriate settings for this computer. Changing the settings below makes a scheme of your own."), 61, 13, 300, 42);
        (new QGroupBox(tr("Power schemes"), this))->setGeometry(13, 64, 355, 56);
        m_schemes = new QComboBox(this);
        m_schemes->setGeometry(23, 85, 335, 21);
        m_schemes->setAccessibleName(tr("Power schemes"));
        for (auto const& scheme : PowerSchemes)
            m_schemes->addItem(NameOf(scheme));
        m_schemes->addItem(tr("Custom"));
        (new QGroupBox(tr("Settings for this power scheme"), this))->setGeometry(13, 134, 355, 104);
        auto const times = [&](QString const& name, int y, bool onBattery = false) {
            if (!onBattery)
                Text(this, name, 23, y + 4, 115);
            auto* box = new QComboBox(this);
            box->setGeometry(onBattery ? 253 : 139, y, 219, 21);
            box->setAccessibleName(onBattery ? tr("%1 on batteries").arg(name) : name);
            for (int const minutes : { 1, 2, 3, 5, 10, 15, 20, 25, 30, 45, 60, 120, 180, 240, 300 })
                box->addItem(minutes == 1 ? tr("After 1 min") : minutes < 60 ? tr("After %1 mins").arg(minutes) : minutes == 60 ? tr("After 1 hour") : tr("After %1 hours").arg(minutes / 60), minutes);
            box->addItem(tr("Never"), 0);
            connect(box, &QComboBox::activated, this, [this] {
                ShowScheme();
                Q_EMIT Modified();
            });
            return box;
        };
        m_screen = times(tr("Turn off monitor:"), 173);
        m_standby = times(tr("System standby:"), 203);
        m_batteryScreen = times(tr("Turn off monitor:"), 173, true);
        m_batteryStandby = times(tr("System standby:"), 203, true);
        // As there: two columns once there is a battery
        auto* plugged = Text(this, tr("Plugged in"), 139, 153, 105);
        auto* running = Text(this, tr("Running on batteries"), 253, 153, 110);
        auto const showColumns = [=, this, &battery] {
            bool const both = battery.Current().isPresent;
            for (QWidget* widget : { static_cast<QWidget*>(plugged), static_cast<QWidget*>(running), static_cast<QWidget*>(m_batteryScreen), static_cast<QWidget*>(m_batteryStandby) })
                widget->setVisible(both);
            for (auto* box : { m_screen, m_standby })
                box->setFixedWidth(both ? 105 : 219);
            for (auto* box : { m_batteryScreen, m_batteryStandby })
                box->setFixedWidth(105);
        };
        connect(&battery, &Battery::Changed, this, showColumns);
        showColumns();
        connect(m_schemes, &QComboBox::activated, this, [this](int index) {
            if (index >= int(std::size(PowerSchemes)))
                return;
            m_preferred = PowerSchemes[index].name;
            m_screen->setCurrentIndex(m_screen->findData(PowerSchemes[index].screen));
            m_standby->setCurrentIndex(m_standby->findData(PowerSchemes[index].standby));
            m_batteryScreen->setCurrentIndex(m_batteryScreen->findData(PowerSchemes[index].screenBattery));
            m_batteryStandby->setCurrentIndex(m_batteryStandby->findData(PowerSchemes[index].standbyBattery));
            Q_EMIT Modified();
        });
        Text(this, XdgPaths::IsSince("Vista") ? tr("Videos and presentations keep the monitor on. When the screen locks is in Display Settings.") : tr("Videos and presentations keep the monitor on. When the screen locks is in Display Properties."), 15, 250, 350, 30);
    }
    void Load(ConfigFile const& settings) override
    {
        auto const choose = [&](QComboBox* box, int minutes) {
            if (box->findData(minutes) < 0)
                box->insertItem(box->count() - 1, tr("After %1 mins").arg(minutes), minutes);
            box->setCurrentIndex(box->findData(minutes));
        };
        m_preferred = settings.Get("Power", "Scheme").value_or("");
        choose(m_screen, settings.GetInt("Power", "ScreenOff").value_or(20));
        choose(m_standby, settings.GetInt("Power", "Suspend").value_or(0));
        choose(m_batteryScreen, settings.GetInt("Power", "ScreenOffBattery").value_or(m_screen->currentData().toInt()));
        choose(m_batteryStandby, settings.GetInt("Power", "SuspendBattery").value_or(m_standby->currentData().toInt()));
        ShowScheme();
    }
    void Save(ConfigFile& settings) override
    {
        settings.Set("Power", "ScreenOff", std::to_string(m_screen->currentData().toInt()));
        settings.Set("Power", "Suspend", std::to_string(m_standby->currentData().toInt()));
        settings.Set("Power", "ScreenOffBattery", std::to_string(m_batteryScreen->currentData().toInt()));
        settings.Set("Power", "SuspendBattery", std::to_string(m_batteryStandby->currentData().toInt()));
        settings.Set("Power", "Scheme", m_preferred);
    }

private:
    void ShowScheme()
    {
        int const found = FindPowerScheme(m_screen->currentData().toInt(), m_standby->currentData().toInt(), m_preferred);
        m_schemes->setCurrentIndex(found < 0 ? int(std::size(PowerSchemes)) : found);
    }
    std::string m_preferred;
    QComboBox* m_schemes;
    QComboBox* m_screen;
    QComboBox* m_standby;
    QComboBox* m_batteryScreen;
    QComboBox* m_batteryStandby;
};

using What = PowerOptions::Do;

// A list of what can happen then
QComboBox* ActionBox(SettingsTab* parent, QString const& name, int x, int y, int width, bool mayAsk)
{
    auto* box = new QComboBox(parent);
    box->setGeometry(x, y, width, 21);
    box->setAccessibleName(name);
    static bool const s_canHibernate = Power::CanHibernate();
    box->addItem(QCoreApplication::translate("Power", "Do nothing"), int(What::Nothing));
    if (mayAsk)
        box->addItem(QCoreApplication::translate("Power", "Ask me what to do"), int(What::Ask));
    box->addItem(QCoreApplication::translate("Power", "Stand by"), int(What::StandBy));
    if (s_canHibernate)
        box->addItem(QCoreApplication::translate("Power", "Hibernate"), int(What::Hibernate));
    box->addItem(QCoreApplication::translate("Power", "Power off"), int(What::ShutDown));
    QObject::connect(box, &QComboBox::activated, parent, &SettingsTab::Modified);
    return box;
}
void Choose(QComboBox& box, What what) { box.setCurrentIndex(std::max(0, box.findData(int(what)))); }
std::string Chosen(QComboBox const& box) { return std::string(PowerOptions::Names[std::size_t(box.currentData().toInt())]); }

class AlarmsTab final : public SettingsTab {
    Q_OBJECT
public:
    AlarmsTab()
    {
        auto const add = [&](QString const& title, int y, QCheckBox*& on, QSlider*& level) {
            (new QGroupBox(title, this))->setGeometry(13, y, 355, 112);
            on = new QCheckBox(tr("Set off the alarm when the power level reaches:"), this);
            on->setGeometry(23, y + 20, 270, 17);
            auto* percent = Text(this, {}, 300, y + 21, 50);
            level = Slider(this, 40, y + 44, 300, 100, title);
            level->setTickInterval(10);
            Text(this, tr("0%"), 42, y + 78, 40);
            Text(this, tr("100%"), 316, y + 78, 40);
            connect(level, &QSlider::valueChanged, this, [this, percent](int value) {
                percent->setText(tr("%1%").arg(value));
                Q_EMIT Modified();
            });
            connect(on, &QCheckBox::toggled, level, &QWidget::setEnabled);
            connect(on, &QCheckBox::clicked, this, &SettingsTab::Modified);
        };
        add(tr("Low battery alarm"), 14, m_lowOn, m_low);
        add(tr("Critical battery alarm"), 136, m_criticalOn, m_critical);
        Text(this, tr("One minute after the critical alarm:"), 15, 264, 190);
        m_action = ActionBox(this, tr("One minute after the critical alarm:"), 210, 260, 158, false);
    }
    void Load(ConfigFile const& settings) override
    {
        QSignalBlocker const blocker(this);
        auto const options = PowerOptions::Load(settings);
        m_lowOn->setChecked(options.low > 0);
        m_criticalOn->setChecked(options.critical > 0);
        m_low->setValue(options.low);
        m_critical->setValue(options.critical);
        m_low->setEnabled(options.low > 0);
        m_critical->setEnabled(options.critical > 0);
        Choose(*m_action, options.whenCritical);
    }
    void Save(ConfigFile& settings) override
    {
        settings.Set("Power", "LowBattery", std::to_string(m_lowOn->isChecked() ? m_low->value() : 0));
        settings.Set("Power", "CriticalBattery", std::to_string(m_criticalOn->isChecked() ? m_critical->value() : 0));
        settings.Set("Power", "CriticalAction", Chosen(*m_action));
    }

private:
    QCheckBox* m_lowOn;
    QSlider* m_low;
    QCheckBox* m_criticalOn;
    QSlider* m_critical;
    QComboBox* m_action;
};

class AdvancedTab final : public SettingsTab {
    Q_OBJECT
public:
    explicit AdvancedTab(Battery& battery)
    {
        Picture(this, "power-options", 12, 12);
        Text(this, tr("Select the power-saving settings you want to use."), 61, 20, 300);
        (new QGroupBox(tr("Options"), this))->setGeometry(13, 54, 355, 66);
        auto const option = [&](QString const& text, int y) {
            auto* box = new QCheckBox(text, this);
            box->setGeometry(24, y, 330, 17);
            connect(box, &QCheckBox::clicked, this, &SettingsTab::Modified);
            return box;
        };
        m_icon = option(tr("Al&ways show icon on the taskbar."), 73);
        m_password = option(tr("Prompt for &password when computer goes off standby."), 94);
        (new QGroupBox(tr("Power buttons"), this))->setGeometry(13, 130, 355, 112);
        auto const add = [&](QString const& name, int y) {
            Text(this, name, 24, y + 4, 190);
            return ActionBox(this, name, 215, y, 143, true);
        };
        m_power = add(tr("When I press the power button:"), 148);
        m_sleep = add(tr("When I press the sleep button:"), 178);
        m_lid = add(tr("When I close the lid of my computer:"), 208);
        // Only with the program that knows them
        auto const known = QDBusConnection::systemBus().interface();
        bool const hasProfiles = known && (known->isServiceRegistered(QStringLiteral("net.hadess.PowerProfiles")) || known->activatableServiceNames().value().contains(QStringLiteral("net.hadess.PowerProfiles")));
        auto const profile = [&](QString const& name, int y) {
            Text(this, name, 24, y + 4, 190)->setVisible(hasProfiles);
            auto* box = new QComboBox(this);
            box->setGeometry(215, y, 143, 21);
            box->setAccessibleName(name);
            box->addItem(tr("Leave as it is"), QString());
            box->addItem(tr("Save power"), QStringLiteral("power-saver"));
            box->addItem(tr("Balanced"), QStringLiteral("balanced"));
            box->addItem(tr("Performance"), QStringLiteral("performance"));
            box->setVisible(hasProfiles);
            connect(box, &QComboBox::activated, this, &SettingsTab::Modified);
            return box;
        };
        auto* group = new QGroupBox(tr("Speed of the processor"), this);
        group->setGeometry(13, 252, 355, 82);
        group->setVisible(hasProfiles);
        group->lower();
        m_profile = profile(tr("Plugged in:"), 270);
        m_batteryProfile = profile(tr("Running on batteries:"), 300);
        if (!hasProfiles)
            Text(this, tr("The package power-profiles-daemon adds the choice between saving power and performance."), 15, 256, 350, 30);
        (void)battery;
    }
    void Load(ConfigFile const& settings) override
    {
        auto const options = PowerOptions::Load(settings);
        m_icon->setChecked(settings.GetBool("Taskbar", "ShowPower").value_or(true));
        m_password->setChecked(settings.GetBool("ScreenLock", "BeforeSleep").value_or(true));
        Choose(*m_power, options.powerButton);
        Choose(*m_sleep, options.sleepButton);
        Choose(*m_lid, options.lid);
        m_profile->setCurrentIndex(std::max(0, m_profile->findData(QString::fromStdString(options.profile))));
        m_batteryProfile->setCurrentIndex(std::max(0, m_batteryProfile->findData(QString::fromStdString(options.profileOnBattery))));
    }
    void Save(ConfigFile& settings) override
    {
        settings.Set("Taskbar", "ShowPower", m_icon->isChecked() ? "true" : "false");
        settings.Set("ScreenLock", "BeforeSleep", m_password->isChecked() ? "true" : "false");
        settings.Set("Power", "PowerButton", Chosen(*m_power));
        settings.Set("Power", "SleepButton", Chosen(*m_sleep));
        settings.Set("Power", "LidClosed", Chosen(*m_lid));
        settings.Set("Power", "Profile", m_profile->currentData().toString().toStdString());
        settings.Set("Power", "ProfileBattery", m_batteryProfile->currentData().toString().toStdString());
    }

private:
    QCheckBox* m_icon;
    QCheckBox* m_password;
    QComboBox* m_power;
    QComboBox* m_sleep;
    QComboBox* m_lid;
    QComboBox* m_profile;
    QComboBox* m_batteryProfile;
};

class MeterTab final : public SettingsTab {
    Q_OBJECT
public:
    explicit MeterTab(Battery& battery)
        : m_battery(battery)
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
        m_time = Text(this, {}, 80, 126, 280);
        connect(&battery, &Battery::Changed, this, &MeterTab::Show);
        Show();
    }
    void Load(ConfigFile const&) override { }
    void Save(ConfigFile&) override { }

private:
    void Show()
    {
        auto const& status = m_battery.Current();
        m_icon->setPixmap(QIcon::fromTheme(status.isInUse ? QStringLiteral("battery") : QStringLiteral("power-plug")).pixmap(32, 32));
        m_source->setText(!status.isInUse ? tr("AC power") : status.isUps ? tr("UPS") : tr("Batteries"));
        m_percent->setText(status.isCharging ? tr("%1% (charging)").arg(status.percent) : tr("%1%").arg(status.percent));
        m_bar->setValue(status.percent);
        int const minutes = status.secondsLeft / 60;
        m_time->setText(status.secondsLeft < 0 ? QString() : tr("Total time remaining:  %1:%2").arg(minutes / 60).arg(minutes % 60, 2, 10, QLatin1Char('0')));
    }
    Battery& m_battery;
    QLabel* m_time;
    QLabel* m_icon;
    QLabel* m_source;
    QLabel* m_percent;
    QProgressBar* m_bar;
};

}

// "Power Meter", which the icon in the tray opens. Its places are those of
// Windows 2000.
static void ShowMeter()
{
    auto* dialog = new QDialog;
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle(MeterTab::tr("Power Meter"));
    dialog->setFixedSize(376, 353);
    auto* battery = new Battery(dialog);
    auto const option = [dialog](QString const& text, int x, int width, char const* section, char const* key) {
        auto* box = new QCheckBox(text, dialog);
        box->setGeometry(x, 9, width, 17);
        box->setChecked(ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}).GetBool(section, key).value_or(true));
        QObject::connect(box, &QCheckBox::toggled, dialog, [section, key](bool on) {
            auto settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
            settings.Set(section, key, on ? "true" : "false");
            settings.Save(XdgPaths::SettingsFile());
        });
        return box;
    };
    option(MeterTab::tr("Always show icon on the &taskbar."), 9, 185, "Taskbar", "ShowPower");
    auto* details = option(MeterTab::tr("Show &details for each battery."), 203, 170, "Power", "ShowDetails");
    (new QGroupBox(MeterTab::tr("Power status"), dialog))->setGeometry(14, 34, 350, 305);
    auto* icon = Picture(dialog, "battery", 43, 61);
    QLabel* values[3];
    int y = 60;
    int row = 0;
    for (auto const& text : { MeterTab::tr("Current power source:"), MeterTab::tr("Total battery power remaining:"), MeterTab::tr("Total time remaining:") }) {
        Text(dialog, text, 89, y, 152);
        values[row++] = Text(dialog, {}, 245, y, 115);
        y += 16;
    }
    auto* bar = new QProgressBar(dialog);
    bar->setGeometry(27, 124, 323, 22);
    bar->setTextVisible(false);
    auto* list = new QWidget(dialog);
    list->setGeometry(20, 110, 336, 220);
    auto const show = [=] {
        auto const& status = battery->Current();
        bool const isThere = status.isPresent;
        icon->setPixmap(QIcon::fromTheme(isThere ? Battery::IconFor(status) : QStringLiteral("power-plug"), QIcon::fromTheme(QStringLiteral("battery"))).pixmap(32, 32));
        values[0]->setText(!status.isInUse ? MeterTab::tr("AC power") : status.isUps ? MeterTab::tr("UPS") : MeterTab::tr("Batteries"));
        values[1]->setText(!isThere ? MeterTab::tr("There is no battery") : status.isCharging ? MeterTab::tr("%1% (charging)").arg(status.percent) : MeterTab::tr("%1%").arg(status.percent));
        int const minutes = status.secondsLeft / 60;
        values[2]->setText(status.secondsLeft < 0 ? MeterTab::tr("Unknown") : minutes < 60 ? MeterTab::tr("%1 min").arg(minutes) : MeterTab::tr("%1:%2 hours").arg(minutes / 60).arg(minutes % 60, 2, 10, QLatin1Char('0')));
        bar->setValue(status.percent);
        bar->setVisible(isThere && !details->isChecked());
        list->setVisible(isThere && details->isChecked());
        for (auto* child : list->findChildren<QWidget*>(Qt::FindDirectChildrenOnly))
            delete child;
        int number = 0;
        for (auto const& one : battery->Each()) {
            int const x = 83 * (number % 4);
            int const top = 90 * (number / 4);
            auto* name = new QLabel(QStringLiteral("#%1").arg(++number), list);
            name->setGeometry(x + 26, top + 2, 30, 16);
            auto* picture = new QLabel(list);
            picture->setFrameStyle(int(QFrame::Box) | int(QFrame::Plain));
            picture->setPixmap(QIcon::fromTheme(Battery::IconFor(one), QIcon::fromTheme(QStringLiteral("battery"))).pixmap(32, 32));
            picture->setGeometry(x + 18, top + 21, 27, 35);
            picture->setAlignment(Qt::AlignCenter);
            auto* percent = new QLabel(MeterTab::tr("%1%").arg(one.percent), list);
            percent->setGeometry(x + 53, top + 30, 34, 16);
            for (QWidget* widget : { static_cast<QWidget*>(name), static_cast<QWidget*>(picture), static_cast<QWidget*>(percent) })
                widget->show();
        }
    };
    show();
    QObject::connect(battery, &Battery::Changed, dialog, show);
    QObject::connect(details, &QCheckBox::toggled, dialog, show);
    MarkAsDialog(*dialog);
    dialog->show();
}

void ShowPower(QString const& page)
{
    if (page == QLatin1String("meter")) {
        ShowMeter();
        return;
    }
    auto* window = new SettingsWindow(XdgPaths::IsSince("Vista") ? SchemesTab::tr("Power Options") : SchemesTab::tr("Power Options Properties"));
    window->setAttribute(Qt::WA_DeleteOnClose);
    window->SetSize(398, 423);
    // It takes a moment until it is known whether there is one.
    auto* battery = new Battery(window);
    window->AddTab(new SchemesTab(*battery), SchemesTab::tr("Power Schemes"), QStringLiteral("schemes"));
    window->AddTab(new AdvancedTab(*battery), SchemesTab::tr("Advanced"), QStringLiteral("advanced"));
    auto const add = [window, battery, page] {
        if (!battery->Current().isPresent || window->findChild<MeterTab*>())
            return;
        window->AddTab(new AlarmsTab, SchemesTab::tr("Alarms"), QStringLiteral("alarms"));
        window->AddTab(new MeterTab(*battery), SchemesTab::tr("Power Meter"), QStringLiteral("meter"));
        window->OpenTab(page);
    };
    QObject::connect(battery, &Battery::Changed, window, add);
    add();
    window->show();
}

}

#include "Power.moc"
