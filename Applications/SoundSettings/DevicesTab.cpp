// SPDX-License-Identifier: BSD-2-Clause
#include "DevicesTab.h"

#include "TightText.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreShell/Launcher.h>
#include <LibVitreShell/LevelMeter.h>
#include <LibVitreShell/VolumeSlider.h>
#include <LibVitreTheme/Skin.h>
#include <LibVitreTheme/StylePainter.h>
#include <LibVitreWayland/ShellClient.h>

#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QGroupBox>
#include <QHash>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QStyledItemDelegate>

#include <algorithm>
#include <cmath>

namespace Vitre {

static QString Tr(char const* text) { return QCoreApplication::translate("Vitre::DevicesTab", text); }

// All places are those of the resources in mmsys.cpl, where a unit is 1.5 pixels wide
// and 1.625 high.
static QRect Units(int x, int y, int width, int height) { return QRect(QPoint(int(x * 1.5), int(y * 1.625)), QSize(int(width * 1.5), int(height * 1.625))); }

static QPushButton* Button(QWidget* parent, QString const& text, QRect const& place)
{
    auto* button = new QPushButton(text, parent);
    button->setGeometry(place);
    return button;
}

static QLabel* Text(QWidget* parent, QString const& text, QRect const& place)
{
    auto* label = new QLabel(text, parent);
    label->setGeometry(place);
    label->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    label->setWordWrap(true);
    return label;
}

static QIcon PlayIcon()
{
    QPixmap picture(16, 16);
    picture.fill(Qt::transparent);
    QPainter painter(&picture);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(QColor(20, 110, 30), 1));
    painter.setBrush(QColor(50, 160, 60));
    painter.drawPolygon(QPolygonF({ { 4.5, 3 }, { 12.5, 8 }, { 4.5, 13 } }));
    return QIcon(picture);
}

namespace {

constexpr int IdRole = Qt::UserRole;
constexpr int LevelRole = Qt::UserRole + 1;

class DeviceDelegate final : public QStyledItemDelegate {
public:
    DeviceDelegate(AudioDevices const& devices, QObject* parent)
        : QStyledItemDelegate(parent)
        , m_devices(devices)
    {
    }

    QSize sizeHint(QStyleOptionViewItem const&, QModelIndex const&) const override { return { 0, 52 }; }

