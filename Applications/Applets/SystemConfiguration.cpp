// SPDX-License-Identifier: BSD-2-Clause
// "System Configuration" (msconfig), which Windows has since 98 and XP, and Windows 2000 never had:
// what starts with the computer. Its places are those of the dialogs of msconfig.exe in XP, Vista
// and 7. What it says about boot loaders are options of the kernel here (KernelMessages), "Safe boot"
// is done by SafeModeGenerator, and services are those of systemd.
#include "StartupItems.h"
#include "Widgets.h"

#include <LibVitreCore/SafeMode.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/About.h>
#include <LibVitreShell/Launcher.h>
#include <LibVitreShell/Power.h>
#include <LibVitreShell/RootDialog.h>

#include <QComboBox>
#include <QCoreApplication>
#include <QDate>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QGroupBox>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QMessageBox>
#include <QProcess>
#include <QRadioButton>
#include <QRegularExpression>
#include <QSpinBox>
#include <QStandardPaths>
#include <QThread>
#include <QTimer>
#include <QTreeWidget>

#include <filesystem>
#include <memory>

namespace Vitre {

namespace {

QString Tr(char const* text) { return QCoreApplication::translate("SystemConfiguration", text); }

// What it has turned off, and when: [Services] and [Startup]
std::filesystem::path OwnFile() { return XdgPaths::SettingsFile().parent_path() / "SystemConfiguration.ini"; }

// Places in the dialogs are in units of their font.
QRect At(int x, int y, int width, int height) { return { x * 3 / 2, y * 13 / 8, width * 3 / 2, height * 13 / 8 }; }

template<typename T>
T* Place(T* widget, int x, int y, int width, int height)
{
    auto place = At(x, y, width, height);
    // Letters are higher than those of the time when these places were chosen.
    if (int const needed = std::min(widget->sizeHint().height(), 23); place.height() < needed && !qobject_cast<QGroupBox*>(widget)) {
        place.translate(0, -(needed - place.height()) / 2);
        place.setHeight(needed);
    }
    widget->setGeometry(place);
    return widget;
}

QString Run(QString const& program, QStringList const& arguments)
{
    QProcess process;
    process.setStandardErrorFile(QProcess::nullDevice());
    process.start(program, arguments);
    if (!process.waitForFinished(8000)) {
        process.kill();
        process.waitForFinished(500);
        return {};
    }
    return QString::fromUtf8(process.readAllStandardOutput());
}

QString OwnProgram(char const* name) { return QCoreApplication::applicationDirPath() + QLatin1Char('/') + QLatin1String(name); }

struct Service {
    QString id;
    QString description;
    QString vendor;
    bool isRunning { false };
    bool isOn { false };
    bool wasOn { false };
    bool isEssential { false };
    bool isOfSystem { false };
    QString disabledAt;
};

struct Boot {
    bool isPossible { false };
    QStringList options; // of the kernel, those that this window knows
    int timeout { -1 };
    struct Entry {
        QString id;
        QString title;
        bool isDefault { false };
        bool isCurrent { false };
    };
    QList<Entry> entries;
};

// Without these nobody could log on, or repair it.
bool IsEssential(QString const& id)
{
    static QRegularExpression const s_essential(QStringLiteral("^(display-manager|vitre32-.*|sddm.*|gdm.*|lightdm.*|greetd.*|ly(@.*)?|lxdm|xdm|plasmalogin.*|dbus.*|polkit.*|systemd-.*|elogind|seatd|getty@.*|sssd.*|accounts-daemon)\\.(service|socket|timer)$"));
    return s_essential.match(id).hasMatch();
}

QList<Service> ReadServices(ConfigFile const& own)
{
    QList<Service> services;
    if (QStandardPaths::findExecutable(QStringLiteral("systemctl")).isEmpty())
        return services;
    QStringList ids;
    for (auto const& line : Run(QStringLiteral("systemctl"), { QStringLiteral("list-unit-files"), QStringLiteral("--type=service"), QStringLiteral("--state=enabled"), QStringLiteral("--no-legend"), QStringLiteral("--no-pager"), QStringLiteral("--plain") }).split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
        // Those with an "@" alone are only templates.
        if (auto const id = line.section(QLatin1Char(' '), 0, 0); !id.contains(QLatin1String("@.")) && !ids.contains(id))
            ids << id;
    }
    QStringList off;
    for (auto const& key : own.Keys("Services")) {
        if (auto const id = QString::fromStdString(key); !ids.contains(id))
            off << id;
    }
    ids << off;
    if (ids.isEmpty())
        return services;
    for (auto const& block : Run(QStringLiteral("systemctl"), QStringList { QStringLiteral("show"), QStringLiteral("--no-pager"), QStringLiteral("--property=Id,Description,ActiveState,FragmentPath,LoadState"), QStringLiteral("--") } + ids).split(QLatin1String("\n\n"))) {
        QHash<QString, QString> values;
        for (auto const& line : block.split(QLatin1Char('\n')))
            values.insert(line.section(QLatin1Char('='), 0, 0), line.section(QLatin1Char('='), 1));
        Service service;
        service.id = values[QStringLiteral("Id")];
        if (service.id.isEmpty() || values[QStringLiteral("LoadState")] == QLatin1String("not-found") || std::ranges::any_of(services, [&](auto const& one) { return one.id == service.id; }))
            continue;
        service.description = values[QStringLiteral("Description")];
        service.isRunning = values[QStringLiteral("ActiveState")] == QLatin1String("active");
        service.isEssential = IsEssential(service.id);
        service.isOn = service.wasOn = !off.contains(service.id);
        service.disabledAt = QString::fromStdString(own.Get("Services", service.id.toStdString()).value_or(""));
        // Those of the system itself come with systemd; all others are packages that were added.
        service.isOfSystem = service.id.startsWith(QLatin1String("systemd-")) || service.id.startsWith(QLatin1String("dbus")) || service.id.startsWith(QLatin1String("getty"));
        service.vendor = service.isOfSystem ? QStringLiteral("systemd") : service.id.startsWith(QLatin1String("vitre32")) ? QStringLiteral("Vitre32")
            : values[QStringLiteral("FragmentPath")].startsWith(QLatin1String("/usr/")) || values[QStringLiteral("FragmentPath")].startsWith(QLatin1String("/lib/")) ? QSysInfo::prettyProductName()
                                                                                                                                                                       : Tr("Unknown");
        services << service;
    }
    std::ranges::sort(services, [](auto const& a, auto const& b) { return a.description.compare(b.description, Qt::CaseInsensitive) < 0; });
    return services;
}

Boot ReadBoot()
{
    Boot boot;
    auto const messages = OwnProgram("KernelMessages");
    boot.isPossible = QFileInfo::exists(messages) && Run(messages, { QStringLiteral("status") }).trimmed() != QLatin1String("unknown");
    if (boot.isPossible) {
        boot.options = Run(messages, { QStringLiteral("options") }).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        bool isNumber = false;
        int const seconds = Run(messages, { QStringLiteral("timeout") }).trimmed().toInt(&isNumber);
        boot.timeout = isNumber ? seconds : -1;
    }
    if (!QStandardPaths::findExecutable(QStringLiteral("bootctl")).isEmpty()) {
        for (auto const& value : QJsonDocument::fromJson(Run(QStringLiteral("bootctl"), { QStringLiteral("list"), QStringLiteral("--json=short"), QStringLiteral("--no-pager") }).toUtf8()).array()) {
            auto const one = value.toObject();
            if (one[QStringLiteral("type")].toString().startsWith(QLatin1String("type")) || !one[QStringLiteral("id")].toString().isEmpty())
                boot.entries << Boot::Entry { one[QStringLiteral("id")].toString(), one[QStringLiteral("showTitle")].toString(one[QStringLiteral("title")].toString()), one[QStringLiteral("isDefault")].toBool(), one[QStringLiteral("isSelected")].toBool() };
        }
    }
    // Users often may not read what the boot loader has.
    if (boot.entries.isEmpty())
        boot.entries << Boot::Entry { {}, QSysInfo::prettyProductName() + QStringLiteral(" (/)"), true, true };
    return boot;
}

// What all pages share, and the only one that changes something
class Plan final : public QObject {
    Q_OBJECT
public:
    Plan()
        : own(ConfigFile::Load(OwnFile()).value_or(ConfigFile {}))
        , services(ReadServices(own))
        , startup(ReadStartup(own))
        , boot(ReadBoot())
        , options(boot.options)
        , timeout(boot.timeout)
    {
    }

