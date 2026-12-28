// SPDX-License-Identifier: BSD-2-Clause
#include "MonitorPicture.h"
#include "Tabs.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreSavers/SaverSettings.h>
#include <LibVitreSavers/SaverWidget.h>
#include <LibVitreShell/Welcome.h>

#include <QBoxLayout>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QGroupBox>
#include <QLabel>
#include <QDir>
#include <QProcess>
#include <QTemporaryDir>
#include <QPushButton>
#include <QSpinBox>

#include <utility>

namespace Vitre {

ScreenSaverTab::ScreenSaverTab()
    : m_savers(new QComboBox)
    , m_lock(new QCheckBox(XdgPaths::Edition() == "XP" ? Welcome::IsWanted() ? tr("On resume, dis&play Welcome screen") : tr("On resume, &password protect") : tr("&Password protected")))
    , m_minutes(new QSpinBox)
    , m_beforeSleep(new QCheckBox(tr("Also ask for the password &after standby")))
{
    bool const isXp = XdgPaths::Edition() == "XP";
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(11, 8, 11, 8);
    layout->setSpacing(4);
    auto* picture = m_picture = new MonitorPicture;
    picture->SetColor(Qt::black);
    layout->addWidget(picture, 0, Qt::AlignHCenter);
    layout->addSpacing(4);
    auto const button = [](QString const& text) {
        auto* made = new QPushButton(text);
        made->setFixedSize(75, 23);
        made->setAutoDefault(false);
        return made;
    };

    auto* group = new QGroupBox(isXp ? tr("Screen saver") : tr("Screen Saver"));
    auto* column = new QVBoxLayout(group);
    column->setContentsMargins(9, 4, 9, 6);
    column->setSpacing(6);
    auto* first = new QHBoxLayout;
    m_savers->addItem(tr("(None)"), QString());
    for (auto const& saver : Saver::Kinds())
        m_savers->addItem(saver.name, saver.id);
    m_savers->setAccessibleName(tr("Screen Saver"));
    m_savers->setMinimumWidth(160);
    auto* settings = button(tr("Se&ttings..."));
    auto* preview = button(tr("Pre&view"));
    m_change = settings;
    m_try = preview;
    first->addWidget(m_savers, 1);
    first->addWidget(settings);
    first->addWidget(preview);
    column->addLayout(first);
    auto* second = new QHBoxLayout;
    auto* wait = new QLabel(tr("&Wait:"));
    wait->setBuddy(m_minutes);
    m_minutes->setRange(1, 24 * 60);
    m_minutes->setFixedWidth(55);
    if (!isXp) {
        second->addWidget(m_lock);
        second->addStretch(1);
    }
    second->addWidget(wait);
    second->addWidget(m_minutes);
    second->addWidget(new QLabel(tr("minutes")));
    if (isXp) {
        second->addSpacing(4);
        second->addWidget(m_lock);
        second->addStretch(1);
    }
    column->addLayout(second);
    column->addWidget(m_beforeSleep);
    layout->addWidget(group);

    auto* energy = new QGroupBox(isXp ? tr("Monitor power") : tr("Energy saving features of monitor"));
    auto* row = new QHBoxLayout(energy);
    auto* text = new QLabel(isXp ? tr("To adjust monitor power settings and save energy, click Power.") : tr("To adjust the power settings for your monitor, click Power."));
    text->setWordWrap(true);
    auto* power = button(tr("P&ower..."));
    row->addWidget(text, 1);
    row->addWidget(power);
    layout->addWidget(energy);
    layout->addStretch(1);

    connect(power, &QPushButton::clicked, this, [] { QProcess::startDetached(QCoreApplication::applicationDirPath() + QStringLiteral("/Applets"), { QStringLiteral("power") }); });
    connect(m_lock, &QCheckBox::toggled, this, &ScreenSaverTab::ShowPreview);
    connect(m_savers, &QComboBox::currentIndexChanged, this, &ScreenSaverTab::ShowPreview);
    connect(settings, &QPushButton::clicked, this, [this] {
        if (!ChangeSaverOptions(this, m_savers->currentData().toString(), m_savers->currentText(), m_options))
            return;
        ShowPreview();
        Q_EMIT Modified();
    });
    connect(preview, &QPushButton::clicked, this, [this] {
        // With what was just set, which nobody has saved yet
        auto* directory = new QTemporaryDir;
        auto settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
        for (auto const& key : m_options.Keys("ScreenSaver"))
            settings.Set("ScreenSaver", key, m_options.Get("ScreenSaver", key).value_or(""));
        auto* process = new QProcess(this);
        connect(process, &QProcess::finished, this, [process, directory] {
            process->deleteLater();
            delete directory;
        });
        QDir(directory->path()).mkpath(QStringLiteral("Vitre32"));
        settings.Save((directory->path() + QStringLiteral("/Vitre32/Settings.ini")).toStdString());
        auto environment = QProcessEnvironment::systemEnvironment();
        environment.insert(QStringLiteral("XDG_CONFIG_HOME"), directory->path());
        process->setProcessEnvironment(environment);
        process->start(QCoreApplication::applicationDirPath() + QStringLiteral("/LockScreen"), { QStringLiteral("--show-saver"), m_savers->currentData().toString() });
    });
    connect(m_savers, &QComboBox::activated, this, &SettingsTab::Modified);
    connect(m_lock, &QCheckBox::clicked, this, &SettingsTab::Modified);
    connect(m_beforeSleep, &QCheckBox::clicked, this, &SettingsTab::Modified);
    connect(m_minutes, &QSpinBox::valueChanged, this, &SettingsTab::Modified);
}

// In the small monitor, and what can be done with it
void ScreenSaverTab::ShowPreview()
{
    auto const id = m_savers->currentData().toString();
    delete std::exchange(m_preview, nullptr);
    m_change->setEnabled(!id.isEmpty());
    m_try->setEnabled(!id.isEmpty());
    m_minutes->setEnabled(m_lock->isChecked() || !id.isEmpty());
    if (XdgPaths::IsSince("Vista"))
        m_picture->ShowSample(id.isEmpty());
    if (id.isEmpty())
        return;
    m_preview = new SaverWidget(id, m_options, SaverWidget::Use::Preview, m_picture);
    m_preview->setGeometry(m_picture->Glass());
    m_preview->show();
}

// The defaults are those of LockScreen.
void ScreenSaverTab::Load(ConfigFile const& settings)
{
    QSignalBlocker const blocker(this);
    m_options = {};
    for (auto const& key : settings.Keys("ScreenSaver"))
        m_options.Set("ScreenSaver", key, settings.Get("ScreenSaver", key).value_or(""));
    auto const name = QString::fromStdString(settings.Get("ScreenSaver", "Name").value_or(""));
    int const untilLocked = settings.GetInt("ScreenLock", "Minutes").value_or(10);
    int const until = name.isEmpty() ? untilLocked : settings.GetInt("ScreenSaver", "Minutes").value_or(untilLocked);
    m_lock->setChecked(untilLocked > 0);
    m_minutes->setValue(until > 0 ? until : 10);
    m_beforeSleep->setChecked(settings.GetBool("ScreenLock", "BeforeSleep").value_or(true));
    m_savers->setCurrentIndex(std::max(0, m_savers->findData(name)));
    ShowPreview();
}

void ScreenSaverTab::Save(ConfigFile& settings)
{
    for (auto const& key : m_options.Keys("ScreenSaver"))
        settings.Set("ScreenSaver", key, m_options.Get("ScreenSaver", key).value_or(""));
    settings.Set("ScreenSaver", "Name", m_savers->currentData().toString().toStdString());
    settings.Set("ScreenSaver", "Minutes", std::to_string(m_minutes->value()));
    settings.Set("ScreenLock", "Minutes", std::to_string(m_lock->isChecked() ? m_minutes->value() : 0));
    settings.Set("ScreenLock", "BeforeSleep", m_beforeSleep->isChecked() ? "true" : "false");
}

}
