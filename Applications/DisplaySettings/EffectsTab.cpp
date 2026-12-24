// SPDX-License-Identifier: BSD-2-Clause
#include "Tabs.h"

#include <QBoxLayout>
#include <QCheckBox>
#include <QComboBox>
#include <QFrame>
#include <QLabel>

namespace Vitre32 {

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
    Add(*animations, "FlashMenus", tr("Flash the chosen item in menus"));
    Add(*animations, "AnimateWindows", tr("Animate windows when minimizing and restoring"));
    auto* appearance = AddPictureGroup(*layout, tr("Appearance"), "preferences-desktop-theme");
    Add(*appearance, "TabAccents", tr("Show accents on tabs"));
    Add(*appearance, "SplitterKnurls", tr("Show knurls on splitters"));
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
    Add(*appearance, "MenuShadows", tr("Show menu shadow"));
    Add(*appearance, "WindowShadows", tr("Show window shadow"));
    Add(*appearance, "TooltipShadows", tr("Show tooltip shadow"));
    layout->addStretch(1);
}

void EffectsTab::Load(ConfigFile const& settings)
{
    bool const shadows = settings.GetBool("Appearance", "Shadows").value_or(true);
    for (auto const& [key, box] : m_switches)
        box->setChecked(settings.GetBool("Appearance", key).value_or(std::string_view(key).ends_with("Shadows") ? shadows : true));
    m_geometry->setCurrentIndex(std::max(0, m_geometry->findData(QString::fromStdString(settings.Get("Appearance", "ShowGeometry").value_or("")))));
}

void EffectsTab::Save(ConfigFile& settings)
{
    for (auto const& [key, box] : m_switches)
        settings.Set("Appearance", key, box->isChecked() ? "true" : "false");
    settings.Set("Appearance", "ShowGeometry", m_geometry->currentData().toString().toStdString());
}

}