    ConfigFile own;
    QList<Service> services;
    QList<StartupItem> startup;
    Boot const boot;
    QStringList options;
    int timeout;
    QString defaultEntry; // empty if it stays

    enum class Mode { Normal, Diagnostic, Selective };
    Mode ModeNow() const
    {
        bool const allServices = std::ranges::all_of(services, &Service::isOn);
        bool const allStartup = std::ranges::all_of(startup, &StartupItem::isOn);
        if (allServices && allStartup)
            return Mode::Normal;
        bool const noServices = std::ranges::none_of(services, [](auto const& one) { return one.isOn && !one.isEssential; });
        return noServices && std::ranges::none_of(startup, &StartupItem::isOn) ? Mode::Diagnostic : Mode::Selective;
    }
    void SetServices(bool isOn)
    {
        for (auto& service : services)
            service.isOn = isOn || service.isEssential;
    }
    void SetStartup(bool isOn)
    {
        for (auto& item : startup)
            item.isOn = isOn;
    }
    void SetOption(QString const& name, bool isOn)
    {
        options.removeIf([&](auto const& one) { return one == name || one.section(QLatin1Char('='), 0, 0) == name.section(QLatin1Char('='), 0, 0); });
        if (isOn)
            options << name;
    }

    bool Apply(QWidget* parent)
    {
        QStringList off;
        QStringList on;
        for (auto const& service : std::as_const(services)) {
            if (service.isOn != service.wasOn)
                (service.isOn ? on : off) << service.id;
        }
        QStringList operations;
        if (!off.isEmpty())
            operations << QStringLiteral("disable ") + off.join(QLatin1Char(' '));
        if (!on.isEmpty())
            operations << QStringLiteral("enable ") + on.join(QLatin1Char(' '));
        auto const sorted = [](QStringList list) {
            list.sort();
            return list;
        };
        if (sorted(options) != sorted(boot.options))
            operations << QStringLiteral("options ") + options.join(QLatin1Char(' '));
        if (timeout >= 0 && timeout != boot.timeout)
            operations << QStringLiteral("timeout %1").arg(timeout);
        if (!defaultEntry.isEmpty())
            operations << QStringLiteral("default ") + defaultEntry;
        if (!operations.isEmpty() && !RootDialog::Run(parent, Tr("System Configuration"), Tr("change how this computer starts"), QStringList { OwnProgram("ConfigureSystem") } + operations))
            return false;
        auto const today = QDate::currentDate().toString(Qt::ISODate).toStdString();
        for (auto& service : services) {
            if (service.isOn && !service.wasOn) {
                own.Remove("Services", service.id.toStdString());
            } else if (!service.isOn && service.wasOn) {
                own.Set("Services", service.id.toStdString(), today);
                service.disabledAt = QString::fromStdString(today);
            }
            service.wasOn = service.isOn;
        }
        for (auto& item : startup) {
            if (item.isOn == item.wasOn)
                continue;
            if (!TurnStartup(item, item.isOn)) {
                QMessageBox::warning(parent, Tr("System Configuration"), Tr("\"%1\" could not be changed.").arg(item.name));
                return false;
            }
            if (item.isOn)
                own.Remove("Startup", item.id.toStdString());
            else
                own.Set("Startup", item.id.toStdString(), today);
            item.disabledAt = QString::fromStdString(today);
            item.wasOn = item.isOn;
        }
        own.Save(OwnFile());
        hasChanged = true;
        return true;
    }
    bool hasChanged { false };

Q_SIGNALS:
    void Changed(); // by one of the pages
};

class Page : public SettingsTab {
    Q_OBJECT
public:
    explicit Page(Plan& plan)
        : m_plan(plan)
    {
        connect(&plan, &Plan::Changed, this, [this] { Show(); });
    }
    void Load(ConfigFile const&) override { Show(); }
    void Save(ConfigFile&) override { }

protected:
    virtual void Show() = 0;
    void Edited()
    {
        Q_EMIT m_plan.Changed();
        Q_EMIT Modified();
    }
    Plan& m_plan;
};

class GeneralPage final : public Page {
public:
    explicit GeneralPage(Plan& plan)
        : Page(plan)
    {
        bool const isNew = XdgPaths::IsSince("Vista");
        if (isNew) {
            Place(new QGroupBox(Tr("Startup selection"), this), 7, 8, 352, 160);
            m_normal = Place(new QRadioButton(Tr("&Normal startup"), this), 15, 20, 336, 10);
            Place(new QLabel(Tr("Load all device drivers and services"), this), 28, 32, 323, 8);
            m_diagnostic = Place(new QRadioButton(Tr("&Diagnostic startup"), this), 15, 48, 336, 10);
            Place(new QLabel(Tr("Load basic devices and services only"), this), 28, 60, 323, 8);
            m_selective = Place(new QRadioButton(Tr("&Selective startup"), this), 15, 76, 336, 10);
            m_services = Place(new QCheckBox(Tr("&Load system services"), this), 35, 91, 316, 10);
            m_startup = Place(new QCheckBox(Tr("L&oad startup items"), this), 35, 106, 316, 10);
            m_original = Place(new QCheckBox(Tr("&Use original boot configuration"), this), 35, 120, 316, 12);
        } else {
            Place(new QGroupBox(Tr("Startup Selection"), this), 5, 5, 355, 165);
            m_normal = Place(new QRadioButton(Tr("&Normal Startup - load all device drivers and services"), this), 15, 20, 330, 10);
            m_diagnostic = Place(new QRadioButton(Tr("&Diagnostic Startup - load basic devices and services only"), this), 15, 35, 330, 10);
            m_selective = Place(new QRadioButton(Tr("&Selective Startup"), this), 15, 50, 170, 10);
            // SYSTEM.INI and WIN.INI, which come here, have no counterpart.
            m_services = Place(new QCheckBox(Tr("&Load System Services"), this), 35, 65, 186, 10);
            m_startup = Place(new QCheckBox(Tr("L&oad Startup Items"), this), 35, 80, 175, 10);
            m_original = Place(new QCheckBox(Tr("&Use original boot options"), this), 35, 95, 188, 12);
        }
        m_services->setTristate(true);
        m_startup->setTristate(true);
        connect(m_normal, &QRadioButton::clicked, this, [this] {
            m_plan.SetServices(true);
            m_plan.SetStartup(true);
            m_wantsSelective = false;
            Edited();
        });
        connect(m_diagnostic, &QRadioButton::clicked, this, [this] {
            m_plan.SetServices(false);
            m_plan.SetStartup(false);
            m_wantsSelective = false;
            Edited();
        });
        connect(m_selective, &QRadioButton::clicked, this, [this] {
            m_wantsSelective = true;
            Show();
        });
        connect(m_services, &QCheckBox::clicked, this, [this] { Change(&Plan::SetServices, m_services); });
        connect(m_startup, &QCheckBox::clicked, this, [this] { Change(&Plan::SetStartup, m_startup); });
        connect(m_original, &QCheckBox::clicked, this, [this] {
            m_plan.options.clear();
            Edited();
        });
    }

