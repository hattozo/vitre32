// SPDX-License-Identifier: BSD-2-Clause
#include "MixerWindow.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/Sound.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreShell/VolumeSlider.h>
#include <LibVitreTheme/Skin.h>

#include <QBoxLayout>
#include <QGroupBox>
#include <QIcon>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QPainter>
#include <QProcess>
#include <QSlider>
#include <QStyle>
#include <QToolButton>
#include <QToolTip>

namespace Vitre {

// A slider beside the wedge that shows which end is louder, which fills with
// green as far as the sound is loud.
class MixerSlider final : public QWidget {
public:
    MixerSlider()
        : m_slider(new QSlider(Qt::Vertical, this))
    {
        setFixedSize(60, 128);
        m_slider->setRange(0, 100);
        m_slider->setPageStep(10);
        int const width = style()->pixelMetric(QStyle::PM_SliderThickness, nullptr, m_slider);
        m_slider->setGeometry(20 - width / 2, 0, width, 128);
        setFocusProxy(m_slider);
    }
    QSlider& Slider() { return *m_slider; }
    void SetLevel(double level)
    {
        m_level = level;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        auto const& theme = ThemeWatcher::Instance().Current();
        QPolygonF const wedge({ { 38, 6 }, { 50, 6 }, { 38, 121 } });
        painter.setPen(Qt::NoPen);
        painter.setBrush(ToQColor(theme[ColorRole::ButtonLight]));
        painter.drawPolygon(wedge);
        if (m_level > 0) {
            painter.save();
            painter.setClipRect(QRectF(0, 121 - 115 * std::min(m_level, 1.0), width(), 128));
            painter.setBrush(QColor(0, 192, 0));
            painter.drawPolygon(wedge);
            painter.restore();
        }
        painter.setRenderHint(QPainter::Antialiasing, false);
        painter.setPen(ToQColor(theme[ColorRole::ButtonShadow]));
        painter.drawLine(38, 6, 50, 6);
        painter.drawLine(38, 6, 38, 121);
        painter.setPen(ToQColor(theme[ColorRole::ButtonHilight]));
        painter.drawLine(50, 6, 39, 121);
    }

private:
    QSlider* m_slider;
    double m_level { 0 };
};

// That of Windows Vista has a picture of its own on it.
class MuteButton final : public QAbstractButton {
public:
    MuteButton()
    {
        setCheckable(true);
        setFixedSize(28, 27);
        setFocusPolicy(Qt::StrongFocus);
        setAttribute(Qt::WA_Hover);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        DrawMuteButton(painter, rect(), isChecked(), underMouse(), isDown());
    }
};

static bool HasVistaLook()
{
    auto const* skin = ThemeWatcher::Instance().Current().GetSkin();
    return skin && skin->Has("trackbar.thumbright") && ThemeWatcher::Instance().Current().PaddedBorder() > 0;
}

// The first picture of the one that waves, which has the size that is needed
static QIcon FlagIcon()
{
    auto const file = XdgPaths::FindResource("Bitmaps/FlagStrip.png");
    QImage const strip = file ? QImage(QString::fromStdString(file->string())) : QImage();
    if (strip.isNull())
        return {};
    int const side = strip.width();
    return QIcon(QPixmap::fromImage(strip.copy(0, 0, side, side).scaled(32, 32, Qt::KeepAspectRatio, Qt::SmoothTransformation)));
}

MixerWindow::MixerWindow()
{
    setWindowTitle(tr("Volume Mixer"));
    setWindowIcon(QIcon::fromTheme(QStringLiteral("vitre32-mixer"), QIcon::fromTheme(QStringLiteral("audio-volume-high"))));
    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(11, 11, 11, 11);
    layout->setSpacing(7);
    layout->setSizeConstraint(QLayout::SetFixedSize);

    if (HasVistaLook()) {
        auto colors = palette();
        colors.setColor(QPalette::Window, colors.color(QPalette::Base));
        setPalette(colors);
    }

    m_isSeven = HasVistaLook() && XdgPaths::IsSince("7");
    if (m_isSeven)
        layout->setSpacing(2);
    auto* device = new QGroupBox(tr("&Device"));
    auto* deviceRow = new QHBoxLayout(device);
    m_device = AddColumn(*deviceRow, tr("Speakers"), QIcon::fromTheme(HasVistaLook() ? QStringLiteral("audio-speakers") : QStringLiteral("audio-card")));
    if (!m_isSeven)
        device->setFocusProxy(m_device.slider);
    layout->addWidget(device);
    connect(m_device.slider, &QAbstractSlider::valueChanged, &m_volume, &Volume::Set);
    DingAfterChanges(*m_device.slider);
    connect(m_device.mute, &QAbstractButton::clicked, this, [this] { m_volume.SetMuted(!m_volume.IsMuted()); });
    connect(&m_volume, &Volume::Changed, this, &MixerWindow::UpdateDevice);

    auto* programs = new QGroupBox(tr("Applications"));
    m_programs = new QHBoxLayout(programs);
    m_programs->setSpacing(4);
    if (m_isSeven) {
        deviceRow->setContentsMargins(0, 0, 0, 0);
        deviceRow->setAlignment(Qt::AlignLeft);
        m_programs->setContentsMargins(0, 0, 0, 0);
        m_programs->setSpacing(1);
        m_programs->setAlignment(Qt::AlignLeft);
        device->setFixedSize(112, 288);
        programs->setMinimumWidth(338);
        programs->setFixedHeight(288);
    }
    layout->addWidget(programs);
    m_applications = programs;
    auto const flag = m_isSeven ? QIcon::fromTheme(QStringLiteral("vitre32-system-sounds")) : HasVistaLook() ? FlagIcon() : QIcon();
    m_system = AddColumn(*m_programs, flag.isNull() || XdgPaths::IsSince("7") ? tr("System Sounds") : tr("Windows Sounds"), flag.isNull() ? QIcon::fromTheme(QStringLiteral("preferences-desktop-sound")) : flag);
    Show(m_system, Sound::VolumePercent(), Sound::VolumePercent() == 0);
    auto const set = [this](int percent) {
        auto settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
        settings.Set("Sounds", "Volume", std::to_string(percent));
        settings.Save(XdgPaths::SettingsFile());
        Show(m_system, percent, percent == 0);
    };
    connect(m_system.slider, &QAbstractSlider::valueChanged, this, set);
    // As Windows does, to hear how loud it is.
    DingAfterChanges(*m_system.slider);
    connect(m_system.mute, &QAbstractButton::clicked, this, [set] { set(Sound::VolumePercent() == 0 ? 100 : 0); });

    connect(&m_streams, &Streams::Changed, this, &MixerWindow::UpdateStreams);
    UpdateDevice();
    UpdateStreams();
    if (XdgPaths::IsSince("7"))
        NameDevice();
    m_device.slider->setFocus();
}

// The title of Windows 7 says which device it is.
void MixerWindow::NameDevice()
{
    auto* process = new QProcess(this);
    connect(process, &QProcess::finished, this, [this, process] {
        process->deleteLater();
        auto const answers = process->readAllStandardOutput().split('\036');
        auto const name = QJsonDocument::fromJson(answers.value(0)).object().value(QLatin1String("default_sink_name")).toString();
        auto const sinks = QJsonDocument::fromJson(answers.value(1)).array();
        for (auto const& sink : sinks) {
            auto const description = sink.toObject().value(QLatin1String("description")).toString().simplified();
            if (sink.toObject().value(QLatin1String("name")).toString() == name && !description.isEmpty())
                setWindowTitle(tr("Volume Mixer - Speakers (%1)").arg(description));
        }
    });
    process->start(QStringLiteral("sh"), { QStringLiteral("-c"), QStringLiteral("pactl -f json info; printf '\\036'; pactl -f json list sinks") });
}

MixerWindow::Column MixerWindow::AddColumn(QHBoxLayout& row, QString const& name, QIcon const& icon)
{
    Column column { new QWidget, new QLabel, new QLabel, nullptr, nullptr };
    QWidget* slider = nullptr;
    if (HasVistaLook()) {
        slider = column.slider = column.vista = new VolumeSlider;
        column.mute = new MuteButton;
    } else {
        slider = column.classic = new MixerSlider;
        column.slider = &column.classic->Slider();
        auto* button = new QToolButton;
        button->setAutoRaise(true);
        column.mute = button;
    }
    column.widget->setFixedWidth(m_isSeven ? 112 : 96);
    auto* layout = m_isSeven ? nullptr : new QVBoxLayout(column.widget);
    if (layout) {
        layout->setContentsMargins(0, 4, 0, 0);
        layout->setSpacing(4);
    }
    column.icon->setPixmap(icon.pixmap(32, 32));
    column.name->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
    column.name->setTextFormat(Qt::PlainText);
    column.name->setFixedSize(92, 2 * column.name->fontMetrics().lineSpacing());
    // Two lines, if the first has room for the first word
    auto const space = name.indexOf(QLatin1Char(' '));
    auto const metrics = column.name->fontMetrics();
    if (HasVistaLook() && space > 0 && metrics.horizontalAdvance(name) > 90)
        column.name->setText(metrics.elidedText(name.left(space), Qt::ElideRight, 90) + QLatin1Char('\n') + metrics.elidedText(name.mid(space + 1), Qt::ElideRight, 90));
    else
        column.name->setText(metrics.elidedText(name, Qt::ElideRight, 90));
    column.name->setToolTip(name);
    column.slider->setAccessibleName(tr("Volume of %1").arg(name));
    column.mute->setIconSize({ 16, 16 });
    if (column.classic)
        column.mute->setFixedSize(24, 23);
    column.mute->setAccessibleName(tr("Mute %1").arg(name));
    if (m_isSeven) {
        // As measured in the real one
        column.widget->setFixedHeight(270);
        for (auto* widget : { static_cast<QWidget*>(column.icon), static_cast<QWidget*>(column.name), slider, static_cast<QWidget*>(column.mute) })
            widget->setParent(column.widget);
        column.icon->setGeometry(35, 6, 32, 32);
        column.name->setGeometry(5, 44, 102, 34);
        column.name->setText(metrics.elidedText(name, Qt::ElideRight, 100));
        slider->move(38, 86);
        column.mute->move(37, 218);
    } else {
        for (auto* widget : { static_cast<QWidget*>(column.icon), static_cast<QWidget*>(column.name), slider, static_cast<QWidget*>(column.mute) })
            layout->addWidget(widget, 0, Qt::AlignHCenter);
    }
    row.addWidget(column.widget);
    return column;
}

void MixerWindow::Meter(Column& column, int stream)
{
    if (column.meter && column.metered == stream)
        return;
    delete column.meter;
    column.metered = stream;
    column.meter = new LevelMeter(stream, column.widget);
    if (column.vista)
        column.vista->SetMeter(column.meter);
    else
        connect(column.meter, &LevelMeter::Changed, column.classic, [slider = column.classic, meter = column.meter] { slider->SetLevel(meter->Level()); });
}

void MixerWindow::Show(Column const& column, int percent, bool muted)
{
    auto& slider = *column.slider;
    if (!slider.isSliderDown()) {
        QSignalBlocker const blocker(slider);
        slider.setValue(percent);
    }
    slider.setToolTip(QStringLiteral("%1%").arg(percent));
    if (column.vista) {
        column.vista->SetMuted(muted);
        column.mute->setChecked(muted);
    }
    column.mute->setIcon(QIcon::fromTheme(muted ? QStringLiteral("audio-volume-muted") : QStringLiteral("audio-volume-high")));
    column.mute->setToolTip(muted ? tr("Unmute") : tr("Mute"));
}

void MixerWindow::UpdateDevice()
{
    m_device.widget->setEnabled(m_volume.IsAvailable());
    Show(m_device, m_volume.Percent(), m_volume.IsMuted());
    if (m_volume.IsAvailable())
        Meter(m_device, -1);
    update(); // the line
}

void MixerWindow::UpdateStreams()
{
    auto const& streams = m_streams.List();
    m_columns.removeIf([&](auto const& entry) {
        if (std::any_of(streams.begin(), streams.end(), [&](auto const& stream) { return stream.key == entry.first; }))
            return false;
        entry.second.widget->hide();
        entry.second.widget->deleteLater();
        return true;
    });
    for (auto const& stream : streams) {
        auto found = std::find_if(m_columns.begin(), m_columns.end(), [&](auto const& entry) { return entry.first == stream.key; });
        if (found == m_columns.end()) {
            auto icon = QIcon::fromTheme(stream.icon, QIcon::fromTheme(stream.icon.toLower()));
            if (icon.isNull())
                icon = QIcon::fromTheme(QStringLiteral("audio-x-generic"));
            auto const column = AddColumn(*m_programs, stream.name, icon);
            connect(column.slider, &QAbstractSlider::valueChanged, this, [this, key = stream.key](int percent) { m_streams.SetVolume(key, percent); });
            connect(column.mute, &QAbstractButton::clicked, this, [this, key = stream.key] {
                for (auto const& other : m_streams.List()) {
                    if (other.key == key) {
                        m_streams.SetMuted(key, !other.muted);
                        break;
                    }
                }
                UpdateStreams();
            });
            m_columns.append({ stream.key, column });
            found = m_columns.end() - 1;
        }
        Show(found->second, stream.percent, stream.muted);
        Meter(found->second, stream.ids.first());
    }
}

void MixerWindow::paintEvent(QPaintEvent* event)
{
    QWidget::paintEvent(event);
    if (!m_device.vista)
        return;
    // A line goes from the volume of the device through all others, which can't
    // be louder than it.
    QPainter painter(this);
    int const y = m_device.vista->mapTo(this, QPoint(0, m_device.vista->HandleY())).y();
    int const left = m_device.vista->mapTo(this, QPoint(0, 0)).x();
    int end = m_applications->geometry().right() - 1;
    if (m_isSeven) {
        // Until the last one, and a line behind each
        auto const& last = m_columns.isEmpty() ? m_system : m_columns.last().second;
        end = last.widget->mapTo(this, QPoint(48, 0)).x();
        auto const behind = [&](Column const& column) { painter.fillRect(QRect(column.widget->mapTo(this, QPoint(column.widget->width(), 7)), QSize(1, 246)), QColor(213, 223, 229)); };
        behind(m_system);
        for (auto const& entry : m_columns)
            behind(entry.second);
    }
    painter.fillRect(left, y, end - left, 1, QColor(213, 223, 229));
}

}
