// SPDX-License-Identifier: BSD-2-Clause
#include "TrayFlyouts.h"

#include "Look.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreShell/Banner.h>
#include <LibVitreShell/Launcher.h>
#include <LibVitreShell/PowerSchemes.h>
#include <LibVitreShell/LevelMeter.h>
#include <LibVitreShell/Volume.h>
#include <LibVitreShell/VolumeSlider.h>
#include <LibVitreTheme/Skin.h>

#include <QCheckBox>
#include <QCoreApplication>
#include <QMouseEvent>
#include <QPainter>
#include <QRadioButton>
#include <QStyleOptionButton>
#include <QToolTip>

#include <algorithm>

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
// And in Windows 7
struct VolumePlaces {
    QSize size;
    QPoint icon;
    QPoint slider;
    QRect button;
    int linkArea;
};
static VolumePlaces PlacesOfVolume()
{
    if (XdgPaths::IsSince("7") && HasVistaLook())
        return { { 69, 290 }, { 18, 15 }, { 20, 68 }, { 21, 201, 26, 24 }, 43 };
    return { VolumeSize, VolumeIcon, VolumeSliderPlace, VolumeButton, VolumeLinkArea };
}

VolumeFlyout::VolumeFlyout(Volume& volume, QWidget* parent)
    : GlassPopup(parent, Qt::Popup, GlassKind::Window, 7)
    , m_volume(volume)
    , m_slider(new VolumeSlider(this))
    , m_mixer(new GlassLink(tr("Mi&xer"), this))
{
    SetContentSize(PlacesOfVolume().size);
    setMouseTracking(true);
    m_slider->setAccessibleName(tr("Volume"));
    m_mixer->SetColor(XdgPaths::IsSince("7") ? QColor(0, 102, 204) : QColor(51, 153, 255));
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
    auto const places = PlacesOfVolume();
    m_slider->move(content.topLeft() + places.slider);
    m_mixer->move(content.left() + (content.width() - m_mixer->width()) / 2, content.bottom() - (XdgPaths::IsSince("7") ? -1 : 1) - (places.linkArea + m_mixer->height()) / 2);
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

QRect VolumeFlyout::MuteButton() const { return PlacesOfVolume().button.translated(ContentArea().topLeft()); }
QRect VolumeFlyout::DeviceIcon() const { return QRect(PlacesOfVolume().icon, QSize(32, 32)).translated(ContentArea().topLeft()); }

void VolumeFlyout::PaintContent(QPainter& painter, QRect const& content)
{
    painter.fillRect(content, ContentColor());
    bool const isSeven = XdgPaths::IsSince("7") && HasVistaLook();
    if (isSeven)
        DrawLinkArea(painter, content, PlacesOfVolume().linkArea);
    else if (HasVistaLook())
        painter.fillRect(content.left(), content.bottom() - VolumeLinkArea - 1, content.width(), 1, QColor(160, 160, 160));
    if (!isSeven)
        painter.fillRect(content.left(), content.bottom() + 1 - VolumeLinkArea, content.width(), VolumeLinkArea, HasVistaLook() ? QColor(240, 240, 240) : ToQColor(ThemeWatcher::Instance().Current()[ColorRole::ButtonFace]));
    QIcon::fromTheme(QStringLiteral("audio-speakers"), QIcon::fromTheme(QStringLiteral("multimedia-volume-control"))).paint(&painter, DeviceIcon());
    auto const button = MuteButton();
    DrawMuteButton(painter, button, m_volume.IsMuted(), button.contains(mapFromGlobal(QCursor::pos())), m_isPressed);
}

void VolumeFlyout::mouseMoveEvent(QMouseEvent* event)
{
    update(MuteButton());
    // It opens the sound window only since Windows 7.
    bool const isOnDevice = XdgPaths::IsSince("7") && DeviceIcon().contains(event->position().toPoint());
    setCursor(isOnDevice ? Qt::PointingHandCursor : Qt::ArrowCursor);
    if (isOnDevice)
        QToolTip::showText(event->globalPosition().toPoint(), tr("Speakers"), this, DeviceIcon());
    if (MuteButton().contains(event->position().toPoint()))
        QToolTip::showText(event->globalPosition().toPoint(), m_volume.IsMuted() ? tr("Unmute") : tr("Mute"), this, MuteButton());
}

void VolumeFlyout::mousePressEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton && XdgPaths::IsSince("7") && DeviceIcon().contains(event->position().toPoint())) {
        close();
        RunOwn("SoundSettings", { QStringLiteral("playback") });
        return;
    }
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