    // The first page does it for all of them, with one password.
    bool Confirm() override
    {
        if (!m_plan.Apply(window()))
            return false;
        Show();
        return true;
    }

protected:
    void Show() override
    {
        auto const mode = m_plan.ModeNow();
        bool const isSelective = m_wantsSelective || mode == Plan::Mode::Selective || !m_plan.options.isEmpty();
        (isSelective ? m_selective : mode == Plan::Mode::Normal ? m_normal : m_diagnostic)->setChecked(true);
        auto const state = [](auto const& list, auto const& counts) {
            bool const all = std::ranges::all_of(list, [&](auto const& one) { return one.isOn; });
            bool const none = std::ranges::none_of(list, [&](auto const& one) { return one.isOn && counts(one); });
            return all ? Qt::Checked : none ? Qt::Unchecked : Qt::PartiallyChecked;
        };
        m_services->setCheckState(state(m_plan.services, [](Service const& one) { return !one.isEssential; }));
        m_startup->setCheckState(state(m_plan.startup, [](StartupItem const&) { return true; }));
        m_original->setChecked(m_plan.options.isEmpty());
        for (auto* box : { m_services, m_startup })
            box->setEnabled(isSelective);
        m_services->setEnabled(isSelective && !m_plan.services.isEmpty());
        // It can only be turned back, and changed on the other page.
        m_original->setEnabled(isSelective && !m_plan.options.isEmpty());
    }

private:
    void Change(void (Plan::*set)(bool), QCheckBox* box)
    {
        // A click never leaves it half way.
        bool const isOn = box->checkState() != Qt::Unchecked;
        box->setChecked(isOn);
        m_wantsSelective = true;
        (m_plan.*set)(isOn);
        Edited();
    }

