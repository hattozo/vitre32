// SPDX-License-Identifier: BSD-2-Clause
// "Performance Options": what the look of everything may cost. The places are those of
// Windows 7.
#include "Widgets.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreShell/RootDialog.h>

#include <QCoreApplication>
#include <QDialog>
#include <QFile>
#include <QGroupBox>
#include <QHeaderView>
#include <QListWidget>
#include <QLocale>
#include <QMessageBox>
#include <QRadioButton>
#include <QTreeWidget>

namespace Vitre {

namespace {

// One line of the list, and the key that it stands for
struct Effect {
    char const* name;
    char const* section;
    char const* key;
    char const* since; // the first version that has it
    bool byDefault;
};
constexpr Effect s_effects[] = {
    { QT_TRANSLATE_NOOP("Vitre::EffectsPage", "Animate controls and elements inside windows"), "Appearance", "AnimateControls", "Vista", true },
    { QT_TRANSLATE_NOOP("Vitre::EffectsPage", "Animate windows when minimizing and maximizing"), "Appearance", "AnimateWindows", "2000", true },
    { QT_TRANSLATE_NOOP("Vitre::EffectsPage", "Enable Aero Peek"), "Taskbar", "Peek", "7", true },
    { QT_TRANSLATE_NOOP("Vitre::EffectsPage", "Enable transparent glass"), "Appearance", "Transparency", "Vista", true },
    { QT_TRANSLATE_NOOP("Vitre::EffectsPage", "Fade or slide menus into view"), "Appearance", "MenuEffect", "2000", true },
    { QT_TRANSLATE_NOOP("Vitre::EffectsPage", "Show shadows under menus"), "Appearance", "MenuShadows", "2000", true },
    { QT_TRANSLATE_NOOP("Vitre::EffectsPage", "Show shadows under mouse pointer"), "Appearance", "CursorShadow", "2000", true },
    { QT_TRANSLATE_NOOP("Vitre::EffectsPage", "Show shadows under windows"), "Appearance", "WindowShadows", "Vista", true },
    { QT_TRANSLATE_NOOP("Vitre::EffectsPage", "Smooth edges of screen fonts"), "Fonts", "Antialias", "XP", true },
    { QT_TRANSLATE_NOOP("Vitre::EffectsPage", "Use drop shadows for icon labels on the desktop"), "Appearance", "IconLabelShadows", "2000", true },
    { QT_TRANSLATE_NOOP("Vitre::EffectsPage", "Use visual styles on windows and buttons"), "Theme", "Scheme", "XP", true },
};

class EffectsPage final : public SettingsTab {
    Q_OBJECT
public:
    EffectsPage()
    {
        Text(this, tr("Select the settings you want to use for the appearance and performance of Windows on this computer."), 14, 13, 300, 32);
        char const* const names[] = { QT_TR_NOOP("&Let Windows choose what's best for my computer"), QT_TR_NOOP("Adjust for &best appearance"), QT_TR_NOOP("Adjust for best &performance"), QT_TR_NOOP("&Custom:") };
        for (int i = 0; i < 4; ++i) {
            m_choices[i] = new QRadioButton(tr(names[i]), this);
            m_choices[i]->setGeometry(14, 51 + i * 20, 300, 17);
        }
        m_list = new QListWidget(this);
        m_list->setGeometry(14, 131, 320, 292);
        m_list->setAccessibleName(tr("Visual effects"));
        for (auto const& effect : s_effects) {
            if (!XdgPaths::IsSince(effect.since))
                continue;
            auto* item = new QListWidgetItem(tr(effect.name), m_list);
            item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
            item->setCheckState(Qt::Checked);
            m_shown << &effect;
        }
        connect(m_choices[0], &QRadioButton::clicked, this, [this] { SetAll([](Effect const& effect) { return effect.byDefault; }); });
        connect(m_choices[1], &QRadioButton::clicked, this, [this] { SetAll([](Effect const&) { return true; }); });
        connect(m_choices[2], &QRadioButton::clicked, this, [this] { SetAll([](Effect const&) { return false; }); });
        connect(m_choices[3], &QRadioButton::clicked, this, &SettingsTab::Modified);
        connect(m_list, &QListWidget::itemChanged, this, [this] {
            if (m_isLoading)
                return;
            m_choices[3]->setChecked(true);
            Q_EMIT Modified();
        });
    }

    void Load(ConfigFile const& settings) override
    {
        m_isLoading = true;
        bool isAll = true;
        bool isNone = true;
        for (int i = 0; i < m_shown.size(); ++i) {
            bool const isOn = IsOn(settings, *m_shown[i]);
            m_list->item(i)->setCheckState(isOn ? Qt::Checked : Qt::Unchecked);
            isAll = isAll && isOn;
            isNone = isNone && !isOn;
        }
        m_choices[isAll ? 0 : isNone ? 2 : 3]->setChecked(true);
        m_isLoading = false;
    }

