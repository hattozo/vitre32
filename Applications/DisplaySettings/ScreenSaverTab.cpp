// SPDX-License-Identifier: BSD-2-Clause
#include "MonitorPicture.h"
#include "Tabs.h"

#include <LibVitreCore/XdgPaths.h>

#include <QBoxLayout>
#include <QCheckBox>
#include <QCoreApplication>
#include <QGroupBox>
#include <QLabel>
#include <QProcess>
#include <QPushButton>
#include <QSpinBox>

namespace Vitre {

ScreenSaverTab::ScreenSaverTab()
    : m_lock(new QCheckBox(tr("&Lock the computer when it is not used")))
    , m_minutes(new QSpinBox)
    , m_beforeSleep(new QCheckBox(tr("Lock the computer &before it goes on standby")))
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(11, 15, 11, 11);
    auto* picture = new MonitorPicture;
    picture->SetColor(Qt::black);
    layout->addWidget(picture, 0, Qt::AlignHCenter);
    layout->addSpacing(20);
    auto* group = new QGroupBox(tr("Screen Saver"));
    auto* column = new QVBoxLayout(group);
    column->setSpacing(10);
    column->addWidget(m_lock);
    auto* row = new QHBoxLayout;
    row->addSpacing(18);
    auto* wait = new QLabel(tr("&Wait:"));
    wait->setBuddy(m_minutes);
    m_minutes->setRange(1, 24 * 60);
    m_minutes->setFixedWidth(55);
    row->addWidget(wait);
    row->addWidget(m_minutes);
    row->addWidget(new QLabel(tr("minutes")));
    row->addStretch(1);
    column->addLayout(row);
    column->addWidget(m_beforeSleep);
    auto* note = new QLabel(tr("Changes take effect at the next login."));
    note->setEnabled(false);
    column->addWidget(note);
    layout->addWidget(group);
    layout->addStretch(1);
    connect(m_lock, &QCheckBox::toggled, m_minutes, &QWidget::setEnabled);
    connect(m_lock, &QCheckBox::clicked, this, &SettingsTab::Modified);
    connect(m_beforeSleep, &QCheckBox::clicked, this, &SettingsTab::Modified);
    connect(m_minutes, &QSpinBox::valueChanged, this, &SettingsTab::Modified);
}

// The defaults are those of LockScreen.
void ScreenSaverTab::Load(ConfigFile const& settings)
{
    QSignalBlocker const blocker(this);
    int const minutes = settings.GetInt("ScreenLock", "Minutes").value_or(10);
    m_lock->setChecked(minutes > 0);
    m_minutes->setEnabled(minutes > 0);
    m_minutes->setValue(minutes > 0 ? minutes : 10);
    m_beforeSleep->setChecked(settings.GetBool("ScreenLock", "BeforeSleep").value_or(true));
}

void ScreenSaverTab::Save(ConfigFile& settings)
{
    settings.Set("ScreenLock", "Minutes", std::to_string(m_lock->isChecked() ? m_minutes->value() : 0));
    settings.Set("ScreenLock", "BeforeSleep", m_beforeSleep->isChecked() ? "true" : "false");
}

}