    void paint(QPainter* painter, QStyleOptionViewItem const& option, QModelIndex const& index) const override
    {
        auto const* device = m_devices.Find(index.data(IdRole).toString());
        if (!device)
            return;
        auto const& theme = ThemeWatcher::Instance().Current();
        auto const* skin = theme.GetSkin();
        bool const isSelected = option.state & QStyle::State_Selected;
        bool const isHovered = option.state & QStyle::State_MouseOver;
        auto const area = option.rect.adjusted(0, 0, 0, -1);
        auto text = ToQColor(theme[ColorRole::WindowText]);
        auto gray = QColor(128, 128, 128);
        if (skin && (isSelected || isHovered)) {
            QtCanvas canvas(*painter);
            skin->Draw(canvas, FromQRect(area), isSelected && isHovered ? "explorer::listview.listitem(hotselected)" : isHovered ? "explorer::listview.listitem(hot)" : option.state & QStyle::State_Active ? "explorer::listview.listitem(selected)" : "explorer::listview.listitem(selectednotfocus)");
        } else if (!skin && isSelected) {
            painter->fillRect(area, ToQColor(theme[ColorRole::Hilight]));
            text = gray = ToQColor(theme[ColorRole::HilightText]);
        }
        QIcon::fromTheme(device->icon, QIcon::fromTheme(QStringLiteral("audio-card"))).paint(painter, QRect(area.x() + 2, area.y() + 1, 48, 48), Qt::AlignCenter, device->isPluggedIn ? QIcon::Normal : QIcon::Disabled);
        if (device->isDefault)
            PaintTick(*painter, { area.x() + 38, area.y() + 34 });
        auto const line = [&](int y, QString const& words, QColor const& color) {
            painter->setPen(color);
            QRect const place(area.x() + 63, area.y() + y, area.width() - 63 - 26, 13);
            painter->drawText(place, Qt::AlignLeft | Qt::AlignVCenter, painter->fontMetrics().elidedText(words, Qt::ElideRight, place.width()));
        };
        painter->setFont(option.font);
        line(6, device->name, device->isPluggedIn ? text : gray);
        line(19, device->controller, gray);
        line(32, !device->isPluggedIn ? Tr("Not plugged in") : !XdgPaths::IsSince("7") ? Tr("Working") : device->isDefault ? Tr("Default Device") : Tr("Ready"), gray);
        // How loud it is
        int const lit = int(std::lround(index.data(LevelRole).toDouble() * 10));
        for (int i = 0; i < 10; ++i)
            painter->fillRect(area.right() - 19, area.y() + 5 + i * 4, 14, 3, i >= 10 - lit ? QColor(60, 190, 60) : isSelected ? QColor(166, 209, 224) : QColor(193, 220, 226));
    }

private:
    static void PaintTick(QPainter& painter, QPoint at)
    {
        painter.save();
        painter.setRenderHint(QPainter::Antialiasing);
        painter.translate(at);
        painter.setPen(QPen(QColor(150, 150, 150), 1));
        painter.setBrush(Qt::white);
        painter.drawEllipse(QRectF(0.5, 0.5, 15, 15));
        painter.setPen(Qt::NoPen);
        QLinearGradient green(0, 2, 0, 14);
        green.setColorAt(0, QColor(110, 200, 90));
        green.setColorAt(1, QColor(20, 140, 20));
        painter.setBrush(green);
        painter.drawEllipse(QRectF(2, 2, 12, 12));
        painter.setPen(QPen(Qt::white, 2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.drawPolyline(QPolygonF({ { 5, 8 }, { 7.3, 10.6 }, { 11, 5.2 } }));
        painter.restore();
    }

    AudioDevices const& m_devices;
};

class DeviceList final : public QListWidget {
public:
    explicit DeviceList(QWidget* parent)
        : QListWidget(parent)
    {
        setViewportMargins(2, 3, 5, 0);
    }

protected:
    void paintEvent(QPaintEvent* event) override
    {
        QListWidget::paintEvent(event);
        if (count() == 0) {
            QPainter painter(viewport());
            painter.drawText(QRect(7, 7, viewport()->width() - 14, 20), Qt::AlignLeft | Qt::AlignTop, Tr("No audio devices are installed"));
        }
    }
};

// A horizontal slider with a wedge above its track
class WedgeSlider final : public QWidget {
public:
    std::function<void(int)> Moved;

    explicit WedgeSlider(QWidget* parent)
        : QWidget(parent)
    {
        setFocusPolicy(Qt::StrongFocus);
        setAttribute(Qt::WA_Hover);
    }
    void SetValue(int value)
    {
        m_value = std::clamp(value, 0, 100);
        update();
    }
    int Value() const { return m_value; }
    bool IsHeld() const { return m_isHeld; }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        int const left = 13;
        int const right = width() - 13;
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(214, 221, 229));
        painter.drawPolygon(QPolygonF({ { double(left), 11 }, { double(right), 2 }, { double(right), 11 } }));
        painter.setRenderHint(QPainter::Antialiasing, false);
        painter.fillRect(left, 13, right - left, 1, QColor(176, 176, 176));
        painter.fillRect(left, 14, right - left, 2, QColor(231, 234, 234));
        QRect const thumb(X() - 5, 3, 11, 18);
        QtCanvas canvas(painter);
        auto const& theme = ThemeWatcher::Instance().Current();
        if (auto const* skin = theme.GetSkin(); !skin || !skin->Draw(canvas, FromQRect(thumb), "trackbar.thumbtop", m_isHeld ? 2 : underMouse() ? 1 : hasFocus() ? 3 : 0))
            StylePainter::DrawButton(canvas, FromQRect(thumb), theme, ButtonStyle::Push, {});
        if (hasFocus()) {
            painter.setBrush(Qt::NoBrush);
            painter.setPen(QPen(Qt::black, 1, Qt::DotLine));
            painter.drawRect(rect().adjusted(0, 0, -1, -1));
        }
    }
    void mousePressEvent(QMouseEvent* event) override
    {
        m_isHeld = event->button() == Qt::LeftButton;
        mouseMoveEvent(event);
    }
    void mouseMoveEvent(QMouseEvent* event) override
    {
        if (m_isHeld)
            Choose(int(std::lround((event->position().x() - 18) * 100 / (width() - 36))));
    }
    void mouseReleaseEvent(QMouseEvent*) override
    {
        m_isHeld = false;
        update();
    }
    void wheelEvent(QWheelEvent* event) override { Choose(m_value + (event->angleDelta().y() > 0 ? 2 : -2)); }
    void keyPressEvent(QKeyEvent* event) override
    {
        switch (event->key()) {
        case Qt::Key_Left:
        case Qt::Key_Down:
            return Choose(m_value - 1);
        case Qt::Key_Right:
        case Qt::Key_Up:
            return Choose(m_value + 1);
        case Qt::Key_PageDown:
            return Choose(m_value - 10);
        case Qt::Key_PageUp:
            return Choose(m_value + 10);
        case Qt::Key_Home:
            return Choose(0);
        case Qt::Key_End:
            return Choose(100);
        default:
            QWidget::keyPressEvent(event);
        }
    }

private:
    int X() const { return 18 + (width() - 36) * m_value / 100; }
    void Choose(int value)
    {
        value = std::clamp(value, 0, 100);
        if (value == m_value)
            return;
        SetValue(value);
        if (Moved)
            Moved(value);
    }

