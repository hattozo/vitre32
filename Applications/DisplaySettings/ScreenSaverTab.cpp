// SPDX-License-Identifier: BSD-2-Clause
#include "MonitorPicture.h"
#include "Tabs.h"

#include <LibVitreCapture/Grab.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreSavers/SaverSettings.h>
#include <LibVitreSavers/SaverWidget.h>
#include <LibVitreShell/Launcher.h>
#include <LibVitreShell/Welcome.h>
#include <LibVitreWayland/MainScreen.h>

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
#include <QScreen>
#include <QSpinBox>

#include <utility>

namespace Vitre {

ScreenSaverTab::ScreenSaverTab()
    : m_savers(new QComboBox)
    , m_lock(new QCheckBox(XdgPaths::IsSince("Vista") ? tr("On &resume, display logon screen") : XdgPaths::Edition() == "XP" ? Welcome::IsWanted() ? tr("On resume, dis&play Welcome screen") : tr("On resume, &password protect") : tr("&Password protected")))
    , m_minutes(new QSpinBox)
    , m_beforeSleep(new QCheckBox(tr("Also ask for the password &after standby")))
{
    bool const isXp = XdgPaths::Edition() == "XP";
    bool const isNew = XdgPaths::IsSince("Vista");
    auto* picture = m_picture = new MonitorPicture;
    picture->SetColor(Qt::black);
    if (isNew) {
        ArrangeNew();
        return;
    }
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(11, 8, 11, 8);
    layout->setSpacing(4);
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
    Connect();
}

// That of Windows Vista and 7: dialog 1015 of themeui.dll. Whether to ask for the password
// after standby is in Power Options.
void ScreenSaverTab::ArrangeNew()
{
    // In units of the dialog, which the window enlarges for Segoe UI
    auto const place = [this](QWidget* widget, int x, int y, int width, int height) {
        widget->setParent(this);
        widget->setGeometry(qRound(x * 1.5) + 2, qRound(y * 1.625), qRound(width * 1.5), qRound(height * 1.625));
    };
    m_picture->setParent(this);
    m_picture->move(111, 22);
    // The desktop as it is now, before this window opens
    {
        CaptureDisplay display;
        auto const* main = MainScreen::Instance().Get();
        if (auto const now = display.IsUsable() && main ? Grab(display, false, main->name(), false) : QImage(); !now.isNull())
            m_picture->SetSample(QPixmap::fromImage(now.scaled(m_picture->Glass().size() * devicePixelRatioF(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation)));
    }
    place(new QGroupBox(tr("&Screen saver")), 7, 113, 238, 48);
    m_savers->addItem(tr("(None)"), QString());
    for (auto const& saver : Saver::Kinds())
        m_savers->addItem(saver.name, saver.id);
    m_savers->setAccessibleName(tr("Screen saver"));
    place(m_savers, 13, 124, 115, 12);
    m_change = new QPushButton(tr("Se&ttings..."));
    m_try = new QPushButton(tr("Pre&view"));
    place(m_change, 132, 123, 50, 14);
    place(m_try, 186, 123, 50, 14);
    for (auto* button : { m_change, m_try })
        button->setAutoDefault(false);
    m_wait = new QLabel(tr("&Wait:"));
    m_wait->setBuddy(m_minutes);
    place(m_wait, 13, 144, 17, 9);
    m_minutes->setRange(1, 24 * 60);
    m_minutes->setAlignment(Qt::AlignRight);
    place(m_minutes, 32, 142, 33, 12);
    m_unit = new QLabel(tr("minutes"));
    place(m_unit, 69, 144, 28, 9);
    place(m_lock, 97, 144, 135, 9);
    m_beforeSleep->setParent(this);
    m_beforeSleep->hide();
    place(new QGroupBox(tr("Power management")), 7, 163, 238, 49);
    auto* text = new QLabel(tr("Conserve energy or maximize performance by adjusting display brightness and other power settings."));
    text->setWordWrap(true);
    text->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    place(text, 13, 175, 200, 17);
    auto* link = new QLabel(QStringLiteral("<a href=\"power\">%1</a>").arg(tr("Change power settings")));
    link->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    place(link, 13, 195, 200, 14);
    connect(link, &QLabel::linkActivated, this, [] { Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/FileManager"), QStringLiteral("control:/PowerOptions") }); });
    Connect();
}

void ScreenSaverTab::Connect()
{
    connect(m_lock, &QCheckBox::toggled, this, &ScreenSaverTab::ShowPreview);
    connect(m_savers, &QComboBox::currentIndexChanged, this, &ScreenSaverTab::ShowPreview);
    connect(m_change, &QPushButton::clicked, this, [this] {
        if (!ChangeSaverOptions(this, m_savers->currentData().toString(), m_savers->currentText(), m_options))
            return;
        ShowPreview();
        Q_EMIT Modified();
    });
    connect(m_try, &QPushButton::clicked, this, [this] {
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
    if (m_wait) {
        m_wait->setEnabled(m_minutes->isEnabled());
        m_unit->setEnabled(m_minutes->isEnabled());
    }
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
