// SPDX-License-Identifier: BSD-2-Clause
#include "XpTabs.h"

#include <LibVitreShell/Banner.h>

#include <QCheckBox>
#include <QGroupBox>
#include <QLabel>
#include <QRadioButton>

namespace Vitre {

XpTaskbarTab::XpTaskbarTab()
{
    (new QGroupBox(tr("Taskbar appearance"), this))->setGeometry(13, 13, 360, 168);
    (new QGroupBox(tr("Notification area"), this))->setGeometry(13, 188, 360, 88);
    m_bar = new QLabel(this);
    m_bar->setGeometry(25, 32, 336, 35);
    m_tray = new QLabel(this);
    m_tray->setGeometry(25, 208, 336, 35);
    auto const add = [&](QString const& text, int y) {
        auto* box = new QCheckBox(text, this);
        box->setGeometry(25, y, 330, 17);
        connect(box, &QCheckBox::clicked, this, [this] {
            ShowPreview();
            Q_EMIT Modified();
        });
        return box;
    };
    m_locked = add(tr("&Lock the taskbar"), 74);
    m_autoHide = add(tr("A&uto-hide the taskbar"), 95);
    m_onTop = add(tr("Keep the &taskbar on top of other windows"), 116);
    m_group = add(tr("&Group similar taskbar buttons"), 138);
    m_quickLaunch = add(tr("Show &Quick Launch"), 159);
    m_clock = add(tr("Show the cloc&k"), 250);
}

void XpTaskbarTab::Load(ConfigFile const& settings)
{
    auto const show = [&](QCheckBox* box, char const* key, bool usual) { box->setChecked(settings.GetBool("Taskbar", key).value_or(usual)); };
    show(m_locked, "Locked", true);
    show(m_autoHide, "AutoHide", false);
    show(m_onTop, "AlwaysOnTop", true);
    show(m_group, "Group", true);
    show(m_quickLaunch, "ShowQuickLaunch", false);
    show(m_clock, "ShowClock", true);
    ShowPreview();
}

void XpTaskbarTab::Save(ConfigFile& settings)
{
    for (auto const& [key, box] : { std::pair { "Locked", m_locked }, { "AutoHide", m_autoHide }, { "AlwaysOnTop", m_onTop }, { "Group", m_group }, { "ShowQuickLaunch", m_quickLaunch }, { "ShowClock", m_clock } })
        settings.Set("Taskbar", key, box->isChecked() ? "true" : "false");
}

// explorer.exe has a picture for all that these can be.
void XpTaskbarTab::ShowPreview()
{
    int const number = (m_quickLaunch->isChecked() ? 0 : 4) + (m_group->isChecked() ? 0 : 2) + (m_locked->isChecked() ? 0 : 1);
    m_bar->setPixmap(ImportedBitmap(m_autoHide->isChecked() ? "TaskbarHidden" : ("TaskbarLook" + std::to_string(number)).c_str()));
    m_tray->setPixmap(ImportedBitmap(m_clock->isChecked() ? "TaskbarTrayClock" : "TaskbarTray"));
}

XpStartTab::XpStartTab()
{
    m_picture = new QLabel(this);
    m_picture->setGeometry(15, 13, 300, 180);
    auto const add = [&](QString const& text, QString const& description, int y) {
        auto* choice = new QRadioButton(text, this);
        choice->setGeometry(15, y, 260, 17);
        auto* label = new QLabel(description, this);
        label->setWordWrap(true);
        label->setAlignment(Qt::AlignLeft | Qt::AlignTop);
        label->setGeometry(34, y + 18, 250, 30);
        connect(choice, &QRadioButton::clicked, this, [this] {
            ShowPreview();
            Q_EMIT Modified();
        });
        return choice;
    };
    m_new = add(tr("&Start menu"), tr("Select this menu style for easy access to the Internet, e-mail, and your favorite programs."), 219);
    m_classic = add(tr("Classic Start &menu"), tr("Select this option to use the menu style from earlier versions of Windows."), 284);
}

void XpStartTab::Load(ConfigFile const& settings)
{
    bool const isClassic = settings.GetBool("StartMenu", "Classic").value_or(false);
    (isClassic ? m_classic : m_new)->setChecked(true);
    ShowPreview();
}

void XpStartTab::Save(ConfigFile& settings) { settings.Set("StartMenu", "Classic", m_classic->isChecked() ? "true" : "false"); }

void XpStartTab::ShowPreview() { m_picture->setPixmap(ImportedBitmap(m_classic->isChecked() ? "StartMenuOld" : "StartMenuNew")); }

}
