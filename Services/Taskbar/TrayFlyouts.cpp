// SPDX-License-Identifier: BSD-2-Clause
#include "TrayFlyouts.h"

#include "Look.h"

#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreShell/Launcher.h>
#include <LibVitreShell/LevelMeter.h>
#include <LibVitreShell/Volume.h>
#include <LibVitreShell/VolumeSlider.h>
#include <LibVitreTheme/Skin.h>

#include <QCoreApplication>
#include <QMouseEvent>
#include <QPainter>
#include <QToolTip>

namespace Vitre {

static void RunOwn(char const* program, QStringList arguments = {})
{
    arguments.prepend(QCoreApplication::applicationDirPath() + QLatin1Char('/') + QLatin1String(program));
    Launcher::Run(arguments);
}

static QColor ContentColor() { return HasVistaLook() ? QColor(Qt::white) : ToQColor(ThemeWatcher::Instance().Current()[ColorRole::Window]); }
static QColor TextColor() { return ToQColor(ThemeWatcher::Instance().Current()[ColorRole::WindowText]); }

// Measured in Windows Vista, within the content
static constexpr QSize VolumeSize(74, 255);
static constexpr QPoint VolumeIcon(21, 13);
static constexpr QPoint VolumeSliderPlace(26, 62);
static constexpr QRect VolumeButton(25, 195, 26, 24);
static constexpr int VolumeLinkArea = 28;

VolumeFlyout::VolumeFlyout(Volume& volume, QWidget* parent)
    : GlassPopup(parent, Qt::Popup, GlassKind::Window, 7)
    , m_volume(volume)
    , m_slider(new VolumeSlider(this))
    , m_mixer(new GlassLink(tr("Mi&xer"), this))
{
    SetContentSize(VolumeSize);
    setMouseTracking(true);
    m_slider->setAccessibleName(tr("Volume"));
    m_mixer->SetColor(QColor(51, 153, 255));
    connect(m_slider, &VolumeSlider::valueChanged, &m_volume, [this](int value) {
        // Moving it makes the sound come back.
        if (m_volume.IsMuted())
            m_volume.SetMuted(false);
        m_volume.Set(value);
    });
    DingAfterChanges(*m_slider);
    connect(&m_volume, &Volume::Changed, this, &VolumeFlyout::Update);
    connect(m_mixer, &GlassLink::Clicked, this, [this] {
        close();
        RunOwn("VolumeMixer");
    });
}

VolumeFlyout::~VolumeFlyout() = default;

char const* VolumeFlyout::IconFor(Volume const& volume)
{
    int const percent = volume.Percent();
    return volume.IsMuted() ? "audio-volume-muted" : percent >= 66 ? "audio-volume-high" : percent >= 33 ? "audio-volume-medium" : "audio-volume-low";
}

void VolumeFlyout::Update()
{
    QSignalBlocker const blocker(m_slider);
    if (!m_slider->isSliderDown())
        m_slider->setValue(m_volume.Percent());
    m_slider->SetMuted(m_volume.IsMuted());
    update();
}

void VolumeFlyout::showEvent(QShowEvent* event)
{
    auto const content = ContentArea();
    m_slider->move(content.topLeft() + VolumeSliderPlace);
    m_mixer->move(content.left() + (content.width() - m_mixer->width()) / 2, content.bottom() - 1 - (VolumeLinkArea + m_mixer->height()) / 2);
    Update();
    m_meter = std::make_unique<LevelMeter>(-1);
    m_slider->SetMeter(m_meter.get());
    GlassPopup::showEvent(event);
    m_slider->setFocus();
}

void VolumeFlyout::hideEvent(QHideEvent* event)
{
    m_meter.reset();
    m_isPressed = false;
    GlassPopup::hideEvent(event);
}

QRect VolumeFlyout::MuteButton() const { return VolumeButton.translated(ContentArea().topLeft()); }

void VolumeFlyout::PaintContent(QPainter& painter, QRect const& content)
{
    painter.fillRect(content, ContentColor());
    if (HasVistaLook())
        painter.fillRect(content.left(), content.bottom() - VolumeLinkArea - 1, content.width(), 1, QColor(160, 160, 160));
    painter.fillRect(content.left(), content.bottom() + 1 - VolumeLinkArea, content.width(), VolumeLinkArea, HasVistaLook() ? QColor(240, 240, 240) : ToQColor(ThemeWatcher::Instance().Current()[ColorRole::ButtonFace]));
    QIcon::fromTheme(QStringLiteral("audio-speakers"), QIcon::fromTheme(QStringLiteral("multimedia-volume-control"))).paint(&painter, QRect(content.topLeft() + VolumeIcon, QSize(32, 32)));
    auto const button = MuteButton();
    DrawMuteButton(painter, button, m_volume.IsMuted(), button.contains(mapFromGlobal(QCursor::pos())), m_isPressed);
}

void VolumeFlyout::mouseMoveEvent(QMouseEvent* event)
{
    update(MuteButton());
    if (MuteButton().contains(event->position().toPoint()))
        QToolTip::showText(event->globalPosition().toPoint(), m_volume.IsMuted() ? tr("Unmute") : tr("Mute"), this, MuteButton());
}

void VolumeFlyout::mousePressEvent(QMouseEvent* event)
{
    m_isPressed = event->button() == Qt::LeftButton && MuteButton().contains(event->position().toPoint());
    update(MuteButton());
    GlassPopup::mousePressEvent(event);
}

void VolumeFlyout::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton || !std::exchange(m_isPressed, false))
        return;
    if (MuteButton().contains(event->position().toPoint()))
        m_volume.SetMuted(!m_volume.IsMuted());
    update(MuteButton());
}

