// SPDX-License-Identifier: BSD-2-Clause
#include "MonitorPicture.h"
#include "Tabs.h"

#include <LibVitreCore/XdgPaths.h>

#include <QBoxLayout>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QGroupBox>
#include <QLabel>
#include <QProcess>
#include <QPushButton>
#include <QSpinBox>

#include <span>

namespace Vitre {

// Those of Windows 2000. They are not there yet: the choice is only kept.
struct Saver {
    char const* id;
    char const* name;
};
static constexpr Saver s_savers[] = {
    { "", QT_TRANSLATE_NOOP("ScreenSavers", "(None)") },
    { "FlowerBox", QT_TRANSLATE_NOOP("ScreenSavers", "3D FlowerBox") },
    { "FlyingObjects", QT_TRANSLATE_NOOP("ScreenSavers", "3D Flying Objects") },
    { "Maze", QT_TRANSLATE_NOOP("ScreenSavers", "3D Maze") },
    { "Pipes", QT_TRANSLATE_NOOP("ScreenSavers", "3D Pipes") },
    { "Text", QT_TRANSLATE_NOOP("ScreenSavers", "3D Text") },
    { "Beziers", QT_TRANSLATE_NOOP("ScreenSavers", "Beziers") },
    { "Blank", QT_TRANSLATE_NOOP("ScreenSavers", "Blank Screen") },
    { "Logon", QT_TRANSLATE_NOOP("ScreenSavers", "Logon Screen Saver") },
    { "Marquee", QT_TRANSLATE_NOOP("ScreenSavers", "Marquee Display") },
    { "Mystify", QT_TRANSLATE_NOOP("ScreenSavers", "Mystify") },
    { "Starfield", QT_TRANSLATE_NOOP("ScreenSavers", "Starfield Simulation") },
}, s_saversOfXp[] = {
    { "", QT_TRANSLATE_NOOP("ScreenSavers", "(None)") },
    { "FlowerBox", QT_TRANSLATE_NOOP("ScreenSavers", "3D FlowerBox") },
    { "FlyingObjects", QT_TRANSLATE_NOOP("ScreenSavers", "3D Flying Objects") },
    { "Pipes", QT_TRANSLATE_NOOP("ScreenSavers", "3D Pipes") },
    { "Text", QT_TRANSLATE_NOOP("ScreenSavers", "3D Text") },
    { "Beziers", QT_TRANSLATE_NOOP("ScreenSavers", "Beziers") },
    { "Blank", QT_TRANSLATE_NOOP("ScreenSavers", "Blank") },
    { "Marquee", QT_TRANSLATE_NOOP("ScreenSavers", "Marquee") },
    { "Pictures", QT_TRANSLATE_NOOP("ScreenSavers", "My Pictures Slideshow") },
    { "Mystify", QT_TRANSLATE_NOOP("ScreenSavers", "Mystify") },
    { "Starfield", QT_TRANSLATE_NOOP("ScreenSavers", "Starfield") },
    { "Logon", QT_TRANSLATE_NOOP("ScreenSavers", "Windows XP") },
};

ScreenSaverTab::ScreenSaverTab()
    : m_savers(new QComboBox)
    , m_lock(new QCheckBox(XdgPaths::Edition() == "XP" ? tr("On resume, &password protect") : tr("&Password protected")))
    , m_minutes(new QSpinBox)
    , m_beforeSleep(new QCheckBox(tr("Also ask for the password &after standby")))
{
    bool const isXp = XdgPaths::Edition() == "XP";
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(11, 8, 11, 8);
    layout->setSpacing(4);
    auto* picture = new MonitorPicture;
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
    for (auto const& saver : isXp ? std::span(std::begin(s_saversOfXp), std::end(s_saversOfXp)) : std::span(std::begin(s_savers), std::end(s_savers)))
        m_savers->addItem(QCoreApplication::translate("ScreenSavers", saver.name), QString::fromLatin1(saver.id));
    m_savers->setAccessibleName(tr("Screen Saver"));
    m_savers->setMinimumWidth(160);
    auto* settings = button(tr("Se&ttings..."));
    auto* preview = button(tr("Pre&view"));
    // Until there is something to set or to see
    settings->setEnabled(false);
    preview->setEnabled(false);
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
    m_note = new QLabel;
    m_note->setEnabled(false);
    // The monitor of Windows XP and Vista needs the space.
    m_note->setVisible(picture->height() > 170 || !XdgPaths::IsSince("Vista"));
    column->addWidget(m_note);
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
    connect(m_lock, &QCheckBox::toggled, m_minutes, &QWidget::setEnabled);
    connect(m_savers, &QComboBox::currentIndexChanged, this, [this](int index) { m_note->setText(index > 0 ? tr("Screen savers will follow later. The screen is only locked.") : tr("Changes of the time take effect at the next login.")); });
    if (XdgPaths::IsSince("Vista"))
        connect(m_savers, &QComboBox::currentIndexChanged, picture, [picture](int index) { picture->ShowSample(index == 0); });
    connect(m_savers, &QComboBox::activated, this, &SettingsTab::Modified);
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
    m_savers->setCurrentIndex(-1); // to show the note
    m_savers->setCurrentIndex(std::max(0, m_savers->findData(QString::fromStdString(settings.Get("ScreenSaver", "Name").value_or("")))));
}

void ScreenSaverTab::Save(ConfigFile& settings)
{
    settings.Set("ScreenSaver", "Name", m_savers->currentData().toString().toStdString());
    settings.Set("ScreenLock", "Minutes", std::to_string(m_lock->isChecked() ? m_minutes->value() : 0));
    settings.Set("ScreenLock", "BeforeSleep", m_beforeSleep->isChecked() ? "true" : "false");
}

}
