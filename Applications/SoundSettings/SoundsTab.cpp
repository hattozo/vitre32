// SPDX-License-Identifier: BSD-2-Clause
#include "SoundsTab.h"

#include "TightText.h"

#include <LibVitreCore/Sound.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/Banner.h>
#include <LibVitreShell/StartSound.h>

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QGroupBox>
#include <QInputDialog>
#include <QLabel>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QSlider>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>

namespace Vitre {

// The name of a scheme, which is only shown in the language of the user
static constexpr int s_nameRole = Qt::UserRole + 7;

static constexpr struct {
    char const* id;
    char const* name;
    char const* since { nullptr }; // a version, or all of them
} s_events[] = {
    { "SystemAsterisk", QT_TRANSLATE_NOOP("Vitre::SoundsTab", "Asterisk") },
    { "ChangeTheme", QT_TRANSLATE_NOOP("Vitre::SoundsTab", "Change Theme"), "7" },
    { "Close", QT_TRANSLATE_NOOP("Vitre::SoundsTab", "Close program") },
    { "CriticalBatteryAlarm", QT_TRANSLATE_NOOP("Vitre::SoundsTab", "Critical Battery Alarm"), "XP" },
    { "SystemHand", QT_TRANSLATE_NOOP("Vitre::SoundsTab", "Critical Stop") },
    { "SystemDefault", QT_TRANSLATE_NOOP("Vitre::SoundsTab", "Default Beep") },
    { "DeviceConnect", QT_TRANSLATE_NOOP("Vitre::SoundsTab", "Device Connect"), "XP" },
    { "DeviceDisconnect", QT_TRANSLATE_NOOP("Vitre::SoundsTab", "Device Disconnect"), "XP" },
    { "DeviceFail", QT_TRANSLATE_NOOP("Vitre::SoundsTab", "Device Failed to Connect"), "XP" },
    { "SystemExclamation", QT_TRANSLATE_NOOP("Vitre::SoundsTab", "Exclamation") },
    { "SystemExit", QT_TRANSLATE_NOOP("Vitre::SoundsTab", "Exit Windows") },
    { "LowBatteryAlarm", QT_TRANSLATE_NOOP("Vitre::SoundsTab", "Low Battery Alarm"), "XP" },
    { "Maximize", QT_TRANSLATE_NOOP("Vitre::SoundsTab", "Maximize") },
    { "MenuCommand", QT_TRANSLATE_NOOP("Vitre::SoundsTab", "Menu command"), "XP" },
    { "MenuPopup", QT_TRANSLATE_NOOP("Vitre::SoundsTab", "Menu popup") },
    { "Minimize", QT_TRANSLATE_NOOP("Vitre::SoundsTab", "Minimize") },
    { "Open", QT_TRANSLATE_NOOP("Vitre::SoundsTab", "Open program") },
    { "SystemQuestion", QT_TRANSLATE_NOOP("Vitre::SoundsTab", "Question") },
    { "RestoreDown", QT_TRANSLATE_NOOP("Vitre::SoundsTab", "Restore Down") },
    { "RestoreUp", QT_TRANSLATE_NOOP("Vitre::SoundsTab", "Restore Up") },
    { "SystemStart", QT_TRANSLATE_NOOP("Vitre::SoundsTab", "Start Windows") },
    { "EmptyRecycleBin", QT_TRANSLATE_NOOP("Vitre::SoundsTab", "Empty Recycle Bin") },
    { "Navigating", QT_TRANSLATE_NOOP("Vitre::SoundsTab", "Start Navigation") },
    { "SystemNotification", QT_TRANSLATE_NOOP("Vitre::SoundsTab", "System Notification"), "XP" },
    { "WindowsLogoff", QT_TRANSLATE_NOOP("Vitre::SoundsTab", "Windows Logoff"), "XP" },
    { "WindowsLogon", QT_TRANSLATE_NOOP("Vitre::SoundsTab", "Windows Logon"), "XP" },
    { "WindowsUAC", QT_TRANSLATE_NOOP("Vitre::SoundsTab", "Windows User Account Control"), "Vista" },
};

static std::filesystem::path OwnSchemes() { return XdgPaths::DataHome() / "Vitre32/SoundSchemes"; }
static std::filesystem::path OwnFile(QString const& scheme) { return OwnSchemes() / (scheme.toStdString() + ".ini"); }
static constexpr auto s_current = QLatin1String("Current Settings"); // changes without a name

SoundsTab::SoundsTab()
{
    // The measures are those of Windows 2000.
    auto* sounds = new QGroupBox(tr("Sound &Events"), this);
    sounds->setGeometry(13, 14, 320, 258);
    m_events = new QTreeWidget(this);
    m_events->setGeometry(22, 31, 299, 117);
    m_events->setHeaderHidden(true);
    m_events->setRootIsDecorated(false);
    m_events->setIconSize({ 16, 16 });
    m_events->setIndentation(18);
    m_events->setAccessibleName(tr("Sound events"));
    auto* windows = new QTreeWidgetItem(m_events, { tr("Windows") });
    windows->setIcon(0, QIcon::fromTheme(QStringLiteral("application-x-executable")));
    auto* explorer = new QTreeWidgetItem(m_events, { tr("Windows Explorer") });
    explorer->setIcon(0, QIcon::fromTheme(QStringLiteral("system-file-manager")));
    for (auto const& [id, name, since] : s_events) {
        if (since && !XdgPaths::IsSince(since))
            continue;
        auto* item = new QTreeWidgetItem(qstrcmp(id, "EmptyRecycleBin") == 0 || qstrcmp(id, "Navigating") == 0 ? explorer : windows, { tr(name) });
        item->setData(0, Qt::UserRole, QString::fromLatin1(id));
    }
    m_events->expandAll();
    m_events->setCurrentItem(windows);

    auto* fileLabel = m_fileLabel = new QLabel(tr("&Name:"), this);
    fileLabel->setGeometry(22, 152, 200, 15);
    m_file = new QComboBox(this);
    m_file->setGeometry(22, 170, 193, 22);
    fileLabel->setBuddy(m_file);
    m_play = new QToolButton(this);
    m_play->setGeometry(220, 170, 23, 23);
    m_play->setArrowType(Qt::RightArrow);
    m_play->setAccessibleName(tr("Play"));
    m_browse = new QPushButton(tr("&Browse..."), this);
    m_browse->setGeometry(247, 170, 75, 23);

    auto* schemeLabel = m_schemeLabel = new QLabel(tr("S&cheme:"), this);
    schemeLabel->setGeometry(22, 197, 200, 15);
    m_schemes = new QComboBox(this);
    m_schemes->setGeometry(22, 216, 299, 22);
    m_schemes->setAccessibleName(tr("Sound scheme"));
    schemeLabel->setBuddy(m_schemes);
    auto* saveAs = m_saveAs = new QPushButton(tr("&Save As..."), this);
    saveAs->setGeometry(166, 242, 75, 23);
    m_delete = new QPushButton(tr("&Delete"), this);
    m_delete->setGeometry(247, 242, 75, 23);

    auto* volume = new QGroupBox(tr("Sound &Volume"), this);
    volume->setGeometry(13, 278, 320, 72);
    auto* low = new QLabel(tr("Low"), this);
    low->setGeometry(22, 302, 28, 15);
    auto* high = new QLabel(tr("High"), this);
    high->setGeometry(304, 302, 26, 15);
    m_slider = new QSlider(Qt::Horizontal, this);
    m_slider->setGeometry(50, 294, 250, 30);
    m_slider->setRange(0, 100);
    m_slider->setPageStep(10);
    m_slider->setTickInterval(10);
    m_slider->setTickPosition(QSlider::TicksAbove);
    m_slider->setAccessibleName(tr("Volume"));
    m_inTaskbar = new QCheckBox(tr("Show volume control on the &taskbar"), this);
    m_inTaskbar->setGeometry(22, 327, 240, 17);
    auto* speaker = new QLabel(this);
    speaker->setPixmap(QIcon::fromTheme(QStringLiteral("audio-volume-high")).pixmap(16, 16));
    speaker->setGeometry(306, 326, 16, 16);
    if (XdgPaths::IsSince("Vista")) {
        m_classic = { sounds, volume, low, high, m_slider, m_inTaskbar, speaker };
        LayOutLikeVista();
    }

    connect(m_events, &QTreeWidget::currentItemChanged, this, &SoundsTab::ShowEvent);
    connect(m_file, &QComboBox::activated, this, [this](int index) { SetFile(m_file->itemData(index).toString()); });
    connect(m_play, &QToolButton::clicked, this, [this] {
        if (auto const file = Sound::Find(m_files.value(Event()).toStdString()))
            Sound::PlayFile(*file);
    });
    // Tried in the originals: XP and 2000 stay silent.
    if (XdgPaths::IsSince("Vista"))
        connect(m_events, &QTreeWidget::itemDoubleClicked, this, [this] { m_play->click(); });
    connect(m_browse, &QPushButton::clicked, this, [this] {
        auto const file = QFileDialog::getOpenFileName(this, tr("Browse for a Sound"), QDir::homePath(), tr("Sounds (*.wav *.flac *.ogg *.oga)"));
        if (!file.isEmpty())
            SetFile(file);
    });
    connect(m_schemes, &QComboBox::activated, this, [this] {
        ShowScheme(m_schemes->currentData(s_nameRole).toString());
        Q_EMIT Modified();
    });
    connect(saveAs, &QPushButton::clicked, this, &SoundsTab::SaveAs);
    connect(m_delete, &QPushButton::clicked, this, &SoundsTab::DeleteScheme);
    connect(m_slider, &QSlider::valueChanged, &m_volume, &Volume::Set);
    DingAfterChanges(*m_slider);
    auto const showVolume = [this] {
        QSignalBlocker const blocker(m_slider);
        m_slider->setValue(m_volume.Percent());
        m_slider->setEnabled(m_volume.IsAvailable());
    };
    connect(&m_volume, &Volume::Changed, this, showVolume);
    showVolume();
    connect(m_inTaskbar, &QCheckBox::clicked, this, &SettingsTab::Modified);
}

// The same with other places, those of the resource 112 in mmsys.cpl
void SoundsTab::LayOutLikeVista()
{
    for (auto* widget : std::as_const(m_classic))
        widget->hide();
    auto const text = [this](QString const& words, QRect const& place) {
        (new TightText(words, this))->setGeometry(place);
    };
    text(tr("A sound theme is a set of sounds applied to events in Windows and programs.  You can select an existing scheme or save one you have modified."), { 15, 11, 348, 42 });
    m_schemeLabel->setText(tr("Sound Sc&heme:"));
    m_schemeLabel->setGeometry(15, 56, 150, 16);
    m_schemes->setGeometry(15, 76, 188, 22);
    m_saveAs->setText(tr("Sa&ve As..."));
    m_saveAs->setGeometry(210, 75, 75, 23);
    m_delete->setGeometry(288, 75, 75, 23);
    text(tr("To change sounds, click a program event in the following list and then select a sound to apply.  You can save the changes as a new sound scheme."), { 15, 104, 348, 42 });
    auto* events = new QLabel(tr("Program &Events:"), this);
    events->setGeometry(15, 147, 200, 16);
    events->setBuddy(m_events);
    m_events->setGeometry(15, 167, 348, 97);
    m_startSound = new QCheckBox(tr("&Play Windows Startup sound"), this);
    m_startSound->setGeometry(15, 273, 340, 17);
    connect(m_startSound, &QCheckBox::clicked, this, &SettingsTab::Modified);
    m_fileLabel->setText(tr("&Sounds:"));
    m_fileLabel->setGeometry(15, 296, 150, 16);
    m_file->setGeometry(15, 315, 188, 22);
    m_play->hide();
    auto* test = new QPushButton(tr("&Test"), this);
    test->setGeometry(210, 315, 75, 23);
    QPixmap arrow(16, 16);
    arrow.fill(Qt::transparent);
    QPainter painter(&arrow);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(QColor(20, 110, 30), 1));
    painter.setBrush(QColor(50, 160, 60));
    painter.drawPolygon(QPolygonF({ { 4.5, 3 }, { 12.5, 8 }, { 4.5, 13 } }));
    painter.end();
    test->setIcon(QIcon(arrow));
    test->setEnabled(false);
    connect(test, &QPushButton::clicked, m_play, &QToolButton::click);
    m_test = test;
    m_browse->setGeometry(288, 315, 75, 23);
    setTabOrder(m_schemes, m_saveAs);
    setTabOrder(m_saveAs, m_delete);
    setTabOrder(m_delete, m_events);
    setTabOrder(m_events, m_startSound);
    setTabOrder(m_startSound, m_file);
    setTabOrder(m_file, test);
    setTabOrder(test, m_browse);
}

