// SPDX-License-Identifier: BSD-2-Clause
#include "Tabs.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/ThemeWatcher.h>

#include <QCoreApplication>
#include <QProcess>
#include <QPushButton>
#include <QBoxLayout>
#include <QCheckBox>
#include <QComboBox>
#include <QFrame>
#include <QLabel>

namespace Vitre {

QCheckBox* EffectsTab::Add(QLayout& layout, char const* key, QString const& text)
{
    auto* box = new QCheckBox(text);
    layout.addWidget(box);
    m_switches.append({ key, box });
    connect(box, &QCheckBox::clicked, this, &SettingsTab::Modified);
    return box;
}

EffectsTab::EffectsTab()
    : m_geometry(new QComboBox)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(8, 8, 8, 8);
    layout->setSpacing(8);
    auto* animations = AddPictureGroup(*layout, tr("Animations"), "preferences-desktop-effects");
    Add(*animations, "AnimateWindows", tr("Animate windows when minimizing and restoring"));
    auto* menus = new QHBoxLayout;
    m_menus = new QCheckBox(tr("Use transition effects for menus and tooltips:"));
    m_menuEffect = new QComboBox;
    m_menuEffect->setAccessibleName(tr("Transition effect"));
    m_menuEffect->addItem(tr("Fade effect"), QStringLiteral("Fade"));
    m_menuEffect->addItem(tr("Scroll effect"), QStringLiteral("Scroll"));
    menus->addWidget(m_menus, 1);
    animations->addLayout(menus);
    animations->addWidget(m_menuEffect);
    connect(m_menus, &QCheckBox::toggled, m_menuEffect, &QWidget::setEnabled);
    connect(m_menus, &QCheckBox::clicked, this, &SettingsTab::Modified);
    connect(m_menuEffect, &QComboBox::activated, this, &SettingsTab::Modified);
    auto* appearance = AddPictureGroup(*layout, tr("Appearance"), "preferences-desktop-theme");
    Add(*appearance, "Tooltips", tr("Show tooltips"));
    auto* row = new QHBoxLayout;
    row->addWidget(new QLabel(tr("Show window geometry:")), 1);
    m_geometry->setFixedWidth(130);
    m_geometry->addItem(tr("On move and resize"), QStringLiteral("OnMoveAndResize"));
    m_geometry->addItem(tr("On move only"), QStringLiteral("OnMoveOnly"));
    m_geometry->addItem(tr("On resize only"), QStringLiteral("OnResizeOnly"));
    m_geometry->addItem(tr("Never"), QStringLiteral("Never"));
    connect(m_geometry, &QComboBox::activated, this, &SettingsTab::Modified);
    row->addWidget(m_geometry);
    appearance->addLayout(row);
    auto* title = new QHBoxLayout;
    title->addWidget(new QLabel(tr("Shadows")));
    auto* line = new QFrame;
    line->setFrameStyle(int(QFrame::HLine) | int(QFrame::Sunken));
    title->addWidget(line, 1);
    appearance->addLayout(title);
    Add(*appearance, "CursorShadow", tr("Enable pointer shadow"));
    Add(*appearance, "IconLabelShadows", tr("Use drop shadows for icon labels on the desktop"));
    Add(*appearance, "MenuShadows", tr("Show menu shadow"));
    Add(*appearance, "WindowShadows", tr("Show window shadow"));
    Add(*appearance, "TooltipShadows", tr("Show tooltip shadow"));
    // Windows 2000 has them on this page.
    if (!XdgPaths::IsSince("XP")) {
        auto* icons = AddPictureGroup(*layout, tr("Desktop icons"), "my-computer");
        auto* change = new QPushButton(tr("&Change Icons..."));
        change->setFixedSize(100, 23);
        connect(change, &QPushButton::clicked, this, [] { QProcess::startDetached(QCoreApplication::applicationDirPath() + QStringLiteral("/Applets"), { QStringLiteral("desktop") }); });
        icons->addWidget(change, 0, Qt::AlignLeft);
    }
    layout->addStretch(1);
}

void EffectsTab::Load(ConfigFile const& settings)
{
    bool const isXp = XdgPaths::IsSince("XP"); // which have these
    bool const shadows = settings.GetBool("Appearance", "Shadows").value_or(false);
    for (auto const& [key, box] : m_switches)
        box->setChecked(settings.GetBool("Appearance", key).value_or(std::string_view(key).ends_with("Shadows") ? shadows || (isXp && (std::string_view(key) == "IconLabelShadows" || std::string_view(key) == "MenuShadows" || (std::string_view(key) == "TooltipShadows" && !XdgPaths::IsSince("Vista")))) : true));
    auto const effect = settings.Get("Appearance", "MenuEffect").value_or("Fade");
    // Glass always has a shadow.
    bool const isGlass = ThemeWatcher::Instance().Current().HasGlass();
    for (auto const& [key, box] : m_switches) {
        if (std::string_view(key) == "WindowShadows") {
            box->setEnabled(!isGlass);
            box->setChecked(box->isChecked() || isGlass);
        }
    }
    m_menus->setChecked(effect != "None");
    m_menuEffect->setEnabled(m_menus->isChecked());
    m_menuEffect->setCurrentIndex(effect == "Scroll" ? 1 : 0);
    m_geometry->setCurrentIndex(std::max(0, m_geometry->findData(QString::fromStdString(settings.Get("Appearance", "ShowGeometry").value_or("Never")))));
}

void EffectsTab::Save(ConfigFile& settings)
{
    for (auto const& [key, box] : m_switches) {
        if (box->isEnabled())
            settings.Set("Appearance", key, box->isChecked() ? "true" : "false");
    }
    settings.Set("Appearance", "MenuEffect", m_menus->isChecked() ? m_menuEffect->currentData().toString().toStdString() : "None");
    settings.Set("Appearance", "ShowGeometry", m_geometry->currentData().toString().toStdString());
}

}