// Measured in both versions, within the content
static constexpr int s_batteryWidth = 212;
static constexpr int s_batteryWidthOf7 = 261;
static constexpr int s_firstPlan = 77;
static constexpr int s_planStep = 22;

// What a battery that is worn out adds: some text, and whether to warn of it
static constexpr int s_wornSpace = 96;
static constexpr int s_silentSpace = 67; // with one line instead of three

// Its text has two lines, the first of them beside the box, which Qt can't.
class BatteryFlyout::Check final : public QCheckBox {
public:
    using QCheckBox::QCheckBox;

protected:
    bool hitButton(QPoint const& point) const override { return rect().contains(point); }
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        QStyleOptionButton option;
        initStyleOption(&option);
        option.rect = QRect(0, 1, 13, 13);
        style()->drawPrimitive(QStyle::PE_IndicatorCheckBox, &option, &painter, this);
        painter.setPen(palette().color(QPalette::WindowText));
        painter.drawText(rect().adjusted(17, 0, 0, 0), Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, accessibleName());
    }
};

BatteryFlyout::BatteryFlyout(QWidget* parent)
    : GlassPopup(parent, Qt::Popup, GlassKind::Window, 7)
{
    for (auto const& plan : PowerPlans) {
        auto* button = new QRadioButton(NameOf(plan), this);
        m_plans << button;
        connect(button, &QRadioButton::clicked, this, [&plan] {
            auto settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
            SetPowerPlan(settings, plan);
            settings.Save(XdgPaths::SettingsFile());
        });
    }
    m_warn = new Check(this);
    m_warn->setAccessibleName(tr("Warn me if my battery may need replacement"));
    m_warn->hide();
    connect(m_warn, &QAbstractButton::toggled, this, [this](bool isOn) {
        auto settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
        if (settings.GetBool("Power", "WarnOfWear").value_or(true) == isOn)
            return;
        settings.Set("Power", "WarnOfWear", isOn ? "true" : "false");
        settings.Save(XdgPaths::SettingsFile());
        update();
    });
    // Windows 7 has the brightness first, if there is a screen that can be changed.
    if (XdgPaths::IsSince("7")) {
        m_brightness = new Brightness(this);
        m_links << new GlassLink(tr("Adjust screen brightness"), this);
        m_links.first()->hide();
        connect(m_brightness, &Brightness::Changed, this, [this] { SetStatus(m_status); });
    }
    m_links << new GlassLink(tr("More power options"), this);
    for (auto* link : std::as_const(m_links)) {
        connect(link, &GlassLink::Clicked, this, [this] {
            close();
            RunOwn("FileManager", { QStringLiteral("control:/PowerOptions") });
        });
    }
}

int BatteryFlyout::LinkArea() const { return XdgPaths::IsSince("7") ? (m_hasBrightness ? 61 : 43) : 48; }

void BatteryFlyout::SetStatus(Battery::Status const& status)
{
    m_status = status;
    // As high as the plans need. That of 7 only has the two that it recommends, and
    // another one if it is in use.
    bool const isSeven = XdgPaths::IsSince("7");
    int const count = isSeven && CurrentPowerPlan(ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}), status.isInUse) < 2 ? 2 : int(m_plans.size());
    if (!isVisible()) {
        m_hasBrightness = m_brightness && m_brightness->IsAvailable();
        SetContentSize({ isSeven ? s_batteryWidthOf7 : s_batteryWidth, s_firstPlan + count * s_planStep + 11 + (!isSeven || !status.isWorn ? 0 : Battery::WarnsOfWear() ? s_wornSpace : s_silentSpace) + LinkArea() });
    }
    update();
}

QPixmap BatteryFlyout::LargePicture(Battery::Status const& status) { return Battery::LargePicture(status); }