    QRadioButton* m_normal;
    QRadioButton* m_diagnostic;
    QRadioButton* m_selective;
    QCheckBox* m_services;
    QCheckBox* m_startup;
    QCheckBox* m_original;
    bool m_wantsSelective { false };
};

class BootPage final : public Page {
public:
    explicit BootPage(Plan& plan)
        : Page(plan)
    {
        m_entries = Place(new QListWidget(this), 7, 7, 352, 65);
        auto* more = Place(new QPushButton(Tr("Ad&vanced options..."), this), 7, 75, 85, 14);
        m_default = Place(new QPushButton(Tr("&Set as default"), this), 97, 75, 71, 14);
        // Never from here: Windows can always make its own entry again, and we can't.
        Place(new QPushButton(Tr("&Delete"), this), 173, 75, 71, 14)->setEnabled(false);
        auto* group = Place(new QGroupBox(Tr("Boot options"), this), 7, 94, 250, 77);
        auto const box = [&](QString const& text, int x, int y, int width, QString const& tip) {
            auto* check = Place(new QCheckBox(text, this), x, y, width, 10);
            check->setToolTip(tip);
            return check;
        };
        m_safe = box(Tr("Sa&fe boot"), 18, 107, 122, Tr("Only what is needed to log on"));
        int y = 119;
        for (auto const& [text, kind, tip] : { std::tuple { Tr("&Minimal"), "minimal", Tr("The desktop without a network, and without the services and programs that start by themselves") },
                 { Tr("A&lternate shell"), "shell", Tr("A text console instead of the desktop") }, { Tr("Active Directory re&pair"), "", Tr("Only Windows servers have that") }, { Tr("Net&work"), "network", Tr("The desktop, with a network") } }) {
            auto* radio = Place(new QRadioButton(text, this), 28, y, 112, 10);
            radio->setToolTip(tip);
            radio->setProperty("kind", QLatin1String(kind));
            connect(radio, &QRadioButton::clicked, this, [this] { ChangeSafe(); });
            m_kinds << radio;
            y += 12;
        }
        connect(m_safe, &QCheckBox::clicked, this, [this] {
            if (m_safe->isChecked())
                m_kinds[0]->setChecked(true);
            ChangeSafe();
        });
        y = 107;
        for (auto const& [text, option, tip] : { std::tuple { Tr("&No GUI boot"), "vitre32.boot=0", Tr("Without the boot screen") }, { Tr("&Boot log"), "systemd.log_level=debug", Tr("Writes all that happens to the log, which Event Viewer shows") },
                 { Tr("Bas&e video"), "nomodeset", Tr("Without the driver of the graphics card. The desktop may be slow, or not start at all") }, { Tr("&OS boot information"), "systemd.show_status=1", Tr("Shows what is started") } }) {
            auto* check = box(text, 145, y, 105, tip);
            check->setProperty("option", QLatin1String(option));
            connect(check, &QCheckBox::clicked, this, [this, check] {
                m_plan.SetOption(check->property("option").toString(), check->isChecked());
                Edited();
            });
            m_checks << check;
            y += 12;
        }
        m_timeout = Place(new QLineEdit(this), 261, 104, 46, 12);
        auto* timeout = Place(new QLabel(Tr("&Timeout:"), this), 261, 94, 64, 8);
        timeout->setBuddy(m_timeout);
        m_timeout->setValidator(new QIntValidator(0, 999, m_timeout));
        Place(new QLabel(Tr("seconds"), this), 311, 106, 52, 8);
        connect(m_timeout, &QLineEdit::textEdited, this, [this](QString const& text) {
            if (!text.isEmpty()) {
                m_plan.timeout = text.toInt();
                Q_EMIT Modified();
            }
        });
        connect(more, &QPushButton::clicked, this, &BootPage::EditMore);
        connect(m_default, &QPushButton::clicked, this, [this] {
            if (auto const* item = m_entries->currentItem())
                m_plan.defaultEntry = item->data(Qt::UserRole).toString();
            Edited();
        });
        connect(m_entries, &QListWidget::currentRowChanged, this, [this] { ShowDefault(); });
        group->setEnabled(m_plan.boot.isPossible);
        more->setEnabled(m_plan.boot.isPossible);
        m_timeout->setEnabled(m_plan.boot.isPossible && m_plan.timeout >= 0);
        if (!m_plan.boot.isPossible) {
            for (auto* child : findChildren<QAbstractButton*>())
                child->setEnabled(false);
            auto* text = Place(new QLabel(Tr("This boot loader is not known, so its options can't be changed here."), this), 261, 122, 98, 48);
            text->setWordWrap(true);
        }
        m_kinds[2]->setEnabled(false);
    }

protected:
    void Show() override
    {
        int const row = std::max(0, m_entries->currentRow());
        QSignalBlocker const blocker(m_entries);
        m_entries->clear();
        for (auto const& entry : m_plan.boot.entries) {
            auto text = entry.title;
            QStringList about;
            if (entry.isCurrent)
                about << Tr("Current OS");
            if (m_plan.defaultEntry.isEmpty() ? entry.isDefault : entry.id == m_plan.defaultEntry)
                about << Tr("Default OS");
            if (!about.isEmpty())
                text += QStringLiteral(" : ") + about.join(QStringLiteral("; "));
            auto* item = new QListWidgetItem(text, m_entries);
            item->setData(Qt::UserRole, entry.id);
        }
        m_entries->setCurrentRow(row);
        QString safe;
        for (auto const& option : m_plan.options) {
            if (option.startsWith(QLatin1String("vitre32.safe=")))
                safe = option.mid(13);
        }
        m_safe->setChecked(!safe.isEmpty());
        for (auto* radio : m_kinds) {
            radio->setAutoExclusive(false);
            radio->setChecked(!safe.isEmpty() && radio->property("kind").toString() == safe);
            radio->setAutoExclusive(true);
            radio->setEnabled(!safe.isEmpty() && !radio->property("kind").toString().isEmpty());
        }
        for (auto* check : m_checks)
            check->setChecked(m_plan.options.contains(check->property("option").toString()));
        if (!m_timeout->hasFocus())
            m_timeout->setText(m_plan.timeout < 0 ? QString() : QString::number(m_plan.timeout));
        ShowDefault();
    }

private:
    void ShowDefault()
    {
        auto const* item = m_entries->currentItem();
        m_default->setEnabled(item && !item->data(Qt::UserRole).toString().isEmpty() && m_plan.boot.entries.size() > 1);
    }

