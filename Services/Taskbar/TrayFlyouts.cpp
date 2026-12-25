// SPDX-License-Identifier: BSD-2-Clause
#include "TrayFlyouts.h"

#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreShell/Launcher.h>
#include <LibVitreShell/Volume.h>
#include <LibVitreTheme/Skin.h>

#include <QCoreApplication>
#include <QMouseEvent>
#include <QPainter>
#include <QSlider>
#include <QToolTip>

namespace Vitre {

static void RunOwn(char const* program, QStringList arguments = {})
{
    arguments.prepend(QCoreApplication::applicationDirPath() + QLatin1Char('/') + QLatin1String(program));
    Launcher::Run(arguments);
}

VolumeFlyout::VolumeFlyout(Volume& volume, QWidget* parent)
    : GlassPopup(parent, Qt::Popup, GlassKind::Window, 8)
    , m_volume(volume)
    , m_slider(new QSlider(Qt::Vertical, this))
    , m_mixer(new GlassLink(tr("Mixer"), this))
{
    SetContentSize({ 64, 262 });
    setMouseTracking(true);
    m_slider->setRange(0, 100);
    m_slider->setSingleStep(2);
    m_slider->setPageStep(10);
    m_slider->setAccessibleName(tr("Volume"));
    connect(m_slider, &QSlider::valueChanged, &m_volume, [this](int value) {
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
    update();
}

void VolumeFlyout::showEvent(QShowEvent* event)
{
    auto const content = ContentArea();
    int const width = m_slider->sizeHint().width();
    m_slider->setGeometry(content.center().x() + 1 - width / 2, content.top() + 48, width, 130);
    m_mixer->move(content.left() + (content.width() - m_mixer->width()) / 2, content.bottom() + 1 - (36 + m_mixer->height()) / 2);
    Update();
    GlassPopup::showEvent(event);
    m_slider->setFocus();
}

QRect VolumeFlyout::MuteButton() const
{
    auto const content = ContentArea();
    return { content.center().x() - 13, content.bottom() - 36 - 34, 28, 26 };
}

void VolumeFlyout::PaintContent(QPainter& painter, QRect const& content)
{
    painter.fillRect(content, Qt::white);
    DrawLinkArea(painter, content, 36);
    QIcon::fromTheme(QStringLiteral("audio-speakers"), QIcon::fromTheme(QStringLiteral("multimedia-volume-control"))).paint(&painter, content.center().x() - 15, content.top() + 10, 32, 32);
    auto const button = MuteButton();
    if (button.contains(mapFromGlobal(QCursor::pos()))) {
        QtCanvas canvas(painter);
        if (auto const* skin = ThemeWatcher::Instance().Current().GetSkin())
            skin->Draw(canvas, FromQRect(button), "toolbar.button", 1);
    }
    QIcon::fromTheme(QLatin1String(IconFor(m_volume))).paint(&painter, button.x() + 6, button.y() + 5, 16, 16);
}

void VolumeFlyout::mouseMoveEvent(QMouseEvent* event)
{
    update(MuteButton());
    if (MuteButton().contains(event->position().toPoint()))
        QToolTip::showText(event->globalPosition().toPoint(), m_volume.IsMuted() ? tr("Unmute") : tr("Mute"), this, MuteButton());
}

void VolumeFlyout::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton && MuteButton().contains(event->position().toPoint()))
        m_volume.SetMuted(!m_volume.IsMuted());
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
    painter.fillRect(content, Qt::white);
    DrawLinkArea(painter, content, 48);
    painter.setPen(QColor(87, 87, 87)); // "flyoutstyle.body"
    painter.drawText(content.adjusted(13, 8, -8, 0), Qt::AlignTop | Qt::AlignLeft, m_contents.title);
    m_contents.icon.paint(&painter, content.left() + 10, content.top() + 34, 32, 32);
    QRect const text(content.left() + 53, content.top() + 33, content.width() - 61, 34);
    if (m_contents.access.isEmpty()) {
        painter.drawText(text, Qt::AlignTop | Qt::AlignLeft | Qt::TextWordWrap, m_contents.name);
        return;
    }
    painter.setPen(Qt::black);
    painter.drawText(text, Qt::AlignTop | Qt::AlignLeft, painter.fontMetrics().elidedText(m_contents.name, Qt::ElideRight, text.width()));
    painter.setPen(QColor(87, 87, 87));
    painter.drawText(text.adjusted(0, 15, 0, 0), Qt::AlignTop | Qt::AlignLeft, painter.fontMetrics().elidedText(m_contents.access, Qt::ElideRight, text.width()));
}

}