    int m_value { 0 };
    bool m_isHeld { false };
};

class MuteButton final : public QAbstractButton {
public:
    explicit MuteButton(QWidget* parent)
        : QAbstractButton(parent)
    {
        setAttribute(Qt::WA_Hover);
        setCheckable(true);
        setAccessibleName(Tr("Mute"));
        setToolTip(Tr("Mute"));
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        DrawMuteButton(painter, rect(), isChecked(), underMouse(), isDown());
    }
};

QString ChannelName(QString const& id)
{
    static QHash<QString, char const*> const s_names {
        { "front-left", QT_TRANSLATE_NOOP("Vitre::DevicesTab", "L") }, { "front-right", QT_TRANSLATE_NOOP("Vitre::DevicesTab", "R") },
        { "front-center", QT_TRANSLATE_NOOP("Vitre::DevicesTab", "C") }, { "lfe", QT_TRANSLATE_NOOP("Vitre::DevicesTab", "Sub") },
        { "rear-left", QT_TRANSLATE_NOOP("Vitre::DevicesTab", "RL") }, { "rear-right", QT_TRANSLATE_NOOP("Vitre::DevicesTab", "RR") },
        { "side-left", QT_TRANSLATE_NOOP("Vitre::DevicesTab", "SL") }, { "side-right", QT_TRANSLATE_NOOP("Vitre::DevicesTab", "SR") },
    };
    auto const it = s_names.find(id);
    return it == s_names.end() ? id : Tr(*it);
}

// "Balance": a slider for each channel
void ShowBalance(QWidget* parent, AudioDevices& devices, QString const& id)
{
    auto const* device = devices.Find(id);
    if (!device)
        return;
    QDialog dialog(parent);
    dialog.setWindowTitle(Tr("Balance"));
    MarkAsDialog(dialog);
    int const count = int(device->channels.size());
    dialog.setFixedSize(300, 24 + count * 34 + 44);
    QList<WedgeSlider*> sliders;
    QList<QLabel*> numbers;
    for (int i = 0; i < count; ++i) {
        auto const& channel = device->channels[i];
        Text(&dialog, ChannelName(channel.id), { 14, 24 + i * 34, 30, 16 });
        auto* slider = new WedgeSlider(&dialog);
        slider->setGeometry(48, 18 + i * 34, 190, 26);
        slider->SetValue(channel.percent);
        sliders << slider;
        auto* number = Text(&dialog, QString::number(channel.percent), { 244, 24 + i * 34, 34, 16 });
        number->setAlignment(Qt::AlignRight | Qt::AlignTop);
        numbers << number;
    }
    for (int i = 0; i < count; ++i) {
        sliders[i]->Moved = [&, i](int value) {
            numbers[i]->setText(QString::number(value));
            QList<int> all;
            for (auto const* slider : std::as_const(sliders))
                all << slider->Value();
            if (auto const* now = devices.Find(id))
                devices.SetVolumes(*now, all);
        };
    }
    auto* ok = Button(&dialog, Tr("OK"), { 211, dialog.height() - 34, 75, 23 });
    ok->setDefault(true);
    QObject::connect(ok, &QPushButton::clicked, &dialog, &QDialog::accept);
    dialog.exec();
}

class GeneralPage final : public SettingsTab {
public:
    explicit GeneralPage(AudioDevice const& device)
    {
        auto* icon = new QLabel(this);
        icon->setGeometry(33, 16, 48, 48);
        icon->setPixmap(QIcon::fromTheme(device.icon).pixmap(48, 48));
        auto* name = new QLineEdit(device.name, this);
        name->setGeometry(Units(74, 10, 164, 12));
        name->setReadOnly(true);
        name->setAccessibleName(Tr("Name"));

        (new QGroupBox(Tr("Controller Information"), this))->setGeometry(Units(7, 50, 238, 42));
        auto* card = new QLabel(this);
        card->setGeometry(31, 101, 32, 32);
        card->setPixmap(QIcon::fromTheme(QStringLiteral("audio-card")).pixmap(32, 32));
        Text(this, device.controller, Units(52, 64, 132, 11));
        auto* maker = Text(this, device.maker.isEmpty() ? Tr("(Generic)") : device.maker, Units(52, 76, 132, 11));
        auto colors = maker->palette();
        colors.setColor(QPalette::WindowText, QColor(51, 153, 255));
        maker->setPalette(colors);
        auto* details = Button(this, Tr("&Properties"), Units(188, 61, 50, 14));
        connect(details, &QPushButton::clicked, this, [] { Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/DeviceManager") }); });

        int const rows = std::clamp(int(device.jacks.size()), 1, 4);
        (new QGroupBox(Tr("Jack Information"), this))->setGeometry(Units(7, 98, 238, 19 + rows * 11));
        if (device.jacks.isEmpty())
            Text(this, Tr("No Jack Information Available"), Units(20, 112, 213, 11));
        for (int i = 0; i < std::min(rows, int(device.jacks.size())); ++i) {
            auto const& jack = device.jacks[i];
            int const y = int((109 + i * 11) * 1.625);
            QStringList channels;
            for (auto const& channel : device.channels)
                channels << ChannelName(channel.id);
            if (device.jacks.size() == 1) {
                auto* text = Text(this, channels.mid(0, 2).join(QLatin1Char(' ')), { 15, y, 60, 16 });
                text->setAlignment(Qt::AlignRight | Qt::AlignTop);
            }
            if (jack.color.isValid()) {
                auto* plug = new QLabel(this);
                plug->setGeometry(83, y, 16, 16);
                plug->setPixmap(Plug(jack.color));
            }
            Text(this, jack.text, { 108, y, 249, 16 });
        }

        Text(this, Tr("Device usage:"), Units(9, 201, 70, 14));
        auto* usage = new QComboBox(this);
        usage->setGeometry(QRect(Units(82, 199, 162, 14)));
        usage->addItem(Tr("Use this device (enable)"));
        usage->setEnabled(false); // the sound servers have nothing like it
        usage->setAccessibleName(Tr("Device usage"));
    }
    void Load(ConfigFile const&) override { }
    void Save(ConfigFile&) override { }

private:
    static QPixmap Plug(QColor const& color)
    {
        QPixmap picture(16, 16);
        picture.fill(Qt::transparent);
        QPainter painter(&picture);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(QColor(110, 110, 110), 1));
        painter.setBrush(color);
        painter.drawEllipse(QRectF(1.5, 1.5, 13, 13));
        painter.setPen(Qt::NoPen);
        painter.setBrush(Qt::black);
        painter.drawEllipse(QRectF(4.5, 4.5, 7, 7));
        return picture;
    }
};

class LevelsPage final : public SettingsTab {
public:
    LevelsPage(AudioDevices& devices, AudioDevice const& device)
        : m_devices(devices)
        , m_id(device.id)
    {
        (new QGroupBox(device.name, this))->setGeometry(8, 22, 344, 49);
        m_slider = new WedgeSlider(this);
        m_slider->setGeometry(22, 39, 174, 26);
        m_slider->setAccessibleName(device.name);
        auto* edge = new QFrame(this);
        edge->setGeometry(194, 41, 50, 17);
        edge->setFrameStyle(QFrame::Panel | QFrame::Sunken);
        m_number = new QLabel(this);
        m_number->setGeometry(196, 42, 46, 16);
        m_number->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        m_mute = new MuteButton(this);
        m_mute->setGeometry(254, 39, 22, 22);
        auto* balance = Button(this, Tr("&Balance"), { 284, 39, 58, 22 });

        m_slider->Moved = [this](int value) {
            m_number->setText(QString::number(value));
            auto const* now = m_devices.Find(m_id);
            if (!now)
                return;
            // All channels keep their proportions.
            int const before = now->Percent();
            QList<int> all;
            for (auto const& channel : now->channels)
                all << (before > 0 ? int(std::lround(double(channel.percent) * value / before)) : value);
            m_devices.SetVolumes(*now, all);
        };
        connect(m_mute, &QAbstractButton::clicked, this, [this](bool isMuted) {
            if (auto const* now = m_devices.Find(m_id))
                m_devices.SetMuted(*now, isMuted);
        });
        connect(balance, &QPushButton::clicked, this, [this] { ShowBalance(this, m_devices, m_id); });
        connect(&devices, &AudioDevices::Changed, this, &LevelsPage::Read);
        Read();
    }
    void Load(ConfigFile const&) override { }
    void Save(ConfigFile&) override { }

private:
    void Read()
    {
        auto const* now = m_devices.Find(m_id);
        setEnabled(now);
        if (!now)
            return;
        if (!m_slider->IsHeld())
            m_slider->SetValue(now->Percent());
        m_number->setText(QString::number(m_slider->Value()));
        m_mute->setChecked(now->isMuted);
    }