QString SoundsTab::Event() const
{
    auto const* item = m_events->currentItem();
    return item ? item->data(0, Qt::UserRole).toString() : QString();
}

void SoundsTab::ListSchemes()
{
    m_schemes->clear();
    for (auto const& name : Sound::Schemes()) {
        if (auto const text = QString::fromStdString(name); text != s_current) {
            m_schemes->addItem(tr(name.c_str()));
            m_schemes->setItemData(m_schemes->count() - 1, text, s_nameRole);
        }
    }
}

void SoundsTab::Load(ConfigFile const& settings)
{
    m_inTaskbar->setChecked(settings.GetBool("Taskbar", "ShowVolume").value_or(true));
    if (m_startSound)
        m_startSound->setChecked(settings.GetBool("Sounds", "StartSound").value_or(true));
    ListSchemes();
    ShowScheme(QString::fromStdString(settings.Get("Sounds", "Scheme").value_or(Sound::DefaultScheme)));
}

void SoundsTab::ShowScheme(QString const& name)
{
    m_schemes->setCurrentIndex(m_schemes->findData(name, s_nameRole));
    m_files.clear();
    auto const path = name.contains(QLatin1Char('/')) ? std::nullopt : XdgPaths::FindResource("SoundSchemes/" + name.toStdString() + ".ini");
    if (auto const scheme = path ? ConfigFile::Load(*path) : std::nullopt) {
        // Also those that the list doesn't have, or a saved scheme would lose them.
        for (auto const& event : scheme->Keys("Sounds"))
            m_files[QString::fromStdString(event)] = QString::fromStdString(scheme->Get("Sounds", event).value_or(""));
    }
    ShowEvent();
}