    void Save(ConfigFile& settings) override
    {
        for (int i = 0; i < m_shown.size(); ++i) {
            bool const isOn = m_list->item(i)->checkState() == Qt::Checked;
            auto const& effect = *m_shown[i];
            if (isOn == IsOn(settings, effect))
                continue;
            std::string_view const key = effect.key;
            if (key == "MenuEffect") {
                if (isOn)
                    settings.Remove(effect.section, effect.key);
                else
                    settings.Set(effect.section, effect.key, "None");
            } else if (key == "Scheme") {
                // The one from before comes back.
                if (isOn) {
                    auto const before = settings.Get("Theme", "SchemeWithStyle");
                    settings.Set("Theme", "Scheme", before ? *before : UsualScheme());
                    settings.Remove("Theme", "SchemeWithStyle");
                } else {
                    settings.Set("Theme", "SchemeWithStyle", ThemeWatcher::Instance().Current().Name());
                    settings.Set("Theme", "Scheme", "Windows Classic");
                }
            } else {
                settings.Set(effect.section, effect.key, isOn ? "true" : "false");
            }
        }
    }

private:
    static std::string UsualScheme() { return XdgPaths::Edition() == "XP" ? "Windows XP (default blue)" : "Windows Aero"; }
    static bool IsOn(ConfigFile const& settings, Effect const& effect)
    {
        std::string_view const key = effect.key;
        if (key == "MenuEffect")
            return settings.Get(effect.section, effect.key).value_or("") != "None";
        if (key == "Scheme")
            return ThemeWatcher::Instance().Current().GetSkin() != nullptr;
        bool byDefault = effect.byDefault;
        if (key.ends_with("Shadows"))
            byDefault = settings.GetBool("Appearance", "Shadows").value_or(false) || (XdgPaths::IsSince("XP") && (key == "MenuShadows" || key == "IconLabelShadows")) || (key == "WindowShadows" && XdgPaths::IsSince("Vista"));
        return settings.GetBool(effect.section, effect.key).value_or(byDefault);
    }
    template<typename Wanted>
    void SetAll(Wanted const& wanted)
    {
        m_isLoading = true;
        for (int i = 0; i < m_shown.size(); ++i)
            m_list->item(i)->setCheckState(wanted(*m_shown[i]) ? Qt::Checked : Qt::Unchecked);
        m_isLoading = false;
        Q_EMIT Modified();
    }