void BatteryFlyout::showEvent(QShowEvent* event)
{
    int const current = CurrentPowerPlan(ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}), m_status.isInUse);
    bool const isSeven = XdgPaths::IsSince("7");
    int shown = 0;
    auto const content = ContentArea();
    for (int i = 0; i < m_plans.size(); ++i) {
        m_plans[i]->setVisible(!isSeven || i < 2 || i == current);
        m_plans[i]->setChecked(i == current);
        auto palette = m_plans[i]->palette();
        palette.setColor(QPalette::Window, ContentColor());
        palette.setColor(QPalette::WindowText, TextColor());
        m_plans[i]->setPalette(palette);
        if (!m_plans[i]->isHidden())
            m_plans[i]->setGeometry(content.left() + 20, content.top() + s_firstPlan + s_planStep * shown++, content.width() - 30, 20);
    }
    m_warn->setVisible(isSeven && m_status.isWorn);
    m_warn->setChecked(Battery::WarnsOfWear());
    m_warn->setPalette(m_plans.first()->palette());
    m_warn->setGeometry(content.left() + 17, content.bottom() + 1 - LinkArea() - 38, content.width() - 25, 34);
    auto const place = [&](GlassLink* link, int middle) { link->move(content.left() + (content.width() - link->width()) / 2, middle - link->height() / 2); };
    int const top = content.bottom() + 1 - LinkArea();
    bool const hasBoth = m_links.size() > 1 && m_hasBrightness;
    if (m_links.size() > 1)
        m_links.first()->setVisible(hasBoth);
    if (hasBoth) {
        place(m_links.first(), top + 21);
        place(m_links.last(), top + 39);
    } else {
        place(m_links.last(), top + LinkArea() / 2);
    }
    GlassPopup::showEvent(event);
}

void BatteryFlyout::PaintContent(QPainter& painter, QRect const& content)
{
    bool const hasLook = HasVistaLook();
    painter.fillRect(content, ContentColor());
    DrawLinkArea(painter, content, LinkArea());
    painter.drawPixmap(content.topLeft() + QPoint(XdgPaths::IsSince("7") ? 20 : 10, 10), LargePicture(m_status));
    painter.setPen(!hasLook ? TextColor() : XdgPaths::IsSince("7") ? QColor(Qt::black) : QColor(87, 87, 87));
    painter.drawText(content.adjusted(XdgPaths::IsSince("7") ? 61 : 50, 11, -8, 0), Qt::AlignTop | Qt::AlignLeft | Qt::TextWordWrap, Battery::Describe(m_status));
    int const margin = XdgPaths::IsSince("7") ? 0 : 11;
    painter.fillRect(content.left() + margin, content.top() + 52, content.width() - 2 * margin, 1, QColor(214, 214, 214));
    painter.setPen(hasLook ? QColor(87, 87, 87) : TextColor());
    painter.drawText(content.adjusted(18, 58, 0, 0), Qt::AlignTop | Qt::AlignLeft, tr("Select a power plan:"));
    if (m_status.isWorn && XdgPaths::IsSince("7")) {
        int const y = content.top() + s_firstPlan + s_planStep * int(std::ranges::count_if(m_plans, [](auto const* plan) { return !plan->isHidden(); })) + 13;
        QIcon::fromTheme(QStringLiteral("dialog-information")).paint(&painter, content.left() + 16, y + 1, 16, 16);
        painter.drawText(QRect(content.left() + 43, y, content.width() - 50, 50), Qt::AlignTop | Qt::AlignLeft | Qt::TextWordWrap,
            Battery::WarnsOfWear() ? tr("There is a problem with your battery, so your computer might shut down suddenly.") : tr("Battery health warnings are disabled."));
    }
}

TrayCard::TrayCard(QWidget& icon)
    : QWidget(&icon, Qt::ToolTip)
    , m_icon(icon)
{
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setWindowFlag(Qt::WindowTransparentForInput);
}

void TrayCard::SetContents(QPixmap const& picture, QString const& title, QString const& text, QString const& label, QString const& value)
{
    m_picture = picture;
    m_title = title;
    m_text = text;
    m_label = label;
    m_value = value;
    auto const& metrics = fontMetrics();
    int const beside = metrics.boundingRect(QRect(0, 0, 165, 200), Qt::TextWordWrap, text).width();
    int const width = std::max({ 50 + beside + 12, 12 + metrics.horizontalAdvance(title) + 12, 12 + metrics.horizontalAdvance(label + QLatin1Char(' ') + value) + 18 });
    resize(std::max(width, 210), title.isEmpty() ? 71 : 78);
    update();
}

