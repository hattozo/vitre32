// SPDX-License-Identifier: BSD-2-Clause
// Windows Mobility Center of Windows 7: white tiles on glass. All places are measured in
// the real one. What Linux has nothing for, such as the Sync Center, is left out.
#include "Widgets.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreGlass/GlassBars.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreShell/Battery.h>
#include <LibVitreShell/Brightness.h>
#include <LibVitreShell/Launcher.h>
#include <LibVitreShell/PowerSchemes.h>
#include <LibVitreShell/Volume.h>

#include <QComboBox>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QPainter>
#include <QProcess>
#include <QScreen>
#include <QShortcut>

#include <functional>

namespace Vitre {

namespace {

constexpr int s_tileWidth = 146;
constexpr int s_tileHeight = 120;
constexpr int s_perRow = 4;

QString Tr(char const* text) { return QCoreApplication::translate("Mobility", text); }
void Start(QStringList const& command) { Launcher::Run(QStringList { QCoreApplication::applicationDirPath() + QLatin1Char('/') + command.first() } + command.mid(1)); }

// The picture of a tile, which opens the settings for it
class TileIcon final : public QAbstractButton {
public:
    explicit TileIcon(QWidget* parent)
        : QAbstractButton(parent)
    {
        setGeometry(4, 7, 40, 40);
        setAttribute(Qt::WA_Hover);
        setFocusPolicy(Qt::TabFocus);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        if (underMouse() || isDown() || hasFocus()) {
            painter.setRenderHint(QPainter::Antialiasing);
            painter.setPen(QPen(QColor(47, 128, 183), 1));
            QLinearGradient light(0, 0, 0, height());
            light.setColorAt(0, QColor(234, 246, 253));
            light.setColorAt(1, isDown() ? QColor(152, 209, 239) : QColor(190, 230, 253));
            painter.setBrush(light);
            painter.drawRoundedRect(QRectF(rect()).adjusted(1.5, 1.5, -1.5, -1.5), 2, 2);
            painter.setRenderHint(QPainter::Antialiasing, false);
        }
        icon().paint(&painter, 4, 4, 32, 32);
    }
};

class Tile final : public QWidget {
public:
    Tile(QString const& name, QStringList const& settings, QWidget* parent)
        : QWidget(parent)
        , icon(new TileIcon(this))
        , m_name(name)
    {
        setFixedSize(s_tileWidth, s_tileHeight);
        icon->setAccessibleName(QString(name).remove(QLatin1Char('&')));
        connect(icon, &QAbstractButton::clicked, this, [settings] { Start(settings); });
        // The letter that is underlined
        auto* key = new QShortcut(QKeySequence::mnemonic(name), this);
        connect(key, &QShortcut::activated, icon, qOverload<>(&QWidget::setFocus));
    }
    void SetIcon(char const* name, char const* fallback) { icon->setIcon(QIcon::fromTheme(QLatin1String(name), QIcon::fromTheme(QLatin1String(fallback)))); }
    void SetText(QString const& text)
    {
        m_text = text;
        update();
    }
    TileIcon* const icon;
    bool hasWedge { false }; // that gets louder to the right

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        bool const hasSkin = ThemeWatcher::Instance().Current().GetSkin();
        painter.fillRect(rect(), hasSkin ? QColor(Qt::white) : palette().color(QPalette::Window));
        if (hasSkin) {
            QLinearGradient light(0, 2, 0, 36);
            light.setColorAt(0, QColor(240, 244, 251));
            light.setColorAt(1, Qt::white);
            painter.fillRect(2, 2, width() - 3, 34, light);
        }
        painter.fillRect(0, 0, width(), 1, QColor(220, 220, 220));
        painter.fillRect(0, 0, 1, height(), QColor(220, 220, 220));
        painter.fillRect(width() - 1, 0, 1, height(), QColor(180, 180, 180));
        painter.fillRect(0, height() - 1, width(), 1, QColor(180, 180, 180));
        QLinearGradient line(9, 0, width() - 10, 0);
        for (auto const& [at, strength] : { std::pair { 0.0, 0 }, { 0.06, 255 }, { 0.94, 255 }, { 1.0, 0 } })
            line.setColorAt(at, QColor(220, 220, 220, strength));
        painter.fillRect(9, 95, width() - 19, 1, line);
        if (hasWedge) {
            // Ten steps, as in the original
            for (int i = 0; i < 10; ++i)
                painter.fillRect(21 + i * 11, 73 - i, i == 9 ? 6 : 11, 1 + i, QColor(213, 223, 229));
        }
        painter.setPen(hasSkin ? QColor(100, 100, 100) : palette().color(QPalette::WindowText));
        painter.drawText(QRect(48, 11, 88, 32), Qt::AlignCenter | Qt::TextWordWrap, m_text);
        painter.setPen(hasSkin ? QColor(Qt::black) : palette().color(QPalette::WindowText));
        painter.drawText(QRect(2, 97, width() - 4, 20), Qt::AlignCenter | Qt::TextShowMnemonic, m_name);
    }

private:
    QString m_name;
    QString m_text;
};

class MobilityWindow final : public QWidget {
public:
    MobilityWindow()
    {
        setWindowTitle(Tr("Windows Mobility Center"));
        setWindowIcon(QIcon::fromTheme(QStringLiteral("mobility-center"), QIcon::fromTheme(QStringLiteral("power-options"))));
        AddBrightness();
        AddVolume();
        AddBattery();
        AddWireless();
        AddDisplay();
        // It draws a plain color itself where there is no glass.
        if (ThemeWatcher::Instance().Current().GetSkin())
            m_glass = new GlassFoot(*this, 10);
        Arrange();
    }

private:
    Tile* Add(QString const& name, QStringList const& settings)
    {
        m_tiles << new Tile(name, settings, this);
        return m_tiles.last();
    }