    void ChangeSafe()
    {
        QString kind = QStringLiteral("minimal");
        for (auto const* radio : m_kinds) {
            if (radio->isChecked())
                kind = radio->property("kind").toString();
        }
        m_plan.SetOption(QStringLiteral("vitre32.safe=") + kind, m_safe->isChecked());
        Edited();
    }

    // "BOOT Advanced Options"
    void EditMore()
    {
        QDialog dialog(this);
        dialog.setWindowTitle(Tr("BOOT Advanced Options"));
        dialog.setFixedSize(At(0, 0, 251, 108).size());
        auto const value = [&](char const* name) {
            for (auto const& option : m_plan.options) {
                if (option.startsWith(QLatin1String(name)))
                    return option.mid(qsizetype(qstrlen(name)));
            }
            return QString();
        };
        auto* few = Place(new QCheckBox(Tr("&Number of processors:"), &dialog), 7, 8, 119, 10);
        auto* processors = new QComboBox(&dialog);
        int const most = std::max(1, QThread::idealThreadCount());
        for (int i = 1; i <= std::max(most, value("maxcpus=").toInt()); i *= 2)
            processors->addItem(QString::number(i));
        if (processors->findText(QString::number(most)) < 0)
            processors->addItem(QString::number(most));
        processors->setGeometry(At(7, 21, 83, 14));
        if (auto const now = value("maxcpus="); !now.isEmpty()) {
            few->setChecked(true);
            if (processors->findText(now) < 0)
                processors->addItem(now);
            processors->setCurrentText(now);
        } else {
            processors->setCurrentText(QString::number(most));
        }
        auto* little = Place(new QCheckBox(Tr("&Maximum memory:"), &dialog), 136, 8, 95, 10);
        auto* memory = new QSpinBox(&dialog);
        memory->setGeometry(At(136, 21, 83, 14));
        // With less, neither the kernel nor the desktop would start.
        memory->setRange(1024, 1 << 22);
        memory->setSingleStep(256);
        memory->setValue(4096);
        if (auto now = value("mem="); !now.isEmpty()) {
            now.chop(1); // M
            little->setChecked(true);
            memory->setValue(now.toInt());
        }
        auto* debug = Place(new QCheckBox(Tr("&Debug"), &dialog), 7, 46, 130, 10);
        debug->setToolTip(Tr("The kernel tells all that it does"));
        debug->setChecked(m_plan.options.contains(QStringLiteral("debug")));
        for (auto const& [check, widget] : { std::pair<QCheckBox*, QWidget*> { few, processors }, { little, memory } }) {
            widget->setEnabled(check->isChecked());
            connect(check, &QCheckBox::toggled, widget, &QWidget::setEnabled);
        }
        auto* ok = new QPushButton(Tr("OK"), &dialog);
        ok->setGeometry(At(139, 87, 50, 14));
        ok->setDefault(true);
        auto* cancel = new QPushButton(Tr("Cancel"), &dialog);
        cancel->setGeometry(At(194, 87, 50, 14));
        connect(ok, &QPushButton::clicked, &dialog, &QDialog::accept);
        connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
        if (dialog.exec() != QDialog::Accepted)
            return;
        m_plan.SetOption(QStringLiteral("maxcpus=") + processors->currentText(), few->isChecked());
        m_plan.SetOption(QStringLiteral("mem=%1M").arg(memory->value()), little->isChecked());
        m_plan.SetOption(QStringLiteral("debug"), debug->isChecked());
        Edited();
    }