    AudioDevices& m_devices;
    QString m_id;
    WedgeSlider* m_slider;
    QLabel* m_number;
    MuteButton* m_mute;
};

class AdvancedPage final : public SettingsTab {
public:
    explicit AdvancedPage(AudioDevice const& device)
    {
        (new QGroupBox(Tr("Default Format"), this))->setGeometry(Units(7, 7, 238, 60));
        (new TightText(Tr("The sample rate and bit depth that the device is used with. The sound server chooses them."), this))->setGeometry(Units(16, 20, 221, 24));
        auto* format = new QComboBox(this);
        format->setGeometry(Units(16, 44, 168, 14));
        format->addItem(device.Format());
        format->setAccessibleName(Tr("Default Format"));
        if (!device.isRecording) {
            auto* test = Button(this, Tr("&Test"), Units(188, 43, 50, 14));
            test->setIcon(PlayIcon());
            connect(test, &QPushButton::clicked, this, [device] { AudioDevices::Test(device); });
        }
        // Here, programs always share a device.
        (new QGroupBox(Tr("Exclusive Mode"), this))->setGeometry(Units(7, 74, 238, 46));
        int y = 89;
        for (auto const* text : { QT_TRANSLATE_NOOP("Vitre::DevicesTab", "Allow applications to take exclusive control of this device"), QT_TRANSLATE_NOOP("Vitre::DevicesTab", "Give exclusive mode applications priority") }) {
            auto* box = new QCheckBox(Tr(text), this);
            box->setGeometry(Units(16, y, 226, 10));
            box->setEnabled(false);
            y += 14;
        }
    }
    void Load(ConfigFile const&) override { }
    void Save(ConfigFile&) override { }
};

// "Speaker Setup". Each choice is a profile of the sound card.
class SpeakerSetup final : public QDialog {
public:
    SpeakerSetup(QWidget* parent, AudioDevices& devices, AudioDevice const& device)
        : QDialog(parent)
        , m_devices(devices)
        , m_id(device.id)
    {
        setWindowTitle(Tr("Speaker Setup"));
        MarkAsDialog(*this);
        setFixedSize(522, 350);
        (new TightText(Tr("Select the speaker setup below that is most like the configuration on your computer."), this))->setGeometry(39, 60, 250, 32);
        Text(this, Tr("Audio channels:"), { 39, 107, 200, 16 });
        m_list = new QListWidget(this);
        m_list->setGeometry(39, 125, 230, 98);
        m_list->setAccessibleName(Tr("Audio channels"));
        for (auto const& setup : device.setups) {
            auto* item = new QListWidgetItem(setup.text, m_list);
            item->setData(IdRole, setup.profile);
            if (setup.profile == device.profile)
                m_list->setCurrentItem(item);
        }
        auto* test = Button(this, Tr("&Test"), { 39, 240, 75, 23 });
        test->setIcon(PlayIcon());
        connect(test, &QPushButton::clicked, this, [this] {
            // One after the other
            auto const* now = m_devices.Find(m_id);
            for (int i = 0; now && i < now->channels.size(); ++i)
                QTimer::singleShot(i * 700, this, [this, i] { PlayAt(i); });
        });
        Text(this, Tr("Click any speaker above to test it."), { 300, 271, 210, 16 })->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
        auto* finish = Button(this, Tr("&Finish"), { 356, s_strip + 8, 75, 23 });
        auto* cancel = Button(this, Tr("Cancel"), { 438, s_strip + 8, 75, 23 });
        finish->setDefault(true);
        connect(finish, &QPushButton::clicked, this, [this] {
            auto const* now = m_devices.Find(m_id);
            auto const* item = m_list->currentItem();
            if (now && item && item->data(IdRole).toString() != now->profile)
                m_devices.SetProfile(*now, item->data(IdRole).toString());
            accept();
        });
        connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        auto const& theme = ThemeWatcher::Instance().Current();
        QPainter painter(this);
        painter.fillRect(rect(), ToQColor(theme[ColorRole::Window]));
        painter.fillRect(0, s_strip, width(), height() - s_strip, ToQColor(theme[ColorRole::ButtonFace]));
        painter.fillRect(0, s_strip - 1, width(), 1, QColor(223, 223, 223));
        auto large = font();
        large.setPixelSize(16);
        painter.setFont(large);
        painter.setPen(theme.GetSkin() ? QColor(0, 51, 153) : ToQColor(theme[ColorRole::WindowText]));
        painter.drawText(QRect(39, 20, 400, 24), Qt::AlignLeft | Qt::AlignVCenter, Tr("Choose your configuration"));
        painter.setFont(font());

        // The room from above, with the listener in the middle
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(QColor(200, 204, 208), 1));
        painter.setBrush(Qt::NoBrush);
        for (int const radius : { 34, 52, 70 })
            painter.drawArc(QRectF(s_middle.x() - radius, s_middle.y() - radius, 2 * radius, 2 * radius), -20 * 16, 220 * 16);
        painter.setBrush(QColor(225, 238, 246));
        painter.drawEllipse(QPointF(s_middle), 9, 11);
        painter.drawRoundedRect(QRectF(s_middle.x() - 18, s_middle.y() + 6, 36, 12), 6, 6);
        painter.setRenderHint(QPainter::Antialiasing, false);
        auto const* device = m_devices.Find(m_id);
        for (int i = 0; device && i < device->channels.size(); ++i) {
            auto const place = PlaceOf(device->channels[i].id);
            if (i == m_playing)
                painter.fillRect(place.adjusted(-3, -3, 3, 3), QColor(200, 230, 250));
            QIcon::fromTheme(QStringLiteral("audio-speakers")).paint(&painter, place);
            painter.setPen(QColor(120, 120, 120));
            painter.drawText(QRect(place.x() - 10, place.y() - 16, place.width() + 20, 14), Qt::AlignCenter, ChannelName(device->channels[i].id));
        }
    }