    QRadioButton* m_choices[4] {};
    QListWidget* m_list;
    QList<Effect const*> m_shown;
    bool m_isLoading { false };
};

QString ReadText(QString const& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString();
}

// Both are up to the kernel and the same for all users.
class AdvancedPage final : public SettingsTab {
    Q_OBJECT
public:
    AdvancedPage()
    {
        (new QGroupBox(tr("Processor scheduling"), this))->setGeometry(14, 13, 320, 104);
        Text(this, tr("Choose how to allocate processor resources."), 24, 34, 300);
        Text(this, tr("Adjust for best performance of:"), 24, 66, 300);
        m_programs = new QRadioButton(tr("&Programs"), this);
        m_services = new QRadioButton(tr("Background &services"), this);
        m_programs->setGeometry(24, 89, 110, 17);
        m_services->setGeometry(148, 89, 160, 17);
        connect(m_programs, &QRadioButton::clicked, this, &SettingsTab::Modified);
        connect(m_services, &QRadioButton::clicked, this, &SettingsTab::Modified);
        (new QGroupBox(tr("Virtual memory"), this))->setGeometry(14, 129, 320, 112);
        Text(this, tr("A paging file is an area on the hard disk that Windows uses as if it were RAM."), 24, 148, 300, 32);
        Text(this, tr("Total paging file size for all drives:"), 24, 184, 200);
        m_total = Text(this, {}, 224, 184, 90);
        auto* details = Button(this, tr("&Details..."), 248, 207);
        connect(details, &QPushButton::clicked, this, &AdvancedPage::ShowSwap);
    }
    void Load(ConfigFile const&) override
    {
        auto const now = ReadText(s_file).trimmed();
        m_before = now != QLatin1String("0");
        (m_before ? m_programs : m_services)->setChecked(true);
        m_programs->setEnabled(!now.isEmpty());
        m_services->setEnabled(!now.isEmpty());
        qint64 total = 0;
        for (auto const& swap : Swaps())
            total += swap.size;
        m_total->setText(Megabytes(total));
    }
    void Save(ConfigFile&) override
    {
        bool const wanted = m_programs->isChecked();
        if (wanted == m_before)
            return;
        // Programs of a session as one group each, so that nothing in the background takes
        // their time. It stays after the next start.
        auto const script = QStringLiteral("echo \"kernel.sched_autogroup_enabled = $1\" > /etc/sysctl.d/90-vitre32.conf && echo \"$1\" > /proc/sys/kernel/sched_autogroup_enabled");
        if (RootDialog::Run(this, tr("Performance Options"), tr("change how the processor's time is shared"), { QStringLiteral("sh"), QStringLiteral("-c"), script, QStringLiteral("sh"), wanted ? QStringLiteral("1") : QStringLiteral("0") }))
            m_before = wanted;
    }

private:
    static inline QString const s_file = QStringLiteral("/proc/sys/kernel/sched_autogroup_enabled");
    struct Swap {
        QString name;
        QString type;
        qint64 size;
        qint64 used;
    };
    static QString Megabytes(qint64 kilobytes) { return tr("%1 MB").arg(QLocale().toString(kilobytes / 1024)); }
    static QList<Swap> Swaps()
    {
        QList<Swap> swaps;
        auto const lines = ReadText(QStringLiteral("/proc/swaps")).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        for (auto const& line : lines.mid(1)) {
            auto const parts = line.simplified().split(QLatin1Char(' '));
            if (parts.size() >= 4)
                swaps << Swap { parts[0], parts[1], parts[2].toLongLong(), parts[3].toLongLong() };
        }
        return swaps;
    }
    void ShowSwap()
    {
        QDialog dialog(this);
        dialog.setWindowTitle(tr("Virtual Memory"));
        dialog.setFixedSize(400, 236);
        Text(&dialog, tr("Paging files and partitions that are in use:"), 11, 11, 378);
        auto* list = new QTreeWidget(&dialog);
        list->setGeometry(11, 31, 378, 160);
        list->setRootIsDecorated(false);
        list->setHeaderLabels({ tr("Drive"), tr("Paging File Size"), tr("In use") });
        list->setColumnWidth(0, 180);
        list->setColumnWidth(1, 100);
        for (auto const& swap : Swaps()) {
            bool const isMemory = swap.name.contains(QLatin1String("zram"));
            new QTreeWidgetItem(list, { isMemory ? tr("Compressed memory (%1)").arg(swap.name) : swap.name, Megabytes(swap.size), Megabytes(swap.used) });
        }
        auto* ok = Button(&dialog, tr("OK"), 314, 202);
        ok->setDefault(true);
        connect(ok, &QPushButton::clicked, &dialog, &QDialog::accept);
        dialog.exec();
    }

    QRadioButton* m_programs;
    QRadioButton* m_services;
    QLabel* m_total;
    bool m_before { true };
};

// Linux does that for all programs and offers no choice.
class PreventionPage final : public SettingsTab {
    Q_OBJECT
public:
    PreventionPage()
    {
        Picture(this, "security-high", 14, 30);
        Text(this, tr("Data Execution Prevention (DEP) helps protect against damage from viruses and other security threats."), 66, 26, 262, 48);
        auto* essential = new QRadioButton(tr("Turn on DEP for essential programs and services only"), this);
        auto* all = new QRadioButton(tr("Turn on DEP for all programs and services"), this);
        essential->setGeometry(14, 88, 318, 17);
        all->setGeometry(14, 114, 318, 17);
        all->setChecked(true);
        essential->setEnabled(false);
        bool const isSupported = ReadText(QStringLiteral("/proc/cpuinfo")).contains(QLatin1String(" nx "));
        Text(this, isSupported ? tr("Your computer's processor supports hardware-based DEP.") : tr("Your computer's processor does not support hardware-based DEP."), 14, 150, 318, 32);
    }
    void Load(ConfigFile const&) override { }
    void Save(ConfigFile&) override { }
};

}

void ShowPerformance()
{
    auto* window = new SettingsWindow(QCoreApplication::translate("Applets", "Performance Options"));
    window->setWindowIcon(QIcon::fromTheme(QStringLiteral("performance-options"), QIcon::fromTheme(QStringLiteral("utilities-system-monitor"))));
    window->setFixedSize(361, 516);
    window->AddTab(new EffectsPage, QCoreApplication::translate("Applets", "Visual Effects"), QStringLiteral("effects"));
    window->AddTab(new AdvancedPage, QCoreApplication::translate("Applets", "Advanced"), QStringLiteral("advanced"));
    window->AddTab(new PreventionPage, QCoreApplication::translate("Applets", "Data Execution Prevention"), QStringLiteral("dep"));
    if (auto const arguments = QCoreApplication::arguments(); arguments.value(2) == QLatin1String("-t"))
        window->OpenTab(arguments.value(3));
    window->show();
}

}

#include "Performance.moc"