void SoundsTab::ShowEvent()
{
    auto speaker = QIcon::fromTheme(QStringLiteral("audio-volume-high"));
    // Windows Vista still has the small one of before for that.
    if (auto const strip = XdgPaths::IsSince("Vista") ? ImportedBitmap("SoundEvents") : QPixmap(); strip.width() == 80) {
        auto picture = strip.copy(32, 0, 16, 16).toImage().convertToFormat(QImage::Format_ARGB32);
        for (int y = 0; y < picture.height(); ++y) {
            for (int x = 0; x < picture.width(); ++x) {
                if (picture.pixel(x, y) == 0xffff00ff)
                    picture.setPixel(x, y, 0);
            }
        }
        speaker = QIcon(QPixmap::fromImage(picture));
    }
    QPixmap nothing(16, 16);
    nothing.fill(Qt::transparent);
    for (auto* item : m_events->findItems(QStringLiteral("*"), Qt::MatchWildcard | Qt::MatchRecursive)) {
        if (auto const event = item->data(0, Qt::UserRole).toString(); !event.isEmpty())
            item->setIcon(0, Sound::Find(m_files.value(event).toStdString()) ? speaker : QIcon(nothing));
    }
    m_delete->setEnabled(m_schemes->currentIndex() >= 0 && QFileInfo::exists(QString::fromStdString(OwnFile(m_schemes->currentData(s_nameRole).toString()).string())));

    bool const isEvent = !Event().isEmpty();
    m_file->clear();
    m_file->addItem(tr("(None)"), QString());
    for (auto const& resources : XdgPaths::ResourceDirs()) {
        for (auto const& file : QDir(QString::fromStdString((resources / "Sounds").string())).entryInfoList({ QStringLiteral("*.wav") }, QDir::Files)) {
            if (m_file->findData(file.fileName()) < 0)
                m_file->addItem(file.completeBaseName(), file.fileName());
        }
    }
    auto const file = m_files.value(Event());
    if (m_file->findData(file) < 0)
        m_file->addItem(QFileInfo(file).completeBaseName(), file);
    m_file->setCurrentIndex(m_file->findData(file));
    m_file->setEnabled(isEvent);
    m_browse->setEnabled(isEvent);
    m_play->setEnabled(isEvent && !file.isEmpty());
    if (m_test)
        m_test->setEnabled(m_play->isEnabled());
}