    void mousePressEvent(QMouseEvent* event) override
    {
        auto const* device = m_devices.Find(m_id);
        for (int i = 0; device && i < device->channels.size(); ++i) {
            if (PlaceOf(device->channels[i].id).adjusted(-6, -16, 6, 6).contains(event->position().toPoint()))
                PlayAt(i);
        }
    }

private:
    static QRect PlaceOf(QString const& channel)
    {
        static QHash<QString, QPoint> const s_places { { "front-left", { -58, -72 } }, { "front-right", { 58, -72 } }, { "front-center", { 0, -86 } }, { "lfe", { 30, -86 } }, { "side-left", { -84, 0 } }, { "side-right", { 84, 0 } }, { "rear-left", { -58, 52 } }, { "rear-right", { 58, 52 } } };
        QRect place(0, 0, 24, 24);
        place.moveCenter(s_middle + s_places.value(channel, { 0, -72 }));
        return place;
    }

    void PlayAt(int number)
    {
        auto const* device = m_devices.Find(m_id);
        if (!device || number >= device->channels.size())
            return;
        m_playing = number;
        update();
        AudioDevices::TestChannel(*device, device->channels[number].id);
        QTimer::singleShot(600, this, [this, number] {
            if (m_playing == number)
                m_playing = -1;
            update();
        });
    }