void TrayCard::Open()
{
    auto const screen = m_icon.window()->screen()->geometry();
    move(BesideTaskbar(m_icon, m_icon.mapToGlobal(QPoint(m_icon.width() / 2 - width() / 2, 0)), size()));
    if (x() + width() > screen.right())
        move(screen.right() + 1 - width(), y());
    show();
}

void TrayCard::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    QLinearGradient back(0, 0, 0, height());
    back.setColorAt(0, Qt::white);
    back.setColorAt(1, QColor(228, 229, 240));
    painter.setBrush(back);
    painter.setPen(QColor(118, 118, 118));
    painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 2, 2);
    painter.setRenderHint(QPainter::Antialiasing, false);
    painter.setPen(QColor(87, 87, 87));
    int const top = m_title.isEmpty() ? 9 : 34;
    if (!m_title.isEmpty())
        painter.drawText(12, 8, width() - 20, 20, Qt::AlignLeft | Qt::AlignTop, m_title);
    painter.drawPixmap(10, top, m_picture);
    painter.drawText(QRect(m_title.isEmpty() ? 49 : 51, m_title.isEmpty() ? 9 : 33, width() - 56, 36), Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, m_text);
    if (m_label.isEmpty())
        return;
    painter.setPen(QColor(30, 30, 90));
    painter.drawText(12, 51, width() - 20, 18, Qt::AlignLeft | Qt::AlignTop, m_label);
    painter.setPen(QColor(72, 98, 163));
    painter.drawText(12 + fontMetrics().horizontalAdvance(m_label) + 7, 51, width() - 20, 18, Qt::AlignLeft | Qt::AlignTop, m_value);
}

NetworkFlyout::NetworkFlyout(QWidget* parent)
    : GlassPopup(parent, Qt::Popup, GlassKind::Window, 8)
    , m_connect(new GlassLink(tr("Connect to a network"), this))
    , m_center(new GlassLink(XdgPaths::IsSince("7") ? tr("Open Network and Sharing Center") : tr("Network and Sharing Center"), this))
{
    SetContentSize({ 228, 129 });
    connect(m_connect, &GlassLink::Clicked, this, [this] {
        close();
        Q_EMIT ViewNetworks();
    });
    connect(m_center, &GlassLink::Clicked, this, [this] {
        close();
        if (XdgPaths::IsSince("Vista"))
            RunOwn("FileManager", { QStringLiteral("control:/NetworkCenter") });
        else
            RunOwn("Applets", { QStringLiteral("network") });
    });
}

void NetworkFlyout::Show(Contents const& contents, QWidget& icon)
{
    m_contents = contents;
    // Long names need more space.
    int const text = std::max(fontMetrics().horizontalAdvance(contents.name), fontMetrics().horizontalAdvance(contents.access));
    bool const isSeven = XdgPaths::IsSince("7");
    SetContentSize({ std::clamp(text + 53 + 20, isSeven ? 250 : 228, 400), isSeven ? (contents.hasWireless ? 142 : 117) : 129 });
    ShowInCorner(icon);
}

void NetworkFlyout::showEvent(QShowEvent* event)
{
    auto const content = ContentArea();
    m_connect->setVisible(m_contents.hasWireless);
    int const height = m_center->height();
    if (XdgPaths::IsSince("7")) {
        // The first one belongs to what is above.
        m_connect->move(content.left() + 51, content.top() + 74);
        m_center->move(content.left() + (content.width() - m_center->width()) / 2, content.bottom() + 1 - (40 + m_center->height()) / 2);
        GlassPopup::showEvent(event);
        return;
    }
    int const top = content.bottom() + 1 - 48 + (48 - height * (m_contents.hasWireless ? 2 : 1)) / 2;
    m_connect->move(content.left() + (content.width() - m_connect->width()) / 2, top);
    m_center->move(content.left() + (content.width() - m_center->width()) / 2, m_contents.hasWireless ? top + height : top);
    GlassPopup::showEvent(event);
}

void NetworkFlyout::PaintContent(QPainter& painter, QRect const& content)
{
    painter.fillRect(content, ContentColor());
    bool const isSeven = XdgPaths::IsSince("7") && HasVistaLook();
    DrawLinkArea(painter, content, isSeven ? 40 : 48);
    painter.setPen(isSeven ? QColor(Qt::black) : HasVistaLook() ? QColor(87, 87, 87) : TextColor()); // "flyoutstyle.body"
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
