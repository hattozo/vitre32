// SPDX-License-Identifier: BSD-2-Clause
#include "XpTabs.h"

#include <LibVitreCore/Sound.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/Launcher.h>

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QGroupBox>
#include <QHeaderView>
#include <QLabel>
#include <QPointer>
#include <QPushButton>
#include <QSlider>
#include <QTreeWidget>

namespace Vitre {

// All places are those of Windows XP.
static QLabel* Text(QWidget* parent, QString const& text, int x, int y, int width, int height = 15)
{
    auto* label = new QLabel(text, parent);
    label->setGeometry(x, y, width, height);
    if (height > 20) {
        label->setWordWrap(true);
        label->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    }
    return label;
}

static QPushButton* Button(QWidget* parent, QString const& text, int x, int y, int width)
{
    auto* button = new QPushButton(text, parent);
    button->setGeometry(x, y, width, 23);
    button->setAutoDefault(false);
    return button;
}

static void Icon(QWidget* parent, char const* name, int x, int y)
{
    Text(parent, {}, x, y, 32, 32)->setPixmap(QIcon::fromTheme(QLatin1String(name)).pixmap(32, 32));
}

// The gray of these pictures stands for nothing.
static QPixmap Speakers(int number)
{
    auto const file = XdgPaths::FindResource("Bitmaps/Speakers/" + std::to_string(number) + ".png");
    auto picture = file ? QPixmap(QString::fromStdString(file->string())) : QPixmap();
    if (!picture.isNull())
        picture.setMask(picture.createMaskFromColor(QColor(192, 192, 192)));
    return picture;
}

static QSlider* Slider(QWidget* parent, int x, int y, int width, QString const& name)
{
    auto* slider = new QSlider(Qt::Horizontal, parent);
    slider->setGeometry(x, y, width, 33);
    slider->setRange(0, 100);
    slider->setPageStep(10);
    slider->setTickPosition(QSlider::TicksBelow);
    slider->setTickInterval(10);
    slider->setAccessibleName(name);
    return slider;
}

VolumeTab::VolumeTab(AudioDevices& devices)
    : m_devices(devices)
{
    Icon(this, "preferences-desktop-sound", 22, 21);
    m_name = Text(this, {}, 70, 30, 260);
    auto* group = new QGroupBox(tr("Device volume"), this);
    group->setGeometry(15, 74, 320, 167);
    Icon(this, "preferences-desktop-sound", 41, 100);
    m_volume = Slider(this, 97, 99, 195, tr("Device volume"));
    Text(this, tr("Low"), 91, 134, 60);
    Text(this, tr("High"), 236, 134, 62)->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_mute = new QCheckBox(tr("&Mute"), this);
    m_mute->setGeometry(72, 157, 200, 17);
    m_icon = new QCheckBox(tr("Place volume &icon in the taskbar"), this);
    m_icon->setGeometry(72, 180, 240, 17);
    connect(Button(this, tr("Ad&vanced..."), 213, 213, 112), &QPushButton::clicked, this, [] { Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/VolumeMixer") }); });
    auto* speakers = new QGroupBox(tr("Speaker settings"), this);
    speakers->setGeometry(15, 253, 320, 98);
    Text(this, {}, 22, 274, 72, 72)->setPixmap(Speakers(4624));
    Text(this, tr("Use the settings below to change individual speaker volume and other settings."), 94, 274, 230, 30);
    m_speakerVolume = Button(this, tr("&Speaker Volume..."), 94, 321, 112);
    m_speakers = Button(this, tr("A&dvanced..."), 213, 321, 112);

    connect(m_volume, &QSlider::valueChanged, this, [this](int percent) {
        auto const* device = Device();
        if (!device || m_isUpdating)
            return;
        // The loudest one gets this, and the others keep how they compare to it.
        int const before = device->Percent();
        QList<int> percents;
        for (auto const& channel : device->channels)
            percents << (before > 0 ? qRound(double(channel.percent) * percent / before) : percent);
        m_devices.SetVolumes(*device, percents);
    });
    connect(m_volume, &QSlider::sliderReleased, this, [] { Sound::Play("SystemDefault"); });
    connect(m_mute, &QCheckBox::clicked, this, [this](bool is) {
        if (auto const* device = Device())
            m_devices.SetMuted(*device, is);
    });
    connect(m_icon, &QCheckBox::clicked, this, &VolumeTab::Modified);
    connect(m_speakerVolume, &QPushButton::clicked, this, &VolumeTab::ShowSpeakerVolume);
    connect(m_speakers, &QPushButton::clicked, this, &VolumeTab::ShowSpeakers);
    connect(&m_devices, &AudioDevices::Changed, this, &VolumeTab::Update);
    Update();
}

AudioDevice const* VolumeTab::Device() const
{
    for (auto const& device : m_devices.All()) {
        if (!device.isRecording && device.isDefault)
            return &device;
    }
    return nullptr;
}

void VolumeTab::Update()
{
    auto const* device = Device();
    m_isUpdating = true;
    m_name->setText(device ? m_name->fontMetrics().elidedText(device->controller.isEmpty() ? device->name : device->controller, Qt::ElideRight, m_name->width()) : tr("No Audio Device"));
    m_volume->setEnabled(device);
    m_mute->setEnabled(device);
    m_speakerVolume->setEnabled(device && device->channels.size() > 1);
    m_speakers->setEnabled(device);
    if (device && !m_volume->isSliderDown())
        m_volume->setValue(device->Percent());
    m_mute->setChecked(device && device->isMuted);
    m_isUpdating = false;
}

void VolumeTab::Load(ConfigFile const& settings)
{
    QSignalBlocker const blocker(this);
    m_icon->setChecked(settings.GetBool("Taskbar", "ShowVolume").value_or(true));
}

void VolumeTab::Save(ConfigFile& settings) { settings.Set("Taskbar", "ShowVolume", m_icon->isChecked() ? "true" : "false"); }

static QString NameOfChannel(QString const& id)
{
    static constexpr std::pair<char const*, char const*> names[] = {
        { "front-left", QT_TRANSLATE_NOOP("Vitre::VolumeTab", "Left") }, { "front-right", QT_TRANSLATE_NOOP("Vitre::VolumeTab", "Right") },
        { "front-center", QT_TRANSLATE_NOOP("Vitre::VolumeTab", "Center") }, { "lfe", QT_TRANSLATE_NOOP("Vitre::VolumeTab", "Subwoofer") },
        { "rear-left", QT_TRANSLATE_NOOP("Vitre::VolumeTab", "Left back") }, { "rear-right", QT_TRANSLATE_NOOP("Vitre::VolumeTab", "Right back") },
        { "side-left", QT_TRANSLATE_NOOP("Vitre::VolumeTab", "Left side") }, { "side-right", QT_TRANSLATE_NOOP("Vitre::VolumeTab", "Right side") },
    };
    for (auto const& [known, name] : names) {
        if (id == QLatin1String(known))
            return VolumeTab::tr(name);
    }
    return id;
}

// One slider for each speaker
void VolumeTab::ShowSpeakerVolume()
{
    auto const* device = Device();
    if (!device)
        return;
    int const count = int(device->channels.size());
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Speaker Volume"));
    dialog.setFixedSize(361, 88 + count * 40);
    QList<QSlider*> sliders;
    QList<int> before;
    auto* together = new QCheckBox(tr("&Move all slide indicators at the same time"), &dialog);
    bool isMoving = false;
    auto const id = device->id;
    auto const apply = [this, id, &sliders] {
        QList<int> percents;
        for (auto const* slider : std::as_const(sliders))
            percents << slider->value();
        if (auto const* now = m_devices.Find(id))
            m_devices.SetVolumes(*now, percents);
    };
    for (int i = 0; i < count; ++i) {
        auto const& channel = device->channels[i];
        int const y = 12 + i * 40;
        Text(&dialog, NameOfChannel(channel.id), 14, y + 4, 70);
        Text(&dialog, tr("Low"), 88, y + 4, 26);
        auto* slider = Slider(&dialog, 112, y, 200, NameOfChannel(channel.id));
        Text(&dialog, tr("High"), 318, y + 4, 34);
        slider->setValue(channel.percent);
        before << channel.percent;
        sliders << slider;
        connect(slider, &QSlider::valueChanged, &dialog, [&](int value) {
            if (isMoving)
                return;
            if (together->isChecked()) {
                isMoving = true;
                for (auto* other : std::as_const(sliders))
                    other->setValue(value);
                isMoving = false;
            }
            apply();
        });
    }
    together->setGeometry(14, 16 + count * 40, 330, 17);
    auto* ok = Button(&dialog, tr("OK"), 194, 54 + count * 40, 75);
    ok->setDefault(true);
    auto* cancel = Button(&dialog, tr("Cancel"), 275, 54 + count * 40, 75);
    connect(ok, &QPushButton::clicked, &dialog, &QDialog::accept);
    connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) {
        if (auto const* now = m_devices.Find(id))
            m_devices.SetVolumes(*now, before);
    }
}

// What the card can do, with the pictures for it
void VolumeTab::ShowSpeakers()
{
    auto const* device = Device();
    if (!device)
        return;
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Advanced Audio Properties"));
    dialog.setFixedSize(405, 418);
    auto* tabs = new QTabWidget(&dialog);
    tabs->setGeometry(6, 7, 393, 377);
    auto* page = new QWidget;
    tabs->addTab(page, tr("Speakers"));
    Icon(page, "preferences-desktop-sound", 13, 8);
    Text(page, tr("Select the speaker setup that is most like the setup you have on your computer."), 57, 13, 310, 30);
    auto* picture = Text(page, {}, 70, 90, 250, 150);
    auto* list = new QComboBox(page);
    Text(page, tr("S&peaker setup:"), 94, 288, 200)->setBuddy(list);
    list->setGeometry(94, 304, 209, 21);
    list->setAccessibleName(tr("Speaker setup"));
    if (device->setups.isEmpty())
        list->addItem(tr("Desktop stereo speakers"), device->profile);
    for (auto const& setup : device->setups)
        list->addItem(setup.text, setup.profile);
    int const now = std::max(0, list->findData(device->profile));
    list->setCurrentIndex(now);
    auto const show = [&] {
        auto const profile = list->currentData().toString();
        auto const text = list->currentText();
        picture->setPixmap(Speakers(profile.contains(QLatin1String("71")) ? 4628 : profile.contains(QLatin1String("51")) ? 4621 : profile.contains(QLatin1String("surround")) ? 4620 : text.contains(QLatin1String("head"), Qt::CaseInsensitive) ? 4612 : 4613));
    };
    show();
    connect(list, &QComboBox::currentIndexChanged, &dialog, show);
    auto* ok = Button(&dialog, tr("OK"), 244, 389, 75);
    ok->setDefault(true);
    auto* cancel = Button(&dialog, tr("Cancel"), 325, 389, 75);
    connect(ok, &QPushButton::clicked, &dialog, &QDialog::accept);
    connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
    auto const id = device->id;
    if (dialog.exec() != QDialog::Accepted || list->currentIndex() == now)
        return;
    if (auto const* still = m_devices.Find(id))
        m_devices.SetProfile(*still, list->currentData().toString());
}

AudioTab::AudioTab(AudioDevices& devices, Kind kind)
    : m_devices(devices)
{
    bool const isVoice = kind == Kind::Voice;
    if (isVoice)
        Text(this, tr("These settings control volume and advanced options for the selected voice playback or recording device."), 15, 14, 320, 30);
    int y = isVoice ? 52 : 12;
    AddGroup(isVoice ? tr("Voice playback") : tr("Sound playback"), "preferences-desktop-sound", y, false, true);
    AddGroup(isVoice ? tr("Voice recording") : tr("Sound recording"), "microphone", y + 104, true, !isVoice);
    if (!isVoice) {
        // Our own player of MIDI files has the sounds of the ISO.
        auto* group = new QGroupBox(tr("MIDI music playback"), this);
        group->setGeometry(15, y + 208, 320, 93);
        Icon(this, "midi-music", 23, y + 224);
        auto* label = Text(this, tr("De&fault device:"), 64, y + 223, 200);
        auto* list = new QComboBox(this);
        list->setGeometry(64, y + 239, 261, 21);
        list->addItem(tr("Microsoft GS Wavetable SW Synth"));
        list->setAccessibleName(tr("MIDI music playback"));
        label->setBuddy(list);
        connect(Button(this, tr("Volu&me..."), 112, y + 270, 103), &QPushButton::clicked, this, [] { Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/VolumeMixer") }); });
    }
    connect(&m_devices, &AudioDevices::Changed, this, &AudioTab::Update);
    Update();
}

void AudioTab::AddGroup(QString const& title, char const* icon, int y, bool isRecording, bool hasAdvanced)
{
    auto* group = new QGroupBox(title, this);
    group->setGeometry(15, y, 320, 93);
    Icon(this, icon, 23, y + 15);
    auto* label = Text(this, isRecording ? tr("D&efault device:") : tr("&Default device:"), 64, y + 15, 200);
    Choice choice { new QComboBox(this), Button(this, isRecording ? tr("V&olume...") : tr("&Volume..."), 112, y + 62, 103), Button(this, isRecording ? tr("Advan&ced...") : tr("Adva&nced..."), 221, y + 62, 103), isRecording };
    choice.list->setGeometry(64, y + 31, 261, 21);
    choice.list->setAccessibleName(title);
    label->setBuddy(choice.list);
    choice.advanced->setEnabled(hasAdvanced && !isRecording);
    m_choices << choice;
    connect(choice.list, &QComboBox::activated, this, &AudioTab::Modified);
    connect(choice.volume, &QPushButton::clicked, this, [] { Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/VolumeMixer") }); });
    connect(choice.advanced, &QPushButton::clicked, this, [this] {
        for (auto* tab : window()->findChildren<VolumeTab*>())
            tab->ShowSpeakers();
    });
}

void AudioTab::Update()
{
    for (auto const& choice : std::as_const(m_choices)) {
        choice.list->clear();
        for (auto const& device : m_devices.All()) {
            if (device.isRecording != choice.isRecording)
                continue;
            choice.list->addItem(device.controller.isEmpty() || device.name == device.controller ? device.name : tr("%1 (%2)").arg(device.name, device.controller), device.id);
            if (device.isDefault)
                choice.list->setCurrentIndex(choice.list->count() - 1);
        }
        bool const isAny = choice.list->count() > 0;
        if (!isAny)
            choice.list->addItem(choice.isRecording ? tr("No Recording Devices") : tr("No Playback Devices"));
        choice.list->setEnabled(isAny);
        choice.volume->setEnabled(isAny);
    }
}

void AudioTab::Save(ConfigFile&)
{
    for (auto const& choice : std::as_const(m_choices)) {
        if (auto const* device = m_devices.Find(choice.list->currentData().toString()); device && !device->isDefault)
            m_devices.SetDefault(*device);
    }
}

AudioHardwareTab::AudioHardwareTab(AudioDevices& devices)
    : m_devices(devices)
    , m_list(new QTreeWidget(this))
{
    Text(this, tr("&Devices:"), 9, 10, 200)->setBuddy(m_list);
    m_list->setGeometry(9, 26, 319, 128);
    m_list->setHeaderLabels({ tr("Name"), tr("Type") });
    m_list->setRootIsDecorated(false);
    m_list->setUniformRowHeights(true);
    m_list->setIconSize({ 16, 16 });
    m_list->setColumnWidth(0, 224);
    m_list->setAccessibleName(tr("Devices"));
    auto* group = new QGroupBox(tr("Device Properties"), this);
    group->setGeometry(9, 172, 319, 170);
    for (int i = 0; i < 3; ++i)
        m_details[i] = Text(this, {}, 19, 192 + i * 20, 300);
    connect(Button(this, tr("&Troubleshoot..."), 129, 310, 88), &QPushButton::clicked, this, [] { Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/Console"), QStringLiteral("events") }); });
    connect(Button(this, tr("&Properties"), 229, 310, 88), &QPushButton::clicked, this, [] { Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/DeviceManager") }); });
    connect(m_list, &QTreeWidget::itemSelectionChanged, this, &AudioHardwareTab::ShowDetails);
    connect(&m_devices, &AudioDevices::Changed, this, &AudioHardwareTab::Update);
    Update();
}

void AudioHardwareTab::Update()
{
    auto const chosen = m_list->currentItem() ? m_list->currentItem()->text(0) : QString();
    QSignalBlocker const quiet(m_list);
    m_list->clear();
    // Each card once
    QStringList cards;
    for (auto const& device : m_devices.All()) {
        auto const name = device.controller.isEmpty() ? device.name : device.controller;
        if (cards.contains(name))
            continue;
        cards << name;
        auto* item = new QTreeWidgetItem(m_list, { name, tr("Sound, video and game controllers") });
        item->setIcon(0, QIcon::fromTheme(QStringLiteral("preferences-desktop-sound")));
        item->setData(0, Qt::UserRole, device.id);
        if (name == chosen)
            m_list->setCurrentItem(item);
    }
    if (!m_list->currentItem())
        m_list->setCurrentItem(m_list->topLevelItem(0));
    ShowDetails();
}

void AudioHardwareTab::ShowDetails()
{
    auto const* item = m_list->currentItem();
    auto const* device = item ? m_devices.Find(item->data(0, Qt::UserRole).toString()) : nullptr;
    m_details[0]->setText(device ? tr("Manufacturer: %1").arg(device->maker.isEmpty() ? tr("Unknown") : device->maker) : QString());
    m_details[1]->setText(device ? tr("Location: %1").arg(device->card.isEmpty() ? tr("Unknown") : device->card) : QString());
    m_details[2]->setText(device ? tr("Device Status: This device is working properly.") : QString());
}

}