    static constexpr int s_strip = 311;
    static constexpr QPoint s_middle { 405, 170 };
    AudioDevices& m_devices;
    QString m_id;
    QListWidget* m_list;
    int m_playing { -1 };
};

}

DevicesTab::DevicesTab(AudioDevices& devices, bool isRecording)
    : m_devices(devices)
    , m_isRecording(isRecording)
{
    Text(this, isRecording ? Tr("Select a recording device below to modify its settings:") : Tr("Select a playback device below to modify its settings:"), Units(7, 7, 238, 12));
    m_list = new DeviceList(this);
    m_list->setGeometry(Units(7, 21, 238, 171));
    m_list->setAccessibleName(isRecording ? Tr("Recording devices") : Tr("Playback devices"));
    m_list->setItemDelegate(new DeviceDelegate(devices, m_list));
    m_list->setMouseTracking(true);
    m_list->viewport()->setAttribute(Qt::WA_Hover);
    m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_list->setContextMenuPolicy(Qt::CustomContextMenu);
    m_configure = Button(this, Tr("&Configure"), Units(7, 199, 50, 14));
    m_default = Button(this, Tr("&Set Default"), Units(131, 199, 60, 14));
    m_properties = Button(this, Tr("&Properties"), Units(195, 199, 50, 14));

    connect(m_list, &QListWidget::currentItemChanged, this, &DevicesTab::UpdateButtons);
    connect(m_list, &QListWidget::itemDoubleClicked, this, &DevicesTab::ShowProperties);
    connect(m_configure, &QPushButton::clicked, this, &DevicesTab::Configure);
    connect(m_default, &QPushButton::clicked, this, [this] {
        if (auto const* device = Chosen())
            m_devices.SetDefault(*device);
    });
    connect(m_properties, &QPushButton::clicked, this, &DevicesTab::ShowProperties);
    connect(m_list, &QWidget::customContextMenuRequested, this, [this](QPoint at) {
        if (!m_list->itemAt(at))
            return;
        auto* menu = new QMenu(this);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        if (m_configure->isEnabled())
            menu->addAction(Tr("Configure Speakers"), this, &DevicesTab::Configure, Qt::QueuedConnection);
        if (m_default->isEnabled())
            menu->addAction(Tr("Set as Default Device"), m_default, &QPushButton::click);
        menu->addSeparator();
        menu->setDefaultAction(menu->addAction(Tr("Properties..."), this, &DevicesTab::ShowProperties, Qt::QueuedConnection));
        menu->popup(m_list->viewport()->mapToGlobal(at));
    });
    connect(&devices, &AudioDevices::Changed, this, &DevicesTab::Fill);
    Fill();
}