    QListWidget* m_entries;
    QPushButton* m_default;
    QCheckBox* m_safe;
    QList<QRadioButton*> m_kinds;
    QList<QCheckBox*> m_checks;
    QLineEdit* m_timeout;
};

QTreeWidget* MakeList(QWidget* parent, QStringList const& columns, QList<int> const& widths)
{
    auto* list = new QTreeWidget(parent);
    list->setRootIsDecorated(false);
    list->setUniformRowHeights(true);
    list->setAllColumnsShowFocus(true);
    list->setHeaderLabels(columns);
    list->header()->setStretchLastSection(true);
    for (int i = 0; i < widths.size(); ++i)
        list->setColumnWidth(i, widths[i]);
    return list;
}

QString ShownDate(QString const& stored)
{
    auto const date = QDate::fromString(stored, Qt::ISODate);
    return date.isValid() ? QLocale().toString(date, QLocale::ShortFormat) : QString();
}

class ServicesPage final : public Page {
public:
    explicit ServicesPage(Plan& plan)
        : Page(plan)
    {
        bool const isNew = XdgPaths::IsSince("Vista");
        QStringList columns { Tr("Service") };
        QList<int> widths { 230 };
        if (!isNew) {
            columns << Tr("Essential");
            widths << 60;
        }
        columns << Tr("Manufacturer") << Tr("Status");
        widths << 110 << 70;
        if (isNew) {
            columns << Tr("Date Disabled");
            widths << 90;
        }
        m_list = MakeList(this, columns, widths);
        m_list->setGeometry(isNew ? At(6, 5, 352, 140) : At(5, 5, 355, 148));
        auto* on = new QPushButton(Tr("&Enable all"), this);
        auto* off = new QPushButton(Tr("&Disable all"), this);
        m_hide = new QCheckBox(Tr("&Hide all services of the system"), this);
        if (isNew) {
            Place(on, 237, 148, 58, 14);
            Place(off, 300, 148, 58, 14);
            Place(m_hide, 6, 161, 228, 10);
            Place(new QLabel(Tr("Note that services which this computer needs may not be disabled."), this), 6, 147, 228, 10);
        } else {
            Place(m_hide, 7, 161, 230, 10);
            Place(on, 256, 159, 50, 14);
            Place(off, 311, 159, 50, 14);
        }
        connect(on, &QPushButton::clicked, this, [this] { SetAll(true); });
        connect(off, &QPushButton::clicked, this, [this] { SetAll(false); });
        connect(m_hide, &QCheckBox::toggled, this, [this] { Show(); });
        connect(m_list, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem* item, int column) {
            if (column != 0)
                return;
            auto& service = m_plan.services[item->data(0, Qt::UserRole).toInt()];
            bool const isOn = item->checkState(0) == Qt::Checked;
            if (isOn == service.isOn)
                return;
            if (service.isEssential && !isOn) {
                QTimer::singleShot(0, this, [this] {
                    QMessageBox::warning(this, Tr("System Configuration"), Tr("Essential services cannot be disabled. Doing so might prevent the desktop from running on your computer."));
                    Show();
                });
                return;
            }
            service.isOn = isOn;
            QTimer::singleShot(0, this, [this] { Edited(); });
        });
        on->setEnabled(!plan.services.isEmpty());
        off->setEnabled(!plan.services.isEmpty());
        if (plan.services.isEmpty()) {
            auto* text = new QLabel(Tr("This needs systemd, which this computer doesn't use."), m_list->viewport());
            text->move(8, 8);
        }
    }

protected:
    void Show() override
    {
        QSignalBlocker const blocker(m_list);
        auto const scroll = m_list->topLevelItemCount() ? m_list->currentIndex().row() : 0;
        m_list->clear();
        bool const isNew = XdgPaths::IsSince("Vista");
        for (int i = 0; i < m_plan.services.size(); ++i) {
            auto const& service = m_plan.services[i];
            if (m_hide->isChecked() && service.isOfSystem)
                continue;
            QStringList texts { service.description.isEmpty() ? service.id : service.description };
            if (!isNew)
                texts << (service.isEssential ? Tr("Yes") : QString());
            texts << service.vendor << (service.isRunning ? Tr("Running") : Tr("Stopped"));
            if (isNew)
                texts << (service.isOn ? QString() : ShownDate(service.disabledAt));
            auto* item = new QTreeWidgetItem(m_list, texts);
            item->setToolTip(0, service.id);
            item->setData(0, Qt::UserRole, i);
            item->setCheckState(0, service.isOn ? Qt::Checked : Qt::Unchecked);
        }
        m_list->setCurrentItem(m_list->topLevelItem(std::max(0, scroll)));
    }

private:
    // Only those that are shown, as in the original
    void SetAll(bool isOn)
    {
        for (auto& service : m_plan.services) {
            if (!service.isEssential && !(m_hide->isChecked() && service.isOfSystem))
                service.isOn = isOn;
        }
        Edited();
    }