    static QSlider* AddSlider(Tile* tile, QString const& name)
    {
        auto* slider = new QSlider(Qt::Horizontal, tile);
        slider->setGeometry(8, 62, 130, 26);
        slider->setRange(0, 100);
        slider->setPageStep(10);
        slider->setAccessibleName(name);
        return slider;
    }

    void AddBrightness()
    {
        m_brightness = new Brightness(this);
        auto* tile = Add(Tr("&Brightness"), { QStringLiteral("FileManager"), QStringLiteral("control:/PlanSettings") });
        tile->SetIcon("mobility-brightness", "preferences-desktop-display");
        tile->SetText(Tr("Display brightness"));
        tile->icon->setToolTip(Tr("Change display brightness settings for your power plan."));
        auto* slider = AddSlider(tile, Tr("Display brightness"));
        auto const show = [this, tile, slider] {
            QSignalBlocker const blocker(slider);
            if (!slider->isSliderDown())
                slider->setValue(m_brightness->Percent());
            if (tile->isHidden() == m_brightness->IsAvailable()) {
                tile->setVisible(m_brightness->IsAvailable());
                Arrange();
            }
        };
        tile->setVisible(m_brightness->IsAvailable());
        show();
        connect(m_brightness, &Brightness::Changed, this, show);
        connect(slider, &QSlider::valueChanged, m_brightness, &Brightness::Set);
    }

    void AddVolume()
    {
        auto* tile = Add(Tr("&Volume"), { QStringLiteral("SoundSettings") });
        tile->hasWedge = true;
        tile->icon->setToolTip(Tr("Change audio settings."));
        auto* mute = new QCheckBox(Tr("&Mute"), tile);
        mute->setGeometry(50, 18, 80, 18);
        auto* slider = AddSlider(tile, Tr("Volume"));
        auto* volume = new Volume(this);
        auto const show = [tile, mute, slider, volume] {
            tile->SetIcon(volume->IsMuted() ? "mobility-muted" : "mobility-sound", volume->IsMuted() ? "audio-volume-muted" : "audio-volume-high");
            mute->setEnabled(volume->IsAvailable());
            slider->setEnabled(volume->IsAvailable());
            mute->setChecked(volume->IsMuted());
            QSignalBlocker const blocker(slider);
            if (!slider->isSliderDown())
                slider->setValue(volume->Percent());
        };
        show();
        connect(volume, &Volume::Changed, this, show);
        connect(slider, &QSlider::valueChanged, volume, &Volume::Set);
        connect(mute, &QCheckBox::clicked, volume, &Volume::SetMuted);
    }