DevicesTab::~DevicesTab() = default;

AudioDevice const* DevicesTab::Chosen() const
{
    auto const* item = m_list->currentItem();
    return item ? m_devices.Find(item->data(IdRole).toString()) : nullptr;
}

void DevicesTab::Fill()
{
    QStringList ids;
    for (auto const& device : m_devices.All()) {
        if (device.isRecording == m_isRecording)
            ids << device.id;
    }
    QStringList shown;
    for (int i = 0; i < m_list->count(); ++i)
        shown << m_list->item(i)->data(IdRole).toString();
    if (ids != shown || ids.isEmpty()) {
        auto const* chosen = Chosen();
        auto const before = chosen ? chosen->id : QString();
        QSignalBlocker const blocker(m_list);
        m_list->clear();
        for (auto const& id : ids) {
            auto* item = new QListWidgetItem(m_devices.Find(id)->name, m_list);
            item->setData(IdRole, id);
            if (id == before)
                m_list->setCurrentItem(item);
        }
    }
    m_list->viewport()->update();
    UpdateButtons();
    UpdateMeters();
}

void DevicesTab::UpdateButtons()
{
    auto const* device = Chosen();
    m_configure->setEnabled(device && !m_isRecording && !device->setups.isEmpty());
    m_default->setEnabled(device && !device->isDefault);
    m_properties->setEnabled(device);
}

