// SPDX-License-Identifier: BSD-2-Clause
// Looks like SndVol32's small window in Windows 2000.
#include "VolumeApplet.h"

#include "Look.h"
#include "TrayFlyouts.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreShell/Launcher.h>
#include <LibVitreWayland/ShellClient.h>

#include <QCheckBox>
#include <QFrame>
#include <QIcon>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QSlider>
#include <QStyle>
#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QMenu>

namespace Vitre {

static constexpr int s_step = 5; // percent

namespace {

// The wedge that shows which end is louder.
class Wedge final : public QWidget {
public:
    explicit Wedge(QWidget* parent)
        : QWidget(parent)
    {
        setFixedSize(11, 66);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        auto const& theme = ThemeWatcher::Instance().Current();
        painter.setPen(ToQColor(theme[ColorRole::ButtonHilight]));
        painter.drawLine(0, 0, 9, 0);
        painter.drawLine(0, 0, 9, 65);
        painter.drawPoint(10, 65);
        painter.setPen(ToQColor(theme[ColorRole::ButtonShadow]));
        painter.drawLine(10, 0, 10, 64);
    }
};

}

VolumeApplet::VolumeApplet(QWidget* parent)
    : QWidget(parent)
    , m_popup(new QFrame(this, Qt::Popup))
    , m_slider(new QSlider(Qt::Vertical))
    , m_muteBox(new QCheckBox(tr("Mute")))
{
    setProperty(TrayIconProperty, true);
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    m_showPercent = settings.GetBool("Taskbar", "ShowVolumePercent").value_or(false);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);

    m_popup->setFrameStyle(int(QFrame::StyledPanel) | int(QFrame::Raised));
    m_popup->setFixedSize(81, 136);
    // Where the dialog in SndVol32.exe has them.
    auto* title = new QLabel(tr("Volume"), m_popup);
    title->setAlignment(Qt::AlignCenter);
    title->setGeometry(3, 10, 75, 13);
    (new Wedge(m_popup))->move(11, 34);
    m_slider->setParent(m_popup);
    m_muteBox->setParent(m_popup);
    m_muteBox->setGeometry(9, 116, 69, 15);
    SetPopupEffect(*m_popup, PopupEffect::None);
    m_slider->setRange(0, 100);
    m_slider->setSingleStep(s_step);
    m_slider->setPageStep(s_step);

    connect(m_muteBox, &QCheckBox::clicked, &m_volume, &Volume::SetMuted);
    connect(m_slider, &QSlider::valueChanged, &m_volume, &Volume::Set);
    DingAfterChanges(*m_slider);
    connect(&m_volume, &Volume::Changed, this, &VolumeApplet::Update);
    connect(&ThemeWatcher::Instance(), &ThemeWatcher::Changed, this, &VolumeApplet::Update);
    Update();
}

void VolumeApplet::Update()
{
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    setVisible(m_volume.IsAvailable() && settings.GetBool("Taskbar", "ShowVolume").value_or(true));
    if (!m_volume.IsAvailable())
        m_popup->hide();
    // Its thumb depends on the color scheme.
    int const width = style()->pixelMetric(QStyle::PM_SliderThickness, nullptr, m_slider);
    m_slider->setGeometry(39 - width / 2, 35, width, 65);
    // This is not the user moving it.
    m_slider->blockSignals(true);
    m_slider->setValue(m_volume.Percent());
    m_slider->blockSignals(false);
    m_slider->setEnabled(!m_volume.IsMuted());
    m_muteBox->setChecked(m_volume.IsMuted());
    if (XdgPaths::IsSince("7"))
        setToolTip(m_volume.IsMuted() ? tr("Speakers: Muted") : tr("Speakers: %1%").arg(m_volume.Percent()));
    else
        setToolTip(m_volume.IsMuted() ? tr("Volume: muted") : tr("Volume: %1%").arg(m_volume.Percent()));
    updateGeometry();
    update();
}

