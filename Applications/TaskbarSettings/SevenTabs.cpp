// SPDX-License-Identifier: BSD-2-Clause
#include "SevenTabs.h"

#include "AdvancedTab.h"
#include "ClockTab.h"
#include "WorkspacesTab.h"

#include <LibVitreShell/Launcher.h>
#include <LibVitreShell/Power.h>
#include <LibVitreShell/SwitchUser.h>

#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QFrame>
#include <QGroupBox>
#include <QLabel>
#include <QPushButton>

namespace Vitre {

// All places are from the real window, with the letters that it has there.
static QLabel* AddText(QWidget* parent, QString const& text, QRect const& place)
{
    auto* label = new QLabel(text, parent);
    label->setWordWrap(true);
    label->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    label->setGeometry(place);
    return label;
}

static void AddGroup(QWidget* parent, QString const& title, QRect const& place)
{
    auto* group = new QGroupBox(title, parent);
    group->setGeometry(place);
    group->lower();
}

static QPushButton* AddButton(QWidget* parent, QString const& text, QRect const& place)
{
    auto* button = new QPushButton(text, parent);
    button->setAutoDefault(false);
    button->setGeometry(place);
    return button;
}

static void AddLink(QWidget* parent, QString const& text, QPoint at, std::function<void()> act)
{
    auto* link = new QLabel(QStringLiteral("<a href=\"#\">%1</a>").arg(text.toHtmlEscaped()), parent);
    link->setGeometry(at.x(), at.y(), 330, 16);
    QObject::connect(link, &QLabel::linkActivated, parent, std::move(act));
}

static void Choose(QComboBox* box, QString const& id) { box->setCurrentIndex(std::max(0, box->findData(id))); }

SevenTaskbarTab::SevenTaskbarTab()
{
    auto const box = [this](QString const& text, int y) {
        auto* check = new QCheckBox(text, this);
        check->setGeometry(23, y, 330, 17);
        connect(check, &QCheckBox::clicked, this, &SettingsTab::Modified);
        return check;
    };
    auto const list = [this](QString const& text, int y, QList<std::pair<QString, char const*>> const& choices) {
        auto* label = new QLabel(text, this);
        label->setGeometry(23, y + 3, 150, 16);
        auto* combo = new QComboBox(this);
        combo->setGeometry(179, y, 165, 21);
        for (auto const& [name, id] : choices)
            combo->addItem(name, QString::fromLatin1(id));
        label->setBuddy(combo);
        connect(combo, &QComboBox::activated, this, &SettingsTab::Modified);
        return combo;
    };
    AddGroup(this, tr("Taskbar appearance"), { 14, 11, 357, 147 });
    m_locked = box(tr("&Lock the taskbar"), 28);
    m_autoHide = box(tr("A&uto-hide the taskbar"), 51);
    m_smallIcons = box(tr("Use small &icons"), 74);
    m_edge = list(tr("&Taskbar location on screen:"), 97, { { tr("Bottom"), "Bottom" }, { tr("Left"), "Left" }, { tr("Right"), "Right" }, { tr("Top"), "Top" } });
    m_combine = list(tr("Taskbar &buttons:"), 126, { { tr("Always combine, hide labels"), "Always" }, { tr("Combine when taskbar is full"), "WhenFull" }, { tr("Never combine"), "Never" } });
    AddGroup(this, tr("Notification area"), { 14, 166, 357, 54 });
    AddText(this, tr("Customize which icons and notifications appear in the notification area."), { 23, 184, 258, 30 });
    connect(AddButton(this, tr("&Customize..."), { 286, 184, 73, 21 }), &QPushButton::clicked, this, [] {
        Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/FileManager"), QStringLiteral("control:/NotificationAreaIcons") });
    });
    AddGroup(this, tr("Preview desktop with Aero Peek"), { 14, 228, 357, 77 });
    AddText(this, tr("Temporarily view the desktop when you move your mouse to the Show desktop button at end of the taskbar."), { 23, 245, 335, 30 });
    m_peek = box(tr("Use Aero &Peek to preview the desktop"), 277);
    // What Windows has not
    AddLink(this, tr("Format of the clock and virtual desktops"), { 14, 323 }, [this] {
        SettingsWindow window(tr("Clock and Virtual Desktops"), this);
        window.SetSize(339, 375);
        window.AddTab(new ClockTab, tr("Clock"), QStringLiteral("clock"));
        window.AddTab(new WorkspacesTab, tr("Virtual Desktops"), QStringLiteral("workspaces"));
        window.exec();
    });
}

void SevenTaskbarTab::Load(ConfigFile const& settings)
{
    m_locked->setChecked(settings.GetBool("Taskbar", "Locked").value_or(true));
    m_autoHide->setChecked(settings.GetBool("Taskbar", "AutoHide").value_or(false));
    m_smallIcons->setChecked(settings.GetBool("Taskbar", "SmallIcons").value_or(false));
    m_peek->setChecked(settings.GetBool("Taskbar", "Peek").value_or(true));
    Choose(m_edge, QString::fromStdString(settings.Get("Taskbar", "Edge").value_or("Bottom")));
    Choose(m_combine, QString::fromStdString(settings.Get("Taskbar", "Combine").value_or("Always")));
}

void SevenTaskbarTab::Save(ConfigFile& settings)
{
    auto const set = [&](char const* key, QCheckBox const* box) { settings.Set("Taskbar", key, box->isChecked() ? "true" : "false"); };
    set("Locked", m_locked);
    set("AutoHide", m_autoHide);
    set("SmallIcons", m_smallIcons);
    set("Peek", m_peek);
    settings.Set("Taskbar", "Edge", m_edge->currentData().toString().toStdString());
    settings.Set("Taskbar", "Combine", m_combine->currentData().toString().toStdString());
}

SevenStartTab::SevenStartTab()
{
    AddText(this, tr("To customize how links, icons, and menus look and behave in the Start menu, click Customize."), { 14, 11, 262, 30 });
    connect(AddButton(this, tr("&Customize..."), { 293, 8, 76, 21 }), &QPushButton::clicked, this, [this] {
        SettingsWindow window(tr("Customize Start Menu"), this);
        window.SetSize(339, 375);
        window.AddTab(new AdvancedTab, tr("Start Menu"), QStringLiteral("menu"));
        window.exec();
    });
    auto* label = new QLabel(tr("Power &button action:"), this);
    label->setGeometry(14, 56, 112, 16);
    m_power = new QComboBox(this);
    m_power->setGeometry(129, 53, 149, 21);
    label->setBuddy(m_power);
    if (SwitchUser::IsAvailable())
        m_power->addItem(tr("Switch user"), QStringLiteral("SwitchUser"));
    m_power->addItem(tr("Log off"), QStringLiteral("LogOff"));
    m_power->addItem(tr("Lock"), QStringLiteral("Lock"));
    m_power->addItem(tr("Restart"), QStringLiteral("Restart"));
    if (!Power::CommandFor(Power::Action::StandBy).isEmpty())
        m_power->addItem(tr("Sleep"), QStringLiteral("Sleep"));
    if (Power::CanHibernate())
        m_power->addItem(tr("Hibernate"), QStringLiteral("Hibernate"));
    m_power->addItem(tr("Shut down"), QStringLiteral("ShutDown"));
    connect(m_power, &QComboBox::activated, this, &SettingsTab::Modified);
    AddGroup(this, tr("Privacy"), { 14, 88, 357, 81 });
    m_programs = new QCheckBox(tr("Store and display recently opened &programs in the Start menu"), this);
    m_programs->setGeometry(25, 108, 340, 17);
    m_items = new QCheckBox(tr("Store and display recently opened items in the Start &menu and the\ntaskbar"), this);
    m_items->setGeometry(25, 129, 340, 32);
    for (auto* box : { m_programs, m_items })
        connect(box, &QCheckBox::clicked, this, &SettingsTab::Modified);
}

void SevenStartTab::Load(ConfigFile const& settings)
{
    if (int const index = m_power->findData(QString::fromStdString(settings.Get("StartMenu", "PowerButton").value_or("ShutDown"))); index >= 0)
        m_power->setCurrentIndex(index);
    else
        m_power->setCurrentIndex(m_power->count() - 1);
    m_programs->setChecked(settings.GetBool("StartMenu", "KeepPrograms").value_or(true));
    m_items->setChecked(settings.GetBool("StartMenu", "KeepItems").value_or(true));
}

void SevenStartTab::Save(ConfigFile& settings)
{
    settings.Set("StartMenu", "PowerButton", m_power->currentData().toString().toStdString());
    settings.Set("StartMenu", "KeepPrograms", m_programs->isChecked() ? "true" : "false");
    settings.Set("StartMenu", "KeepItems", m_items->isChecked() ? "true" : "false");
}

SevenToolbarsTab::SevenToolbarsTab()
{
    AddText(this, tr("Select which toolbars to add to the taskbar."), { 14, 11, 340, 16 });
    auto* list = new QFrame(this);
    list->setFrameStyle(int(QFrame::Panel) | int(QFrame::Sunken));
    list->setGeometry(14, 33, 357, 262);
    m_graphs = new QCheckBox(tr("&Graphs of processor and memory"), this);
    m_graphs->setGeometry(20, 38, 340, 17);
    connect(m_graphs, &QCheckBox::clicked, this, &SettingsTab::Modified);
}

void SevenToolbarsTab::Load(ConfigFile const& settings) { m_graphs->setChecked(settings.GetBool("Taskbar", "Graphs").value_or(false)); }
void SevenToolbarsTab::Save(ConfigFile& settings) { settings.Set("Taskbar", "Graphs", m_graphs->isChecked() ? "true" : "false"); }

}