void VolumeFlyout::wheelEvent(QWheelEvent* event) { QCoreApplication::sendEvent(m_slider, event); }

NetworkFlyout::NetworkFlyout(QWidget* parent)
    : GlassPopup(parent, Qt::Popup, GlassKind::Window, 8)
    , m_connect(new GlassLink(tr("Connect to a network"), this))
    , m_center(new GlassLink(tr("Network and Sharing Center"), this))
{
    SetContentSize({ 228, 129 });
    connect(m_connect, &GlassLink::Clicked, this, [this] {
        close();
        Q_EMIT ViewNetworks();
    });
    connect(m_center, &GlassLink::Clicked, this, [this] {
        close();
        RunOwn("Applets", { QStringLiteral("network") });
    });
}

void NetworkFlyout::Show(Contents const& contents, QWidget& icon)
{
    m_contents = contents;
    // Long names need more space.
    int const text = std::max(fontMetrics().horizontalAdvance(contents.name), fontMetrics().horizontalAdvance(contents.access));
    SetContentSize({ std::clamp(text + 53 + 20, 228, 400), 129 });
    ShowInCorner(icon);
}

void NetworkFlyout::showEvent(QShowEvent* event)
{
    auto const content = ContentArea();
    m_connect->setVisible(m_contents.hasWireless);
    int const height = m_center->height();
    int const top = content.bottom() + 1 - 48 + (48 - height * (m_contents.hasWireless ? 2 : 1)) / 2;
    m_connect->move(content.left() + (content.width() - m_connect->width()) / 2, top);
    m_center->move(content.left() + (content.width() - m_center->width()) / 2, m_contents.hasWireless ? top + height : top);
    GlassPopup::showEvent(event);
}

void NetworkFlyout::PaintContent(QPainter& painter, QRect const& content)
{
    painter.fillRect(content, ContentColor());
    DrawLinkArea(painter, content, 48);
    painter.setPen(HasVistaLook() ? QColor(87, 87, 87) : TextColor()); // "flyoutstyle.body"
    painter.drawText(content.adjusted(13, 8, -8, 0), Qt::AlignTop | Qt::AlignLeft, m_contents.title);
    m_contents.icon.paint(&painter, content.left() + 10, content.top() + 34, 32, 32);
    QRect const text(content.left() + 53, content.top() + 33, content.width() - 61, 34);
    if (m_contents.access.isEmpty()) {
        painter.drawText(text, Qt::AlignTop | Qt::AlignLeft | Qt::TextWordWrap, m_contents.name);
        return;
    }
    painter.setPen(HasVistaLook() ? QColor(Qt::black) : TextColor());
    painter.drawText(text, Qt::AlignTop | Qt::AlignLeft, painter.fontMetrics().elidedText(m_contents.name, Qt::ElideRight, text.width()));
    painter.setPen(HasVistaLook() ? QColor(87, 87, 87) : TextColor());
    painter.drawText(text.adjusted(0, 15, 0, 0), Qt::AlignTop | Qt::AlignLeft, painter.fontMetrics().elidedText(m_contents.access, Qt::ElideRight, text.width()));
}

}