// Listening to an output wakes it up, so only to those that play something. A
// microphone shows the user that it works, as in the original, while the page is seen.
void DevicesTab::UpdateMeters()
{
    std::map<QString, std::unique_ptr<LevelMeter>> meters;
    for (int i = 0; i < m_list->count(); ++i) {
        auto* item = m_list->item(i);
        auto const* device = m_devices.Find(item->data(IdRole).toString());
        if (!device || !isVisible() || !(m_isRecording ? device->isDefault : device->isRunning)) {
            item->setData(LevelRole, 0.0);
            continue;
        }
        if (auto it = m_meters.find(device->id); it != m_meters.end()) {
            meters[device->id] = std::move(it->second);
            continue;
        }
        auto meter = std::make_unique<LevelMeter>(device->monitor);
        connect(meter.get(), &LevelMeter::Changed, this, [this, id = device->id, source = meter.get()] {
            for (int row = 0; row < m_list->count(); ++row) {
                if (m_list->item(row)->data(IdRole).toString() == id)
                    m_list->item(row)->setData(LevelRole, source->Level());
            }
        });
        meters[device->id] = std::move(meter);
    }
    m_meters = std::move(meters);
}

void DevicesTab::showEvent(QShowEvent* event)
{
    SettingsTab::showEvent(event);
    UpdateMeters();
}

void DevicesTab::hideEvent(QHideEvent* event)
{
    SettingsTab::hideEvent(event);
    UpdateMeters();
}

void DevicesTab::Configure()
{
    if (auto const* device = Chosen())
        SpeakerSetup(this, m_devices, *device).exec();
}

void DevicesTab::ShowProperties()
{
    auto const* device = Chosen();
    if (!device)
        return;
    SettingsWindow window(Tr("%1 Properties").arg(device->name), this);
    window.setFixedSize(398, 423);
    window.setWindowIcon(QIcon::fromTheme(device->icon));
    window.AddTab(new GeneralPage(*device), Tr("General"), QStringLiteral("general"));
    window.AddTab(new LevelsPage(m_devices, *device), Tr("Levels"), QStringLiteral("levels"));
    window.AddTab(new AdvancedPage(*device), Tr("Advanced"), QStringLiteral("advanced"));
    window.exec();
}

}