    QTreeWidget* m_list;
    QCheckBox* m_hide;
};

class StartupPage final : public Page {
public:
    explicit StartupPage(Plan& plan)
        : Page(plan)
    {
        bool const isNew = XdgPaths::IsSince("Vista");
        QStringList columns { Tr("Startup Item"), Tr("Command"), Tr("Location") };
        QList<int> widths { 150, 190, 170 };
        if (isNew) {
            columns << Tr("Date Disabled");
            widths = { 140, 170, 130, 80 };
        }
        m_list = MakeList(this, columns, widths);
        m_list->setGeometry(At(5, 5, 355, 148));
        auto* on = Place(new QPushButton(Tr("&Enable all"), this), 184, 157, 85, 14);
        auto* off = Place(new QPushButton(Tr("&Disable all"), this), 275, 157, 85, 14);
        for (auto const& [button, isOn] : { std::pair { on, true }, { off, false } }) {
            connect(button, &QPushButton::clicked, this, [this, isOn = isOn] {
                m_plan.SetStartup(isOn);
                Edited();
            });
        }
        connect(m_list, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem* item, int column) {
            if (column != 0)
                return;
            m_plan.startup[item->data(0, Qt::UserRole).toInt()].isOn = item->checkState(0) == Qt::Checked;
            QTimer::singleShot(0, this, [this] { Edited(); });
        });
    }

protected:
    void Show() override
    {
        QSignalBlocker const blocker(m_list);
        auto const row = m_list->currentIndex().row();
        m_list->clear();
        for (int i = 0; i < m_plan.startup.size(); ++i) {
            auto const& one = m_plan.startup[i];
            QStringList texts { one.name, one.command, QDir::toNativeSeparators(one.directory) };
            if (XdgPaths::IsSince("Vista"))
                texts << (one.isOn ? QString() : ShownDate(one.disabledAt));
            auto* item = new QTreeWidgetItem(m_list, texts);
            for (int column = 1; column < 3; ++column)
                item->setToolTip(column, texts[column]);
            item->setData(0, Qt::UserRole, i);
            item->setCheckState(0, one.isOn ? Qt::Checked : Qt::Unchecked);
        }
        m_list->setCurrentItem(m_list->topLevelItem(std::max(0, row)));
    }

private:
    QTreeWidget* m_list;
};