void SoundsTab::SetFile(QString const& file)
{
    m_files[Event()] = file;
    m_schemes->setCurrentIndex(-1);
    ShowEvent();
    Q_EMIT Modified();
}

bool SoundsTab::WriteScheme(QString const& name) const
{
    ConfigFile scheme;
    for (auto it = m_files.begin(); it != m_files.end(); ++it)
        scheme.Set("Sounds", it.key().toStdString(), it.value().toStdString());
    std::error_code ec;
    std::filesystem::create_directories(OwnSchemes(), ec);
    return scheme.Save(OwnFile(name));
}

void SoundsTab::SaveAs()
{
    auto const name = QInputDialog::getText(this, tr("Save Scheme As"), tr("Save this sound scheme as:")).trimmed();
    if (name.isEmpty())
        return;
    if (name.contains(QLatin1Char('/')) || name.startsWith(QLatin1Char('.')) || !WriteScheme(name)) {
        QMessageBox::warning(this, tr("Save Scheme As"), tr("The scheme could not be saved under this name."));
        return;
    }
    ListSchemes();
    ShowScheme(name);
    Q_EMIT Modified();
}

void SoundsTab::DeleteScheme()
{
    auto const name = m_schemes->currentData(s_nameRole).toString();
    if (QMessageBox::question(this, tr("Delete Scheme"), tr("Do you want to delete the scheme \"%1\"?").arg(name)) != QMessageBox::Yes)
        return;
    std::error_code ec;
    std::filesystem::remove(OwnFile(name), ec);
    ListSchemes();
    ShowScheme(QString::fromLatin1(Sound::DefaultScheme));
    Q_EMIT Modified();
}

void SoundsTab::Save(ConfigFile& settings)
{
    auto name = m_schemes->currentData(s_nameRole).toString();
    if (m_schemes->currentIndex() < 0) {
        name = s_current;
        if (!WriteScheme(name))
            QMessageBox::warning(this, tr("Sounds and Multimedia Properties"), tr("The sounds could not be saved."));
    }
    if (name == QLatin1String(Sound::DefaultScheme))
        settings.Remove("Sounds", "Scheme");
    else
        settings.Set("Sounds", "Scheme", name.toStdString());
    if (m_startSound) {
        if (m_startSound->isChecked())
            settings.Remove("Sounds", "StartSound");
        else
            settings.Set("Sounds", "StartSound", "false");
        // Later, as it reads the settings that are being saved
        QTimer::singleShot(500, qApp, &StartSound::Remember);
    }
    if (m_inTaskbar->isChecked())
        settings.Remove("Taskbar", "ShowVolume");
    else
        settings.Set("Taskbar", "ShowVolume", "false");
}

}