QSize VolumeApplet::sizeHint() const
{
    int const number = m_showPercent ? 4 + fontMetrics().horizontalAdvance(QStringLiteral("100%")) : 0;
    return HasSevenLook() ? TrayCell() + QSize(number, 0) : QSize(16 + number, 16);
}

void VolumeApplet::Step(int step)
{
    if (step == 0)
        m_volume.SetMuted(!m_volume.IsMuted());
    else if (step > 0 && m_volume.IsMuted())
        m_volume.SetMuted(false); // whoever makes it louder wants to hear something
    else
        m_volume.Set(m_volume.Percent() + step * s_step);
}

void VolumeApplet::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    int const percent = m_volume.Percent();
    int const number = m_showPercent ? width() - (HasSevenLook() ? 24 : 16) : 0;
    auto place = PaintTrayCell(painter, *this, IsPressed(*this), 16 + number);
    place.setWidth(16);
    QIcon::fromTheme(QLatin1String(VolumeFlyout::IconFor(m_volume))).paint(&painter, place);
    if (!m_showPercent)
        return;
    auto const& theme = ThemeWatcher::Instance().Current();
    painter.setPen(ToQColor(theme.GetSkin() ? theme.GetSkin()->ColorOf("traynotify::clock", "textcolor", theme[ColorRole::ButtonText]) : theme[ColorRole::ButtonText]));
    painter.drawText(QRect(place.x() + 18, 0, width() - place.x() - 18, height()), Qt::AlignVCenter | Qt::AlignLeft, m_volume.IsMuted() ? tr("mute") : QStringLiteral("%1%").arg(percent));
}

void VolumeApplet::mousePressEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton && XdgPaths::IsSince("Vista")) {
        if (!m_flyout)
            m_flyout = new VolumeFlyout(m_volume, this);
        m_flyout->ShowAbove(*this);
    } else if (event->button() == Qt::LeftButton) {
        m_popup->move(BesideTaskbar(*this, mapToGlobal(QPoint(-4, 0)), m_popup->size()));
        m_popup->show();
    }
}

static void RunOwn(QString const& program) { Launcher::Run({ QCoreApplication::applicationDirPath() + QLatin1Char('/') + program }); }

void VolumeApplet::mouseDoubleClickEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton || XdgPaths::IsSince("Vista"))
        return;
    m_popup->hide();
    RunOwn(QStringLiteral("VolumeMixer"));
}

void VolumeApplet::contextMenuEvent(QContextMenuEvent* event)
{
    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->setDefaultAction(menu->addAction(tr("&Open Volume Mixer"), this, [] { RunOwn(QStringLiteral("VolumeMixer")); }));
    if (XdgPaths::IsSince("Vista")) {
        menu->addSeparator();
        for (auto const& [text, page] : { std::pair { XdgPaths::IsSince("7") ? tr("&Playback devices") : tr("&Playback Devices"), "playback" }, { XdgPaths::IsSince("7") ? tr("&Recording devices") : tr("&Recording Devices"), "recording" }, { tr("&Sounds"), "sounds" } })
            menu->addAction(text, this, [page] { Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/SoundSettings"), QLatin1String(page) }); });
        menu->addSeparator();
    } else {
        menu->addAction(tr("&Adjust Audio Properties"), this, [] { RunOwn(QStringLiteral("SoundSettings")); });
    }
    auto* mute = menu->addAction(tr("&Mute"), this, [this] { Step(0); });
    mute->setCheckable(true);
    mute->setChecked(m_volume.IsMuted());
    menu->popup(XdgPaths::IsSince("7") ? BesideTaskbar(*this, event->globalPos(), menu->sizeHint(), true) : event->globalPos());
    event->accept();
}

void VolumeApplet::wheelEvent(QWheelEvent* event)
{
    event->accept();
    if (m_volume.IsMuted())
        return;
    // Touchpads send many small steps.
    m_wheel += event->angleDelta().y();
    int const steps = m_wheel / 120;
    m_wheel -= steps * 120;
    if (steps)
        m_volume.Set(m_volume.Percent() + steps * s_step);
}

}