// Since Vista
class ToolsPage final : public Page {
public:
    explicit ToolsPage(Plan& plan)
        : Page(plan)
    {
        m_list = MakeList(this, { Tr("Tool Name"), Tr("Description") }, { 170, 330 });
        m_list->setGeometry(At(7, 5, 352, 119));
        struct Tool {
            QString name;
            QString about;
            QStringList command;
        };
        auto const own = [](char const* program, QStringList const& arguments = {}) { return QStringList { OwnProgram(program) } + arguments; };
        bool const isSeven = XdgPaths::IsSince("7");
        QList<Tool> tools {
            { Tr("About Windows"), Tr("Display the version of Vitre32."), { QStringLiteral("winver") } },
            { isSeven ? Tr("Action Center") : Tr("Security Center"), Tr("Open the Action Center."), own("FileManager", { QStringLiteral("control:/ActionCenter") }) },
            { Tr("Computer Management"), Tr("View and configure system settings and components."), own("Console", { QStringLiteral("computer") }) },
            { Tr("System Information"), Tr("View advanced information about hardware and software settings."), own("Applets", { QStringLiteral("sysinfo") }) },
            { Tr("Event Viewer"), Tr("View monitoring and troubleshooting messages."), own("Console", { QStringLiteral("events") }) },
            { Tr("Programs"), Tr("Launch, add or remove programs and components."), own("PackageManager") },
            { Tr("System Properties"), Tr("View basic information about your computer system settings."), own("FileManager", { QStringLiteral("control:/System") }) },
            { Tr("Internet Protocol Configuration"), Tr("View and configure network address settings."), own("Terminal", { QStringLiteral("-e"), QStringLiteral("sh"), QStringLiteral("-c"), QStringLiteral("ip address; echo; exec \"${SHELL:-sh}\"") }) },
            { Tr("Performance Monitor"), Tr("Monitor the reliability and performance of your computer."), own("Console", { QStringLiteral("performance") }) },
            { Tr("Task Manager"), Tr("View details about programs and processes running on your computer."), own("SystemMonitor") },
            { Tr("Command Prompt"), Tr("Open a command prompt window."), own("Terminal") },
        };
        if (!isSeven)
            tools.removeAt(1);
        for (auto const& tool : tools) {
            auto* item = new QTreeWidgetItem(m_list, { tool.name, tool.about });
            item->setData(0, Qt::UserRole, tool.command);
        }
        auto* label = Place(new QLabel(Tr("Selected &command:"), this), 7, 126, 352, 10);
        auto* line = new QLineEdit(this);
        line->setGeometry(At(7, 136, 352, 14));
        line->setReadOnly(true);
        label->setBuddy(line);
        auto* launch = Place(new QPushButton(Tr("&Launch"), this), 309, 154, 50, 14);
        auto const start = [this] {
            auto const command = m_list->currentItem() ? m_list->currentItem()->data(0, Qt::UserRole).toStringList() : QStringList();
            if (command == QStringList { QStringLiteral("winver") })
                CreateAboutDialog(window())->open();
            else if (!command.isEmpty())
                Launcher::Run(command);
        };
        connect(launch, &QPushButton::clicked, this, start);
        connect(m_list, &QTreeWidget::itemDoubleClicked, this, start);
        connect(m_list, &QTreeWidget::currentItemChanged, line, [line](QTreeWidgetItem* item) { line->setText(item ? item->data(0, Qt::UserRole).toStringList().join(QLatin1Char(' ')) : QString()); });
        m_list->setCurrentItem(m_list->topLevelItem(0));
    }

protected:
    void Show() override { }

private:
    QTreeWidget* m_list;
};

// "You may need to restart your computer to apply these changes."
void AskToRestart()
{
    QDialog dialog;
    dialog.setWindowTitle(Tr("System Configuration"));
    dialog.setFixedSize(At(0, 0, 230, 52).size());
    auto* text = new QLabel(Tr("You may need to restart your computer to apply these changes. Before restarting, save any open files and close all programs."), &dialog);
    text->setWordWrap(true);
    text->setGeometry(At(7, 6, 216, 23));
    auto* restart = new QPushButton(Tr("&Restart"), &dialog);
    restart->setGeometry(At(19, 32, 92, 14));
    auto* leave = new QPushButton(Tr("E&xit without restart"), &dialog);
    leave->setGeometry(At(119, 32, 92, 14));
    leave->setDefault(true);
    QObject::connect(restart, &QPushButton::clicked, &dialog, &QDialog::accept);
    QObject::connect(leave, &QPushButton::clicked, &dialog, &QDialog::reject);
    if (dialog.exec() == QDialog::Accepted)
        Power::Do(Power::Action::Restart);
}

}

void ShowSystemConfiguration()
{
    bool const isNew = XdgPaths::IsSince("Vista");
    auto* window = new SettingsWindow(isNew ? Tr("System Configuration") : Tr("System Configuration Utility"));
    auto* plan = new Plan;
    plan->setParent(window);
    window->SetSize(578, 372);
    window->AddTab(new GeneralPage(*plan), Tr("General"), QStringLiteral("general"));
    window->AddTab(new BootPage(*plan), isNew ? Tr("Boot") : Tr("BOOT.INI"), QStringLiteral("boot"));
    window->AddTab(new ServicesPage(*plan), Tr("Services"), QStringLiteral("services"));
    window->AddTab(new StartupPage(*plan), Tr("Startup"), QStringLiteral("startup"));
    if (isNew)
        window->AddTab(new ToolsPage(*plan), Tr("Tools"), QStringLiteral("tools"));
    window->OpenTab(QCoreApplication::arguments().value(2));
    // The last window is closed: the program would end before it has asked.
    QObject::connect(window, &QDialog::finished, qApp, [plan] {
        if (plan->hasChanged)
            AskToRestart();
    });
    window->show();
}

}

#include "SystemConfiguration.moc"