    void AddBattery()
    {
        auto* tile = Add(Tr("B&attery Status"), { QStringLiteral("FileManager"), QStringLiteral("control:/PowerOptions") });
        tile->icon->setToolTip(Tr("Change power settings."));
        auto* plans = new QComboBox(tile);
        plans->setGeometry(8, 64, 130, 23);
        plans->setAccessibleName(Tr("Select a power plan"));
        for (auto const& plan : PowerPlans)
            plans->addItem(NameOf(plan));
        auto* battery = new Battery(this);
        auto const show = [tile, plans, battery] {
            auto const& status = battery->Current();
            if (status.isPresent)
                tile->icon->setIcon(Battery::LargePicture(status));
            else
                tile->SetIcon("power-plug", "battery");
            tile->SetText(!status.isPresent ? Tr("Plugged in") : !status.isInUse && status.percent >= 100 ? Tr("Fully charged (100%)") : status.isInUse ? Tr("%1% remaining").arg(status.percent) : status.isCharging ? Tr("Plugged in and charging") : Tr("Plugged in and not charging"));
            plans->setCurrentIndex(CurrentPowerPlan(ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}), status.isInUse));
        };
        show();
        connect(battery, &Battery::Changed, this, show);
        connect(plans, &QComboBox::activated, this, [](int index) {
            auto settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
            SetPowerPlan(settings, PowerPlans[index]);
            settings.Save(XdgPaths::SettingsFile());
        });
    }

    // Only with a wireless adapter that NetworkManager knows
    void AddWireless()
    {
        auto* tile = Add(Tr("&Wireless Network"), { QStringLiteral("FileManager"), QStringLiteral("control:/NetworkCenter") });
        tile->icon->setToolTip(Tr("Change wireless network settings."));
        tile->hide();
        auto* button = new QPushButton(tile);
        button->setGeometry(8, 64, 130, 23);
        auto* program = new QProcess(this);
        connect(program, &QProcess::finished, this, [this, tile, button, program] {
            // The radio first, then each device: "wifi:connected"
            auto const lines = QString::fromUtf8(program->readAllStandardOutput()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
            bool const isOn = lines.value(0) == QLatin1String("enabled");
            bool hasAdapter = false;
            bool isConnected = false;
            for (auto const& line : lines.mid(1)) {
                hasAdapter = hasAdapter || line.startsWith(QLatin1String("wifi:"));
                isConnected = isConnected || line == QLatin1String("wifi:connected");
            }
            tile->SetIcon(!isOn ? "mobility-wireless-off" : isConnected ? "mobility-wireless" : "mobility-wireless-none", "network-wireless");
            tile->SetText(!isOn ? Tr("Wireless off") : isConnected ? Tr("Connected") : Tr("Not connected"));
            button->setText(isOn ? Tr("&Turn wireless off") : Tr("&Turn wireless on"));
            button->setProperty("isOn", isOn);
            if (tile->isHidden() == hasAdapter) {
                tile->setVisible(hasAdapter);
                Arrange();
            }
        });
        auto const ask = [program] {
            if (program->state() == QProcess::NotRunning)
                program->start(QStringLiteral("sh"), { QStringLiteral("-c"), QStringLiteral("LC_ALL=C nmcli -t radio wifi; LC_ALL=C nmcli -t -f TYPE,STATE device") });
        };
        ask();
        auto* again = new QTimer(this);
        connect(again, &QTimer::timeout, this, ask);
        again->start(3000);
        connect(button, &QPushButton::clicked, this, [button, ask] {
            QProcess::execute(QStringLiteral("nmcli"), { QStringLiteral("radio"), QStringLiteral("wifi"), button->property("isOn").toBool() ? QStringLiteral("off") : QStringLiteral("on") });
            ask();
        });
    }

    void AddDisplay()
    {
        QStringList const settings { QStringLiteral("FileManager"), QStringLiteral("control:/ScreenResolution") };
        auto* tile = Add(Tr("E&xternal Display"), settings);
        tile->icon->setToolTip(Tr("Change display settings."));
        auto* button = new QPushButton(tile);
        button->setGeometry(8, 64, 130, 23);
        connect(button, &QPushButton::clicked, this, [settings] { Start(settings); });
        auto const show = [tile, button] {
            bool const isConnected = QGuiApplication::screens().size() > 1;
            tile->SetIcon(isConnected ? "mobility-display" : "mobility-display-none", "video-display");
            tile->SetText(isConnected ? Tr("Display connected") : Tr("No display connected"));
            button->setText(isConnected ? Tr("&Change display") : Tr("&Connect display"));
        };
        show();
        connect(qApp, &QGuiApplication::screenAdded, this, show);
        connect(qApp, &QGuiApplication::screenRemoved, this, show, Qt::QueuedConnection);
    }

    void Arrange()
    {
        int shown = 0;
        for (auto* tile : std::as_const(m_tiles)) {
            if (tile->isHidden())
                continue;
            tile->move(7 + shown % s_perRow * s_tileWidth, 5 + shown / s_perRow * s_tileHeight);
            ++shown;
        }
        int const rows = (shown + s_perRow - 1) / s_perRow;
        setFixedSize(12 + 1 + s_perRow * s_tileWidth, 5 + rows * s_tileHeight + 22);
        if (m_glass) {
            m_glass->setFixedSize(size());
            m_glass->lower();
            m_glass->Show(true);
        }
    }

    QList<Tile*> m_tiles;
    Brightness* m_brightness { nullptr };
    GlassFoot* m_glass { nullptr };
};

}

void ShowMobility()
{
    auto* window = new MobilityWindow;
    window->setAttribute(Qt::WA_DeleteOnClose);
    window->show();
}

}
