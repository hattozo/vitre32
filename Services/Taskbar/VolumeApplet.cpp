// SPDX-License-Identifier: BSD-2-Clause
// Layout and behavior follow SerenityOS's Userland/Applets/Audio.
#include "VolumeApplet.h"

#include <LibVitre32Core/ConfigFile.h>
#include <LibVitre32Core/XdgPaths.h>
#include <LibVitre32QtTheme/QtCanvas.h>
#include <LibVitre32QtTheme/ThemeWatcher.h>

#include <QCheckBox>
#include <QFrame>
#include <QIcon>
#include <QMouseEvent>
#include <QPainter>
#include <QSlider>
#include <QVBoxLayout>

namespace Vitre32 {

static constexpr int s_step = 5; // percent

static QIcon Emoji(char const* name)
{
    auto const path = XdgPaths::FindResource(std::string("Emoji/") + name);
    return path ? QIcon(QString::fromStdString(path->string())) : QIcon();
}

VolumeApplet::VolumeApplet(QWidget* parent)
    : QWidget(parent)
    , m_popup(new QFrame(this, Qt::Popup))
    , m_percentBox(new QCheckBox)
    , m_slider(new QSlider(Qt::Vertical))
    , m_muteBox(new QCheckBox)
{
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    m_showPercent = settings.GetBool("Taskbar", "ShowVolumePercent").value_or(false);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);

    m_popup->setFrameStyle(int(QFrame::StyledPanel) | int(QFrame::Raised));
    m_popup->setFixedSize(50, 125);
    auto* layout = new QVBoxLayout(m_popup);
    layout->setContentsMargins(6, 6, 6, 6);
    layout->setSpacing(4);
    for (auto* box : { m_percentBox, m_muteBox })
        box->setIconSize({ 7, 10 });
    m_percentBox->setIcon(Emoji("U+2139.png"));
    m_percentBox->setToolTip(tr("Show percent"));
    m_percentBox->setChecked(m_showPercent);
    m_muteBox->setIcon(Emoji("U+274C.png"));
    m_muteBox->setToolTip(tr("Mute"));
    m_slider->setRange(0, 100);
    m_slider->setSingleStep(s_step);
    m_slider->setPageStep(s_step);
    layout->addWidget(m_percentBox);
    layout->addWidget(m_slider, 1, Qt::AlignHCenter);
    layout->addWidget(m_muteBox);

    connect(m_percentBox, &QCheckBox::clicked, this, [this](bool show) {
        m_showPercent = show;
        auto config = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
        config.Set("Taskbar", "ShowVolumePercent", show ? "true" : "false");
        config.Save(XdgPaths::SettingsFile());
        Update();
    });
    connect(m_muteBox, &QCheckBox::clicked, &m_volume, &Volume::SetMuted);
    connect(m_slider, &QSlider::valueChanged, &m_volume, &Volume::Set);
    connect(&m_volume, &Volume::Changed, this, &VolumeApplet::Update);
    Update();
}

void VolumeApplet::Update()
{
    setVisible(m_volume.IsAvailable());
    if (!m_volume.IsAvailable())
        m_popup->hide();
    // This is not the user moving it.
    m_slider->blockSignals(true);
    m_slider->setValue(m_volume.Percent());
    m_slider->blockSignals(false);
    m_slider->setEnabled(!m_volume.IsMuted());
    m_muteBox->setChecked(m_volume.IsMuted());
    setToolTip(m_volume.IsMuted() ? tr("Volume: muted") : tr("Volume: %1%").arg(m_volume.Percent()));
    updateGeometry();
    update();
}

QSize VolumeApplet::sizeHint() const { return { m_showPercent ? 20 + fontMetrics().horizontalAdvance(QStringLiteral("100%")) : 16, 16 }; }

void VolumeApplet::Step(int step)
{
    if (step == 0)
        m_volume.SetMuted(!m_volume.IsMuted());
    else
        m_volume.Set(m_volume.Percent() + step * s_step);
}

void VolumeApplet::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    int const percent = m_volume.Percent();
    auto const* name = m_volume.IsMuted() ? "audio-volume-muted"
        : percent >= 66                   ? "audio-volume-high"
        : percent >= 33                   ? "audio-volume-medium"
                                          : "audio-volume-low";
    QIcon::fromTheme(QLatin1String(name)).paint(&painter, 0, (height() - 16) / 2, 16, 16);
    if (!m_showPercent)
        return;
    painter.setPen(ToQColor(ThemeWatcher::Instance().Current()[ColorRole::WindowText]));
    painter.drawText(rect().adjusted(18, 0, 0, 0), Qt::AlignVCenter | Qt::AlignLeft, m_volume.IsMuted() ? tr("mute") : QStringLiteral("%1%").arg(percent));
}

void VolumeApplet::mousePressEvent(QMouseEvent* event)
{
    if (event->button() == Qt::RightButton) {
        Step(0);
    } else if (event->button() == Qt::LeftButton) {
        auto const panel = window()->mapToGlobal(QPoint(0, 0));
        auto const icon = mapToGlobal(QPoint(0, 0));
        m_popup->move(icon.x() - (m_popup->width() - 16) / 2, panel.y() - m_popup->height());
        m_popup->show();
    }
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
