// SPDX-License-Identifier: BSD-2-Clause
#include "SettingsPages.h"

#include "ThemeCover.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreImport/Importer.h>
#include <LibVitreImport/Share.h>
#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreShell/Banner.h>
#include <LibVitreShell/Battery.h>
#include <LibVitreShell/Brightness.h>
#include <LibVitreShell/Launcher.h>
#include <LibVitreShell/PowerSchemes.h>
#include <LibVitreShell/BootSettings.h>
#include <LibVitreShell/RootDialog.h>
#include <LibVitreCore/Sound.h>
#include <LibVitreTheme/Skin.h>
#include <LibVitreWayland/MonitorClient.h>

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QAction>
#include <QApplication>
#include <QImageReader>
#include <QInputDialog>
#include <QLabel>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QRadioButton>
#include <QScreen>
#include <QScrollArea>
#include <QSlider>
#include <QTemporaryDir>
#include <QTimer>

#include <algorithm>
#include <filesystem>
#include <functional>

namespace Vitre {

static constexpr int s_foot = 52;

static bool IsClassic() { return !ThemeWatcher::Instance().Current().GetSkin(); }

namespace {

class Link final : public QAbstractButton {
public:
    Link(QString const& text, QWidget* parent)
        : QAbstractButton(parent)
    {
        setText(text);
        setCursor(Qt::PointingHandCursor);
        setAttribute(Qt::WA_Hover);
        setAccessibleName(text);
        resize(sizeHint());
    }
    QSize sizeHint() const override { return { fontMetrics().horizontalAdvance(text()) + 2, fontMetrics().height() }; }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        auto used = font();
        used.setUnderline(underMouse());
        painter.setFont(used);
        painter.setPen(IsClassic() ? ToQColor(ThemeWatcher::Instance().Current()[ColorRole::HotTrackingColor]) : underMouse() ? QColor(51, 153, 255) : QColor(0, 102, 204));
        painter.drawText(rect(), Qt::AlignLeft | Qt::AlignTop, text());
        if (hasFocus()) {
            painter.setPen(QPen(palette().color(QPalette::WindowText), 1, Qt::DotLine));
            painter.drawRect(rect().adjusted(0, 0, -1, -1));
        }
    }
};

// A line, as after headings
class Rule final : public QWidget {
public:
    using QWidget::QWidget;

protected:
    void paintEvent(QPaintEvent*) override { QPainter(this).fillRect(0, 0, width(), 1, QColor(204, 204, 204)); }
};

}

SettingsPage::SettingsPage(QWidget* parent)
    : QWidget(parent)
{
}

ConfigFile SettingsPage::Settings() { return ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}); }

void SettingsPage::Save(ConfigFile const& settings)
{
    if (!settings.Save(XdgPaths::SettingsFile()))
        QMessageBox::warning(nullptr, tr("Control Panel"), tr("The settings could not be saved."));
    ReloadCompositorSettings(); // or it takes up to a second
}

QLabel* SettingsPage::AddTitle(QString const& text, int x, int y)
{
    auto* label = new QLabel(text, this);
    auto large = font();
    large.setPixelSize(16);
    label->setFont(large);
    if (!IsClassic()) {
        label->setForegroundRole(QPalette::Link);
        auto palette = label->palette();
        palette.setColor(QPalette::Link, QColor(0, 51, 153));
        label->setPalette(palette);
    }
    label->move(x, y);
    label->adjustSize();
    return label;
}

QLabel* SettingsPage::AddText(QString const& text, int x, int y, int width, bool isGray)
{
    auto* label = new QLabel(text, this);
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    label->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    if (isGray) {
        label->setForegroundRole(QPalette::Link);
        auto palette = label->palette();
        palette.setColor(QPalette::Link, QColor(109, 109, 109));
        label->setPalette(palette);
    }
    label->setGeometry(x, y, width, std::max(label->heightForWidth(width), label->fontMetrics().height()));
    return label;
}

QAbstractButton* SettingsPage::AddLink(QString const& text, int x, int y)
{
    auto* link = new Link(text, this);
    link->move(x, y);
    return link;
}

QWidget* SettingsPage::AddHeading(QString const& text, int x, int y, int width)
{
    auto* label = new QLabel(text, this);
    label->move(x, y);
    label->adjustSize();
    auto* rule = new Rule(this);
    rule->setGeometry(label->geometry().right() + 6, y + label->height() / 2, width - label->width() - 6, 1);
    return rule;
}

void SettingsPage::AddFoot(QString const& accept, bool hasApply)
{
    if (hasApply) {
        m_apply = new QPushButton(tr("&Apply"), this);
        m_apply->setEnabled(false);
        connect(m_apply, &QPushButton::clicked, this, [this] { Apply(); });
    }
    m_accept = new QPushButton(accept, this);
    m_cancel = new QPushButton(tr("Cancel"), this);
    m_accept->setMinimumWidth(73);
    m_cancel->setMinimumWidth(73);
    m_accept->adjustSize();
    connect(m_accept, &QPushButton::clicked, this, [this] { Accept(); });
    connect(m_cancel, &QPushButton::clicked, this, [this] { Cancel(); });
}

void SettingsPage::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    if (!m_accept)
        return;
    int const y = height() - s_foot + 11;
    if (m_apply)
        m_apply->setGeometry(width() - 98 - 73, y, 73, 23);
    m_cancel->setGeometry(width() - 98 - 73 - (m_apply ? 85 : 0), y, 73, 23);
    m_accept->setGeometry(m_cancel->x() - 12 - std::max(73, m_accept->sizeHint().width() + 12), y, std::max(73, m_accept->sizeHint().width() + 12), 23);
}

void SettingsPage::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.fillRect(rect(), IsClassic() ? ToQColor(ThemeWatcher::Instance().Current()[ColorRole::Window]) : QColor(Qt::white));
    SettingsPage::PaintBands(painter, rect());
}

void SettingsPage::PaintBands(QPainter& painter, QRect const& all) const
{
    if (!m_accept)
        return;
    QRect const foot(all.x(), all.bottom() + 1 - s_foot, all.width(), s_foot);
    painter.fillRect(foot, IsClassic() ? ToQColor(ThemeWatcher::Instance().Current()[ColorRole::ButtonFace]) : QColor(240, 240, 240));
    painter.fillRect(QRect(foot.topLeft(), QSize(foot.width(), 1)), QColor(223, 223, 223));
}

namespace {

// The color of the glass

struct GlassChoice {
    char const* name;
    std::uint32_t color; // with the intensity first, as Windows writes it
};

static constexpr GlassChoice s_vistaColors[] = {
    { QT_TRANSLATE_NOOP("Vitre::SettingsPage", "Default"), 0x45409efe }, { QT_TRANSLATE_NOOP("Vitre::SettingsPage", "Graphite"), 0xa3000000 }, { QT_TRANSLATE_NOOP("Vitre::SettingsPage", "Blue"), 0xa8004ade },
    { QT_TRANSLATE_NOOP("Vitre::SettingsPage", "Teal"), 0x82008ca5 }, { QT_TRANSLATE_NOOP("Vitre::SettingsPage", "Red"), 0x9cce0c0f }, { QT_TRANSLATE_NOOP("Vitre::SettingsPage", "Orange"), 0xa6ff7700 },
    { QT_TRANSLATE_NOOP("Vitre::SettingsPage", "Pink"), 0x49f93ee7 }, { QT_TRANSLATE_NOOP("Vitre::SettingsPage", "Frost"), 0xccf4f4f4 },
};
static constexpr GlassChoice s_sevenColors[] = {
    { QT_TRANSLATE_NOOP("Vitre::SettingsPage", "Sky"), 0x6b74b8fc }, { QT_TRANSLATE_NOOP("Vitre::SettingsPage", "Twilight"), 0xa80046ad }, { QT_TRANSLATE_NOOP("Vitre::SettingsPage", "Sea"), 0x8032cdcd },
    { QT_TRANSLATE_NOOP("Vitre::SettingsPage", "Leaf"), 0x6614a600 }, { QT_TRANSLATE_NOOP("Vitre::SettingsPage", "Lime"), 0x6697d937 }, { QT_TRANSLATE_NOOP("Vitre::SettingsPage", "Sun"), 0x54fadc0e },
    { QT_TRANSLATE_NOOP("Vitre::SettingsPage", "Pumpkin"), 0x80ff9c00 }, { QT_TRANSLATE_NOOP("Vitre::SettingsPage", "Ruby"), 0xa8ce0f0f }, { QT_TRANSLATE_NOOP("Vitre::SettingsPage", "Fuchsia"), 0x66ff0099 },
    { QT_TRANSLATE_NOOP("Vitre::SettingsPage", "Blush"), 0x70fcc7f8 }, { QT_TRANSLATE_NOOP("Vitre::SettingsPage", "Violet"), 0x856e3ba1 }, { QT_TRANSLATE_NOOP("Vitre::SettingsPage", "Lavender"), 0x528d5a94 },
    { QT_TRANSLATE_NOOP("Vitre::SettingsPage", "Taupe"), 0x6698844c }, { QT_TRANSLATE_NOOP("Vitre::SettingsPage", "Chocolate"), 0xa84f1b1b }, { QT_TRANSLATE_NOOP("Vitre::SettingsPage", "Slate"), 0x80555555 },
    { QT_TRANSLATE_NOOP("Vitre::SettingsPage", "Frost"), 0x54fcfcfc },
};

class Swatch final : public QAbstractButton {
public:
    Swatch(int number, QString const& name, QColor const& color, bool hasName, QWidget* parent)
        : QAbstractButton(parent)
        , m_picture(ImportedBitmap(QByteArray("GlassColor").append(QByteArray::number(number)).constData()))
        , m_color(color)
        , m_hasName(hasName)
    {
        setText(name);
        setAccessibleName(name);
        setCheckable(true);
        setAutoExclusive(true);
        setAttribute(Qt::WA_Hover);
        resize(70, hasName ? 90 : 70);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        if (auto const* skin = ThemeWatcher::Instance().Current().GetSkin(); skin && (isChecked() || underMouse())) {
            QtCanvas canvas(painter);
            skin->Draw(canvas, FromQRect(rect()), underMouse() ? "explorer::listview.listitem(hot)" : "explorer::listview.listitem(selected)");
        }
        QRect const place(7, 6, 56, 56);
        if (m_picture.isNull()) {
            painter.setRenderHint(QPainter::Antialiasing);
            painter.setBrush(m_color);
            painter.setPen(QColor(120, 120, 120));
            painter.drawRoundedRect(place, 4, 4);
        } else {
            painter.setRenderHint(QPainter::SmoothPixmapTransform);
            painter.drawPixmap(place.x() + (place.width() - m_picture.width()) / 2, place.y() + (place.height() - m_picture.height()) / 2, m_picture);
        }
        painter.setPen(palette().color(QPalette::WindowText));
        if (m_hasName)
            painter.drawText(QRect(0, 70, width(), 18), Qt::AlignCenter, text());
        if (isChecked()) {
            painter.setRenderHint(QPainter::Antialiasing, false);
            painter.setBrush(Qt::NoBrush);
            painter.setPen(QPen(Qt::black, 1, Qt::DotLine));
            painter.drawRect(rect().adjusted(0, 0, -1, -1));
        }
    }

private:
    QPixmap m_picture;
    QColor m_color;
    bool m_hasName;
};

class ColorPage final : public SettingsPage {
public:
    explicit ColorPage(QWidget* parent)
        : SettingsPage(parent)
        , m_before(Settings())
    {
        bool const isSeven = XdgPaths::IsSince("7");
        int const left = 96;
        int y = 21;
        AddTitle(isSeven ? tr("Change the color of your window borders, Start menu, and taskbar") : tr("Window Color and Appearance"), left, y);
        y = 53;
        if (!isSeven) {
            AddText(tr("You can change the color of windows, the Start menu, and the taskbar. Pick one of the available colors or create your own color using the color mixer."), left, 46, 600);
            y = 90;
        }
        auto const add = [&](GlassChoice const& choice, int number) {
            auto* swatch = new Swatch(number + 1, tr(choice.name), QColor::fromRgb(choice.color & 0xffffff), !isSeven, this);
            swatch->move(left + 6 + number % 8 * 72, y + number / 8 * 72);
            m_swatches << swatch;
            m_colors << choice.color;
            connect(swatch, &QAbstractButton::clicked, this, [this, color = choice.color] { Take(color); });
        };
        if (isSeven) {
            for (int i = 0; i < int(std::size(s_sevenColors)); ++i)
                add(s_sevenColors[i], i);
        } else {
            for (int i = 0; i < int(std::size(s_vistaColors)); ++i)
                add(s_vistaColors[i], i);
        }
        y = isSeven ? 202 : 0;
        if (isSeven) {
            auto* label = AddText(tr("Current color:"), left + 5, y, 200);
            m_name = AddText({}, left + 5 + label->fontMetrics().horizontalAdvance(label->text()) + 4, y, 200, true);
        }
        y = isSeven ? 232 : 193;
        m_transparency = new QCheckBox(tr("E&nable transparency"), this);
        m_transparency->move(left, y);
        m_transparency->adjustSize();
        m_transparency->setChecked(m_before.GetBool("Appearance", "Transparency").value_or(true));
        connect(m_transparency, &QCheckBox::toggled, this, [this] { Try(); });
        y += isSeven ? 40 : 56;
        AddText(tr("Color intensity:"), left, y, 100);
        m_intensity = AddSlider(left + 100, y - 5, 262, 255);
        y += 45;
        m_more = AddLink(tr("Show color mixer"), left, y);
        connect(m_more, &QAbstractButton::clicked, this, [this] { ShowMixer(!m_isMixerOpen); });
        m_mixerTop = y + 24;
        for (auto const& [name, most] : { std::pair { tr("Hue:"), 359 }, { tr("Saturation:"), 255 }, { tr("Brightness:"), 255 } }) {
            m_mixer << AddText(name, left, 0, 95);
            m_mixer << AddSlider(left + 100, 0, 262, most);
        }
        m_advanced = AddLink(isSeven ? tr("Advanced appearance settings...") : tr("Open classic appearance properties for more color options"), left, 0);
        connect(m_advanced, &QAbstractButton::clicked, this, [] { Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/DisplaySettings"), QStringLiteral("-t"), QStringLiteral("appearance") }); });
        ShowMixer(false);
        AddFoot(isSeven ? tr("Save changes") : tr("OK"));

        auto const current = ThemeWatcher::Instance().Current().GlassColor();
        Show(std::uint32_t(current.a) << 24 | std::uint32_t(current.r) << 16 | std::uint32_t(current.g) << 8 | current.b);
    }

    ~ColorPage() override
    {
        if (!m_isDone)
            Restore();
    }

    bool HasPane() const override { return false; }
    bool IsCentered() const override { return XdgPaths::IsSince("7"); }

private:
    QSlider* AddSlider(int x, int y, int width, int most)
    {
        auto* slider = new QSlider(Qt::Horizontal, this);
        slider->setGeometry(x, y, width, 25);
        slider->setRange(0, most);
        connect(slider, &QSlider::valueChanged, this, [this] {
            if (m_isShowing)
                return;
            auto color = QColor::fromHsv(Mixer(0)->value(), Mixer(1)->value(), Mixer(2)->value()).rgb() & 0xffffff;
            // Black has no hue that the sliders could keep, so only what is moved counts.
            if (sender() == m_intensity)
                color = m_color & 0xffffff;
            m_color = std::uint32_t(m_intensity->value()) << 24 | color;
            Mark();
            Try();
        });
        return slider;
    }
    QSlider* Mixer(int number) const { return static_cast<QSlider*>(m_mixer[2 * number + 1]); }

    void ShowMixer(bool isOpen)
    {
        m_isMixerOpen = isOpen;
        m_more->setText(isOpen ? tr("Hide color mixer") : tr("Show color mixer"));
        m_more->resize(m_more->sizeHint());
        for (int i = 0; i < m_mixer.size(); ++i) {
            m_mixer[i]->setVisible(isOpen);
            m_mixer[i]->move(m_mixer[i]->x(), m_mixerTop + i / 2 * 28 + (i % 2 ? 0 : 5));
        }
        m_advanced->move(m_advanced->x(), m_mixerTop + (isOpen ? 96 : 14));
    }

    void Take(std::uint32_t color)
    {
        Show(color);
        Try();
    }

    void Show(std::uint32_t color)
    {
        m_color = color;
        m_isShowing = true;
        m_intensity->setValue(int(color >> 24));
        auto const shown = QColor::fromRgb(color & 0xffffff);
        Mixer(0)->setValue(std::max(0, shown.hsvHue()));
        Mixer(1)->setValue(shown.hsvSaturation());
        Mixer(2)->setValue(shown.value());
        m_isShowing = false;
        Mark();
    }

    void Mark()
    {
        auto const found = m_colors.indexOf(m_color);
        for (auto* swatch : std::as_const(m_swatches)) {
            swatch->setAutoExclusive(false);
            swatch->setChecked(found >= 0 && swatch == m_swatches[found]);
            swatch->setAutoExclusive(true);
        }
        if (m_name)
            m_name->setText(found >= 0 ? m_swatches[found]->text() : tr("Custom"));
    }

    // All of the screen shows it at once.
    void Try()
    {
        auto settings = Settings();
        settings.Set("Appearance", "GlassColor", QStringLiteral("#%1").arg(m_color, 8, 16, QLatin1Char('0')).toStdString());
        settings.Set("Appearance", "Transparency", m_transparency->isChecked() ? "true" : "false");
        Save(settings);
        m_isChanged = true;
    }

    void Restore()
    {
        if (!std::exchange(m_isChanged, false))
            return;
        auto settings = Settings();
        for (auto const* key : { "GlassColor", "Transparency" }) {
            if (auto const value = m_before.Get("Appearance", key))
                settings.Set("Appearance", key, *value);
            else
                settings.Remove("Appearance", key);
        }
        Save(settings);
    }

    void Accept() override
    {
        m_isDone = true;
        SettingsPage::Accept();
    }
    void Cancel() override
    {
        Restore();
        m_isDone = true;
        SettingsPage::Cancel();
    }

    ConfigFile m_before;
    QList<Swatch*> m_swatches;
    QList<std::uint32_t> m_colors;
    QLabel* m_name { nullptr };
    QCheckBox* m_transparency;
    QSlider* m_intensity;
    QAbstractButton* m_more;
    QAbstractButton* m_advanced;
    QList<QWidget*> m_mixer;
    int m_mixerTop { 0 };
    std::uint32_t m_color { 0 };
    bool m_isMixerOpen { false };
    bool m_isShowing { false };
    bool m_isChanged { false };
    bool m_isDone { false };
};

// Personalization in Windows 7: its themes, as the files of the original have them

struct WindowsTheme {
    QString name;
    QStringList wallpapers; // files of the import or whole paths, or a color
    std::uint32_t glass { 0 }; // 0 for one without
    QString scheme;
    QString sounds;
    int own { 0 }; // the number of one that the user saved, or -1 for what is not saved
};

static QString WallpaperPath(QString const& name)
{
    if (name.startsWith(QLatin1Char('/')) || name.startsWith(QLatin1Char('#')))
        return name;
    auto const path = XdgPaths::FindResource("Wallpapers/" + name.toStdString());
    return path ? QString::fromStdString(path->string()) : QString();
}

static QStringList Slides(int first, int last)
{
    QStringList files;
    for (int i = first; i <= last; ++i)
        files << QStringLiteral("img%1.jpg").arg(i);
    return files;
}

// Those that Windows 7 has for some countries, of which the ISO brings a few
static QList<WindowsTheme> CountryThemes()
{
    QList<WindowsTheme> themes;
    auto const path = XdgPaths::FindResource("CountryThemes.ini");
    auto const list = path ? ConfigFile::Load(*path) : std::nullopt;
    if (!list)
        return themes;
    for (auto const* country : { "US", "GB", "CA", "AU", "ZA", "IN", "NZ", "IE", "DE", "AT", "CH", "FR", "BE", "NL", "LU", "IT", "ES", "MX", "AR", "PT", "BR", "PL", "CZ", "HU", "RO", "RU", "UA", "TR", "GR", "SE", "NO", "DK", "FI", "JP", "KR", "CN", "TW", "HK", "SG", "IL", "SA", "AE", "TH" }) {
        auto const name = list->Get(country, "Name");
        if (!name)
            continue;
        // An older import doesn't say which sounds belong to them.
        auto const is = [country](char const* other) { return std::string_view(country) == other; };
        auto const* usual = is("US") ? "Delta" : is("CA") || is("AU") ? "Cityscape" : is("ZA") ? "Savanna" : "Windows Default";
        themes << WindowsTheme { QString::fromStdString(*name), QString::fromStdString(list->Get(country, "Wallpapers").value_or("")).split(QLatin1Char(','), Qt::SkipEmptyParts),
            QString::fromStdString(list->Get(country, "Glass").value_or("0")).toUInt(nullptr, 16), QStringLiteral("Windows Aero"), QString::fromStdString(list->Get(country, "Sounds").value_or(usual)) };
    }
    std::ranges::sort(themes, [](auto const& a, auto const& b) { return a.name.localeAwareCompare(b.name) < 0; });
    return themes;
}

static QList<WindowsTheme> WindowsThemes()
{
    auto const aero = QStringLiteral("Windows Aero");
    QList<WindowsTheme> themes {
        { SettingsPage::tr("Windows 7"), Slides(0, 0), 0x6b74b8fc, aero, QStringLiteral("Windows Default") },
        { SettingsPage::tr("Architecture"), Slides(13, 18), 0xa80046ad, aero, QStringLiteral("Cityscape") },
        { SettingsPage::tr("Characters"), Slides(19, 24), 0x6698844c, aero, QStringLiteral("Characters") },
        { SettingsPage::tr("Landscapes"), Slides(7, 12), 0x80555555, aero, QStringLiteral("Landscape") },
        { SettingsPage::tr("Nature"), Slides(1, 6), 0x528d5a94, aero, QStringLiteral("Garden") },
        { SettingsPage::tr("Scenes"), Slides(25, 30), 0x856e3ba1, aero, QStringLiteral("Quirky") },
    };
    themes << CountryThemes();
    themes << QList<WindowsTheme> {
        { SettingsPage::tr("Windows 7 Basic"), Slides(0, 0), 0, QStringLiteral("Windows 7 Basic"), QStringLiteral("Windows Default") },
        { SettingsPage::tr("Windows Classic"), { QStringLiteral("#3a6ea5") }, 0, QStringLiteral("Windows Classic"), QStringLiteral("Windows Default") },
        { SettingsPage::tr("High Contrast #1"), { QStringLiteral("#000000") }, 0, QStringLiteral("High Contrast #1"), QStringLiteral("Windows Default") },
        { SettingsPage::tr("High Contrast #2"), { QStringLiteral("#000000") }, 0, QStringLiteral("High Contrast #2"), QStringLiteral("Windows Default") },
        { SettingsPage::tr("High Contrast Black"), { QStringLiteral("#000000") }, 0, QStringLiteral("High Contrast Black"), QStringLiteral("Windows Default") },
        { SettingsPage::tr("High Contrast White"), { QStringLiteral("#ffffff") }, 0, QStringLiteral("High Contrast White"), QStringLiteral("Windows Default") },
    };
    return themes;
}

// Lists of files in one setting
static QString Joined(QStringList files)
{
    for (auto& file : files)
        file.replace(QLatin1Char('%'), QLatin1String("%25")).replace(QLatin1Char(','), QLatin1String("%2C"));
    return files.join(QLatin1Char(','));
}
static QStringList Separated(QString const& text)
{
    auto files = text.split(QLatin1Char(','), Qt::SkipEmptyParts);
    for (auto& file : files)
        file.replace(QLatin1String("%2C"), QLatin1String(",")).replace(QLatin1String("%25"), QLatin1String("%"));
    return files;
}

// What the settings are now
static WindowsTheme ThemeNow(ConfigFile const& settings)
{
    WindowsTheme now;
    now.scheme = QString::fromStdString(ThemeWatcher::Instance().Current().Name());
    if (ThemeWatcher::Instance().Current().HasGlass()) {
        auto const color = ThemeWatcher::Instance().Current().GlassColor();
        now.glass = std::uint32_t(color.a) << 24 | std::uint32_t(color.r) << 16 | std::uint32_t(color.g) << 8 | color.b;
    }
    now.wallpapers = Separated(QString::fromStdString(settings.Get("Desktop", "Slides").value_or("")));
    if (now.wallpapers.isEmpty()) {
        auto const wallpaper = QString::fromStdString(XdgPaths::Wallpaper());
        now.wallpapers << (wallpaper.isEmpty() ? QString::fromStdString(settings.Get("Desktop", "Color").value_or("#3a6ea5")) : wallpaper);
    }
    now.sounds = QString::fromStdString(settings.Get("Sounds", "Scheme").value_or("Windows Default"));
    return now;
}

static bool IsSame(WindowsTheme const& a, WindowsTheme const& b)
{
    auto const paths = [](WindowsTheme const& theme) {
        QStringList all;
        for (auto const& name : theme.wallpapers)
            all << WallpaperPath(name);
        all.sort();
        return all;
    };
    return a.scheme == b.scheme && (a.glass & 0xffffff) == (b.glass & 0xffffff) && (a.glass != 0) == (b.glass != 0) && a.sounds == b.sounds && paths(a) == paths(b);
}

// Those that the user saved are beside the settings.
static std::filesystem::path OwnThemesFile() { return XdgPaths::SettingsFile().parent_path() / "MyThemes.ini"; }

static QList<WindowsTheme> OwnThemes()
{
    auto const file = ConfigFile::Load(OwnThemesFile()).value_or(ConfigFile {});
    QList<WindowsTheme> themes;
    for (int i = 1; i < 100; ++i) {
        auto const section = "Theme" + std::to_string(i);
        auto const name = file.Get(section, "Name");
        if (!name)
            continue;
        themes << WindowsTheme { QString::fromStdString(*name), Separated(QString::fromStdString(file.Get(section, "Wallpapers").value_or(""))),
            QString::fromStdString(file.Get(section, "Glass").value_or("0")).toUInt(nullptr, 16), QString::fromStdString(file.Get(section, "Scheme").value_or("Windows Aero")), QString::fromStdString(file.Get(section, "Sounds").value_or("Windows Default")), i };
    }
    return themes;
}

static QPixmap SmallPicture(QString const& path, QSize size)
{
    QImageReader reader(path);
    if (auto const full = reader.size(); full.isValid())
        reader.setScaledSize(full.scaled(size, Qt::KeepAspectRatioByExpanding));
    return QPixmap::fromImage(reader.read()).copy(QRect({}, size));
}

// A pane of glass with its shine, like those that the original has as pictures
static void DrawGlassPane(QPainter& painter, QRect const& place, std::uint32_t glass)
{
    auto color = QColor::fromRgb(glass & 0xffffff);
    color.setAlpha(std::clamp(int(glass >> 24) + 40, 90, 215));
    QRectF const outer = QRectF(place).adjusted(0.5, 0.5, -0.5, -0.5);
    QRectF const inner = outer.adjusted(1, 1, -1, -1);
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(color);
    painter.drawRoundedRect(outer, 5, 5);
    // Light above the arc, and a little of it from below
    QPainterPath pane;
    pane.addRoundedRect(inner, 4, 4);
    QPainterPath arc(inner.topLeft());
    arc.lineTo(inner.topRight());
    arc.lineTo(inner.right(), inner.top() + inner.height() * 0.16);
    arc.cubicTo(inner.left() + inner.width() * 0.55, inner.top() + inner.height() * 0.2, inner.left() + inner.width() * 0.2, inner.top() + inner.height() * 0.5, inner.left(), inner.top() + inner.height() * 0.93);
    arc.closeSubpath();
    QLinearGradient above(inner.topLeft(), inner.bottomRight());
    above.setColorAt(0, QColor(255, 255, 255, 215));
    above.setColorAt(0.6, QColor(255, 255, 255, 70));
    painter.setBrush(above);
    painter.drawPath(arc.intersected(pane));
    QLinearGradient below(inner.topLeft(), inner.bottomLeft());
    below.setColorAt(0.65, QColor(255, 255, 255, 0));
    below.setColorAt(1, QColor(255, 255, 255, 110));
    painter.setBrush(below);
    painter.drawPath(pane);
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QColor(255, 255, 255, 150));
    painter.drawRoundedRect(inner, 4, 4);
    painter.setPen(QColor(50, 60, 70, 210));
    painter.drawRoundedRect(outer, 5, 5);
    painter.restore();
}

static QColor Mixed(QColor const& a, QColor const& b, double part)
{
    return QColor(qRound(a.red() + (b.red() - a.red()) * part), qRound(a.green() + (b.green() - a.green()) * part), qRound(a.blue() + (b.blue() - a.blue()) * part));
}

// The line that stands for a text. It covers its first and last row only partly.
static void DrawTextLine(QPainter& painter, QRect const& place, QColor const& color, double first, double last)
{
    auto const row = [&](int y, double part) {
        auto pale = color;
        pale.setAlphaF(float(part));
        painter.fillRect(place.x(), y, place.width(), 1, pale);
    };
    row(place.top(), first);
    for (int y = place.top() + 1; y < place.bottom(); ++y)
        row(y, 1);
    row(place.bottom(), last);
}

// A small window in the look of a scheme without glass, 63 pixels wide and high. In the
// original it is one of 94, shrunken, so its lines are mixtures. All of it is measured.
static void DrawPlainWindow(QPainter& painter, QPoint at, QString const& scheme)
{
    auto const colors = Theme::Load(XdgPaths::FindResource("Schemes/" + scheme.toStdString() + ".ini").value_or("")).value_or(Theme {});
    QRect const window(at, QSize(63, 63));
    painter.save();
    painter.translate(at);
    if (!colors.SkinName().empty()) {
        // The basic look: a round frame around white
        QPainterPath outline;
        outline.moveTo(0, 63);
        outline.lineTo(0, 4);
        outline.quadTo(0, 0, 4, 0);
        outline.lineTo(59, 0);
        outline.quadTo(63, 0, 63, 4);
        outline.lineTo(63, 63);
        outline.closeSubpath();
        painter.setRenderHint(QPainter::Antialiasing);
        painter.fillPath(outline, QColor(85, 85, 85));
        QPainterPath inside;
        inside.moveTo(1, 61);
        inside.lineTo(1, 4.5);
        inside.quadTo(1, 1, 4.5, 1);
        inside.lineTo(58.5, 1);
        inside.quadTo(62, 1, 62, 4.5);
        inside.lineTo(62, 61);
        inside.closeSubpath();
        QLinearGradient frame(0, 1, 0, 61);
        frame.setColorAt(0, QColor(153, 180, 209));
        frame.setColorAt(0.89, QColor(214, 228, 242));
        frame.setColorAt(0.9, QColor(196, 215, 237));
        frame.setColorAt(0.92, QColor(185, 209, 234));
        frame.setColorAt(1, QColor(185, 209, 234));
        painter.fillPath(inside, frame);
        painter.setRenderHint(QPainter::Antialiasing, false);
        // Light at the edges
        painter.fillRect(4, 1, 55, 1, QColor(170, 192, 217));
        QLinearGradient left(0, 4, 0, 61);
        left.setColorAt(0, QColor(194, 210, 228));
        left.setColorAt(1, QColor(215, 229, 243));
        painter.fillRect(1, 4, 1, 57, left);
        QLinearGradient right(0, 4, 0, 61);
        right.setColorAt(0, QColor(206, 219, 233));
        right.setColorAt(0.5, QColor(180, 223, 236));
        right.setColorAt(1, QColor(128, 211, 233));
        painter.fillRect(61, 4, 1, 57, right);
        painter.fillRect(62, 4, 1, 57, QColor(44, 60, 62));
        painter.fillRect(1, 60, 60, 1, QColor(152, 209, 233));
        painter.fillRect(1, 61, 61, 1, QColor(21, 110, 121));
        painter.fillRect(0, 62, 63, 1, QColor(125, 125, 125));
        painter.fillRect(6, 23, 52, 33, QColor(185, 208, 231));
        painter.fillRect(7, 23, 50, 1, QColor(214, 225, 237));
        painter.fillRect(7, 24, 50, 31, Qt::white);
        painter.fillRect(7, 55, 50, 1, QColor(210, 225, 241));
        DrawTextLine(painter, { 11, 10, 36, 6 }, QColor(50, 50, 50), 0.72, 0.4);
        DrawTextLine(painter, { 11, 29, 27, 6 }, QColor(50, 50, 50), 0.6, 0.3);
        painter.restore();
        return;
    }
    auto const at2 = [&colors](ColorRole role) { return ToQColor(colors[role]); };
    auto const title = at2(ColorRole::ActiveTitle);
    auto const titleEnd = at2(ColorRole::GradientActiveTitle);
    auto const text = at2(ColorRole::WindowText);
    auto const inner = at2(ColorRole::Window);
    QRect const all(0, 0, 63, 63);
    if (scheme.startsWith(QLatin1String("High Contrast"))) {
        // One line around it, lighter than its content, or darker if that is white
        auto const line = inner.lightness() < 128 ? QColor(239, 239, 239) : QColor(16, 16, 16);
        painter.fillRect(all, line);
        painter.fillRect(all.adjusted(1, 1, -1, -1), Mixed(inner, line, 0.35));
        painter.fillRect(all.adjusted(2, 2, -2, -2), inner);
        painter.fillRect(3, 3, 57, 21, title);
        DrawTextLine(painter, { 7, 10, 40, 6 }, at2(ColorRole::TitleText), 0.69, 0.42);
        DrawTextLine(painter, { 7, 29, 32, 6 }, Mixed(inner, text, 0.86), 0.6, 0.3);
        painter.restore();
        return;
    }
    // Raised edges, as in Windows 2000
    // Its preview has the colors of versions before, whatever the scheme has.
    bool const isClassic = scheme == QLatin1String("Windows Classic");
    auto const face = isClassic ? QColor(192, 192, 192) : at2(ColorRole::ButtonFace);
    auto const light = at2(ColorRole::ButtonHilight);
    auto const shadow = at2(ColorRole::ButtonShadow);
    auto const dark = isClassic ? QColor(Qt::black) : at2(ColorRole::ButtonDkShadow);
    painter.fillRect(all, face);
    painter.fillRect(0, 0, 63, 1, Mixed(face, light, 0.51));
    painter.fillRect(1, 1, 60, 1, Mixed(face, light, 0.16));
    painter.fillRect(0, 0, 1, 62, Mixed(face, light, 0.27));
    painter.fillRect(1, 1, 1, 60, Mixed(face, light, 0.46));
    painter.fillRect(61, 1, 1, 60, Mixed(face, shadow, 0.47));
    painter.fillRect(2, 60, 59, 1, Mixed(face, shadow, 0.22));
    painter.fillRect(1, 61, 61, 1, Mixed(dark, shadow, 0.53));
    painter.fillRect(62, 0, 1, 62, Mixed(dark, shadow, 0.26));
    painter.fillRect(0, 62, 63, 1, Mixed(dark, Qt::white, 0.49));
    QLinearGradient band(3, 0, 60, 0);
    band.setColorAt(0, isClassic ? QColor(0, 0, 128) : title);
    band.setColorAt(1, isClassic ? QColor(16, 132, 208) : titleEnd);
    painter.fillRect(3, 3, 57, 20, band);
    painter.setOpacity(0.25);
    painter.fillRect(3, 2, 57, 1, band);
    painter.fillRect(3, 23, 57, 1, band);
    painter.setOpacity(1);
    painter.fillRect(3, 25, 57, 34, inner);
    painter.fillRect(3, 59, 57, 1, Mixed(face, inner, 0.57));
    DrawTextLine(painter, { 7, 10, 40, 6 }, at2(ColorRole::TitleText), 0.69, 0.42);
    DrawTextLine(painter, { 7, 29, 32, 6 }, text, 0.6, 0.3);
    painter.restore();
}

class ThemeButton final : public QAbstractButton {
public:
    ThemeButton(WindowsTheme theme, QWidget* parent)
        : QAbstractButton(parent)
        , m_theme(std::move(theme))
    {
        // Of a slide show, three lie above each other.
        for (auto const& name : m_theme.wallpapers.mid(0, 3)) {
            if (!name.startsWith(QLatin1Char('#')))
                m_wallpapers << SmallPicture(WallpaperPath(name), { 92, 60 });
        }
        setText(m_theme.name);
        setAccessibleName(text());
        setCheckable(true);
        setAutoExclusive(true);
        setAttribute(Qt::WA_Hover);
        setCursor(Qt::PointingHandCursor);
        resize(136, 124);
    }
    WindowsTheme const& Shown() const { return m_theme; }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        QtCanvas canvas(painter);
        if (auto const* skin = ThemeWatcher::Instance().Current().GetSkin(); skin && (isChecked() || underMouse()))
            skin->Draw(canvas, FromQRect(rect().adjusted(0, 0, -1, 0)), underMouse() && isChecked() ? "explorer::listview.listitem(hotselected)" : underMouse() ? "explorer::listview.listitem(hot)" : "explorer::listview.listitem(selected)");
        QRect const picture(33, 10, 92, 60);
        if (m_wallpapers.isEmpty()) {
            // A color is a little wider, and has a line around it.
            painter.setPen(QColor(100, 100, 100));
            painter.setBrush(QColor(m_theme.wallpapers.value(0, QStringLiteral("#000000"))));
            painter.drawRect(picture.x(), picture.y(), 96, 60);
            painter.setBrush(Qt::NoBrush);
        } else {
            for (int i = int(m_wallpapers.size()) - 1; i >= 0; --i) {
                QRect const place = m_wallpapers.size() == 1 ? picture : QRect(picture.x() + i * 5, picture.y() + 8 - i * 4, picture.width() - 10, picture.height() - 8);
                painter.setRenderHint(QPainter::SmoothPixmapTransform);
                painter.drawPixmap(place, m_wallpapers[i]);
                if (m_wallpapers.size() > 1) {
                    painter.setPen(QColor(255, 255, 255, 190));
                    painter.drawRect(place.adjusted(0, 0, -1, -1));
                }
            }
        }
        QRect const window(5, 37, 62, 62);
        if (m_theme.glass != 0)
            DrawGlassPane(painter, window, m_theme.glass);
        else
            DrawPlainWindow(painter, window.topLeft(), m_theme.scheme);
        painter.setPen(palette().color(QPalette::WindowText));
        painter.drawText(QRect(4, 102, width() - 8, 20), Qt::AlignCenter, fontMetrics().elidedText(text(), Qt::ElideRight, width() - 8));
        if (isChecked()) {
            painter.setPen(QPen(Qt::black, 1, Qt::DotLine));
            painter.drawRect(rect().adjusted(1, 1, -3, -2));
        }
    }

private:
    WindowsTheme m_theme;
    QList<QPixmap> m_wallpapers;
};

// A large picture with a link and what is chosen now
class PartButton final : public QAbstractButton {
public:
    PartButton(QString const& name, QWidget* parent)
        : QAbstractButton(parent)
    {
        setText(name);
        setAccessibleName(name);
        setCursor(Qt::PointingHandCursor);
        setAttribute(Qt::WA_Hover);
        resize(136, 92);
    }
    void Set(QPixmap picture, QString value)
    {
        m_picture = std::move(picture);
        m_value = std::move(value);
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        auto const size = m_picture.deviceIndependentSize().toSize();
        painter.drawPixmap((width() - size.width()) / 2, 26 - size.height() / 2, m_picture);
        auto used = font();
        used.setUnderline(underMouse());
        painter.setFont(used);
        painter.setPen(underMouse() ? QColor(51, 153, 255) : QColor(0, 102, 204));
        painter.drawText(QRect(0, 54, width(), 18), Qt::AlignCenter, text());
        painter.setFont(font());
        painter.setPen(QColor(109, 109, 109));
        painter.drawText(QRect(0, 74, width(), 18), Qt::AlignCenter, fontMetrics().elidedText(m_value, Qt::ElideRight, width()));
    }

private:
    QPixmap m_picture;
    QString m_value;
};

class ThemePage final : public SettingsPage {
public:
    explicit ThemePage(QWidget* parent)
        : SettingsPage(parent)
        , m_area(new QScrollArea(this))
        , m_list(new QWidget)
    {
        AddTitle(tr("Change the visuals and sounds on your computer"), 23, 20);
        m_intro = AddText(tr("Click a theme to change the desktop background, window color, sounds, and screen saver all at once."), 23, 49, 560);
        m_list->setBackgroundRole(QPalette::Base);
        m_list->setAutoFillBackground(true);
        m_area->setWidget(m_list);
        m_area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_area->setAccessibleName(tr("Themes"));

        auto const run = [](QStringList command) {
            command[0].prepend(QCoreApplication::applicationDirPath() + QLatin1Char('/'));
            return [command] { Launcher::Run(command); };
        };
        auto const add = [&](QString const& name, std::function<void()> act) {
            auto* button = new PartButton(name, this);
            connect(button, &QAbstractButton::clicked, this, std::move(act));
            m_parts << button;
        };
        add(tr("Desktop Background"), [this] { Q_EMIT Chosen(QStringLiteral("DesktopBackground")); });
        add(tr("Window Color"), [this, classic = run({ QStringLiteral("DisplaySettings"), QStringLiteral("-t"), QStringLiteral("appearance") })] {
            if (ThemeWatcher::Instance().Current().HasGlass())
                Q_EMIT Chosen(QStringLiteral("WindowColor"));
            else
                classic();
        });
        add(tr("Sounds"), run({ QStringLiteral("SoundSettings"), QStringLiteral("sounds") }));
        add(tr("Screen Saver"), run({ QStringLiteral("DisplaySettings"), QStringLiteral("-t"), QStringLiteral("screensaver") }));
        ShowThemes();
        ShowParts();
        connect(&ThemeWatcher::Instance(), &ThemeWatcher::Changed, this, [this] {
            ShowParts();
            Mark();
        });
    }

private:
    struct Group {
        QLabel* heading;
        QWidget* rule;
        QList<ThemeButton*> buttons;
    };

    void ShowThemes()
    {
        for (auto const& group : std::as_const(m_groups)) {
            group.heading->deleteLater();
            group.rule->deleteLater();
            for (auto* button : group.buttons)
                button->deleteLater();
        }
        m_groups.clear();
        if (m_save)
            m_save->deleteLater();
        auto own = OwnThemes();
        auto const windows = WindowsThemes();
        auto now = ThemeNow(Settings());
        auto const isNow = [&](WindowsTheme const& theme) { return IsSame(theme, now); };
        // What is no theme yet can become one.
        bool const isUnsaved = std::ranges::none_of(own, isNow) && std::ranges::none_of(windows, isNow);
        if (isUnsaved) {
            now.name = tr("Unsaved Theme");
            now.own = -1;
            own.prepend(now);
        }
        QList<WindowsTheme> aero;
        QList<WindowsTheme> basic;
        for (auto const& theme : windows) {
            if (XdgPaths::FindResource("Schemes/" + theme.scheme.toStdString() + ".ini"))
                (theme.glass != 0 ? aero : basic) << theme;
        }
        for (auto const& [title, themes] : { std::pair { tr("My Themes (%1)"), own }, { tr("Aero Themes (%1)"), aero }, { tr("Basic and High Contrast Themes (%1)"), basic } }) {
            auto* label = new QLabel(title.arg(themes.size()), m_list);
            label->setForegroundRole(QPalette::Link);
            auto palette = label->palette();
            palette.setColor(QPalette::Link, QColor(30, 57, 145));
            label->setPalette(palette);
            label->adjustSize();
            Group group { label, new Rule(m_list), {} };
            for (auto const& theme : themes) {
                auto* button = new ThemeButton(theme, m_list);
                connect(button, &QAbstractButton::clicked, this, [this, theme] { Use(theme); });
                if (theme.own > 0) {
                    button->setContextMenuPolicy(Qt::ActionsContextMenu);
                    auto* remove = new QAction(tr("&Delete theme"), button);
                    connect(remove, &QAction::triggered, this, [this, number = theme.own] {
                        auto file = ConfigFile::Load(OwnThemesFile()).value_or(ConfigFile {});
                        auto const section = "Theme" + std::to_string(number);
                        for (auto const& key : file.Keys(section))
                            file.Remove(section, key);
                        file.Save(OwnThemesFile());
                        QTimer::singleShot(0, this, [this] { ShowThemes(); });
                    });
                    button->addAction(remove);
                }
                group.buttons << button;
            }
            m_groups << group;
        }
        m_save = new Link(tr("Save theme"), m_list);
        m_save->setVisible(isUnsaved);
        m_hasUnsaved = isUnsaved;
        connect(m_save, &QAbstractButton::clicked, this, &ThemePage::SaveTheme);
        Mark();
        Arrange();
        for (auto* child : m_list->findChildren<QWidget*>(Qt::FindDirectChildrenOnly)) {
            if (child != m_save || isUnsaved)
                child->show();
        }
    }

    // Which one is in use
    void Mark()
    {
        auto const now = ThemeNow(Settings());
        for (auto const& group : std::as_const(m_groups)) {
            for (auto* button : group.buttons) {
                button->setAutoExclusive(false);
                button->setChecked(IsSame(button->Shown(), now));
                button->setAutoExclusive(true);
            }
        }
    }

    void SaveTheme()
    {
        bool isGood = false;
        auto const name = QInputDialog::getText(this, tr("Save Theme As"), tr("Theme name:"), QLineEdit::Normal, tr("My theme"), &isGood).trimmed();
        if (!isGood || name.isEmpty())
            return;
        auto file = ConfigFile::Load(OwnThemesFile()).value_or(ConfigFile {});
        int number = 1;
        while (file.Get("Theme" + std::to_string(number), "Name"))
            ++number;
        auto const section = "Theme" + std::to_string(number);
        auto const now = ThemeNow(Settings());
        file.Set(section, "Name", name.toStdString());
        file.Set(section, "Wallpapers", Joined(now.wallpapers).toStdString());
        file.Set(section, "Glass", QString::number(now.glass, 16).toStdString());
        file.Set(section, "Scheme", now.scheme.toStdString());
        file.Set(section, "Sounds", now.sounds.toStdString());
        if (!file.Save(OwnThemesFile()))
            QMessageBox::warning(this, tr("Save Theme As"), tr("The theme could not be saved."));
        ShowThemes();
    }

    void ShowParts()
    {
        auto const settings = Settings();
        auto const now = ThemeNow(settings);
        auto const first = now.wallpapers.value(0);
        bool const isColor = first.startsWith(QLatin1Char('#'));
        auto back = isColor ? QPixmap() : SmallPicture(first, { 72, 48 });
        if (back.isNull()) {
            back = QPixmap(72, 48);
            back.fill(QColor(isColor ? first : QStringLiteral("#3a6ea5")));
        }
        auto const name = QFileInfo(first).completeBaseName();
        m_parts[0]->Set(back, now.wallpapers.size() > 1 ? tr("Slide Show") : isColor ? tr("Solid Color") : name == QLatin1String("img0") ? tr("Harmony") : name);

        QPixmap glass(48, 48);
        glass.fill(Qt::transparent);
        auto colorName = now.glass != 0 ? tr("Custom") : now.scheme;
        for (auto const& choice : s_sevenColors) {
            if (now.glass != 0 && (choice.color & 0xffffff) == (now.glass & 0xffffff))
                colorName = tr(choice.name);
        }
        {
            QPainter painter(&glass);
            if (now.glass != 0)
                DrawGlassPane(painter, glass.rect(), now.glass);
            else {
                painter.scale(glass.width() / 63.0, glass.height() / 63.0);
                DrawPlainWindow(painter, { 0, 0 }, now.scheme);
            }
        }
        m_parts[1]->Set(glass, colorName);
        auto const picture = [](char const* bitmap, char const* icon, char const* other) {
            auto const own = ImportedBitmap(bitmap);
            return own.isNull() ? QIcon::fromTheme(QLatin1String(icon), QIcon::fromTheme(QLatin1String(other))).pixmap(48, 48) : own;
        };
        m_parts[2]->Set(picture(now.sounds == QLatin1String("No Sounds") ? "ThemeNoSounds" : "ThemeSounds", "preferences-desktop-sound", "audio-speakers"), tr(now.sounds.toUtf8().constData()));
        m_parts[3]->Set(picture("ThemeNoSaver", "preferences-desktop-screensaver", "video-display"), tr("None"));
    }

    void Use(WindowsTheme const& theme)
    {
        auto settings = Settings();
        bool const isOtherLook = QString::fromStdString(ThemeWatcher::Instance().Current().Name()) != theme.scheme;
        QStringList wallpapers;
        for (auto const& name : theme.wallpapers) {
            if (auto const path = WallpaperPath(name); !path.isEmpty())
                wallpapers << path;
        }
        settings.Set("Theme", "Scheme", theme.scheme.toStdString());
        auto const first = wallpapers.value(0);
        if (first.startsWith(QLatin1Char('#'))) {
            settings.Set("Desktop", "Wallpaper", "");
            settings.Set("Desktop", "Color", first.toStdString());
        } else {
            settings.Set("Desktop", "Wallpaper", first.toStdString());
            settings.Set("Desktop", "WallpaperMode", "Fill");
        }
        if (wallpapers.size() > 1) {
            settings.Set("Desktop", "Slides", Joined(wallpapers).toStdString());
            settings.Set("Desktop", "SlideInterval", "1800"); // as in the files of the original
            settings.Set("Desktop", "Shuffle", "false");
        } else {
            settings.Remove("Desktop", "Slides");
        }
        if (theme.glass != 0) {
            settings.Set("Appearance", "GlassColor", QStringLiteral("#%1").arg(theme.glass, 8, 16, QLatin1Char('0')).toStdString());
            settings.Set("Appearance", "Transparency", "true");
        }
        if (auto const schemes = Sound::Schemes(); std::ranges::find(schemes, theme.sounds.toStdString()) != schemes.end())
            settings.Set("Sounds", "Scheme", theme.sounds.toStdString());
        // The pointer is busy for a moment, also over other windows of this program.
        QApplication::setOverrideCursor(Qt::WaitCursor);
        QTimer::singleShot(900, qApp, [] { QApplication::restoreOverrideCursor(); });
        if (isOtherLook) {
            ChangeBehindCover([settings, self = QPointer(this)] {
                Save(settings);
                ThemeWatcher::Instance().Reload();
                Sound::Play("ChangeTheme"); // that of the new theme
                if (self) {
                    self->Mark();
                    self->ShowParts();
                }
            });
        } else {
            Save(settings);
            ThemeWatcher::Instance().Reload();
            Sound::Play("ChangeTheme");
        }
        if (m_hasUnsaved && theme.own >= 0)
            QTimer::singleShot(0, this, [this] { ShowThemes(); });
        else
            Mark();
        ShowParts();
    }

    void Arrange()
    {
        int const wide = m_area->width() - 20;
        int const columns = std::max(1, (wide - 10) / 136);
        int y = 6;
        for (int number = 0; number < m_groups.size(); ++number) {
            auto const& group = m_groups[number];
            group.heading->move(11, y);
            group.rule->setGeometry(group.heading->geometry().right() + 5, y + 8, wide - group.heading->geometry().right() - 12, 1);
            y += 24;
            for (int i = 0; i < group.buttons.size(); ++i)
                group.buttons[i]->move(11 + i % columns * 136, y + i / columns * 128);
            y += (int(group.buttons.size()) + columns - 1) / columns * 128 + 8;
            if (number == 0 && m_hasUnsaved) {
                m_save->move(wide - m_save->width() - 12, y - 4);
                y += 20;
            }
        }
        m_list->resize(wide, y);
    }

    void resizeEvent(QResizeEvent* event) override
    {
        SettingsPage::resizeEvent(event);
        int const partsTop = height() - 104;
        m_intro->setGeometry(23, 49, width() - 40, m_intro->heightForWidth(width() - 40));
        int const top = m_intro->geometry().bottom() + 6;
        m_area->setGeometry(23, top, width() - 36, std::max(120, partsTop - 8 - top));
        Arrange();
        int const step = (width() - 36) / int(m_parts.size());
        for (int i = 0; i < m_parts.size(); ++i)
            m_parts[i]->move(23 + i * step + (step - m_parts[i]->width()) / 2, partsTop);
    }

    QLabel* m_intro;
    QScrollArea* m_area;
    QWidget* m_list;
    QList<Group> m_groups;
    QList<PartButton*> m_parts;
    QAbstractButton* m_save { nullptr };
    bool m_hasUnsaved { false };
};

// The power plans

class Points final : public QWidget {
public:
    Points(int count, QColor const& color, QWidget* parent)
        : QWidget(parent)
        , m_count(count)
        , m_color(color)
    {
        resize(count * 8, 8);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        for (int i = 0; i < m_count; ++i) {
            QRadialGradient light(QPointF(i * 8 + 3, 2.6), 5);
            light.setColorAt(0, m_color.lighter(170));
            light.setColorAt(1, m_color);
            painter.setBrush(light);
            painter.setPen(QPen(m_color.darker(130), 0.6));
            painter.drawEllipse(QRectF(i * 8 + 0.5, 0.5, 6.5, 6.5));
        }
    }

private:
    int m_count;
    QColor m_color;
};

// From dark to bright, with a sun at each end
class BrightnessSlider final : public QWidget {
public:
    BrightnessSlider(int width, QWidget* parent)
        : QWidget(parent)
        , slider(new QSlider(Qt::Horizontal, this))
    {
        setFixedSize(width, 30);
        slider->setGeometry(19, 1, width - 38, 28);
        slider->setRange(0, 100);
        slider->setPageStep(10);
        slider->setTickInterval(100);
        slider->setTickPosition(QSlider::TicksBelow);
        slider->setAccessibleName(QCoreApplication::translate("Vitre::PowerPage", "Change screen brightness"));
    }
    QSlider* const slider;

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        QIcon::fromTheme(QStringLiteral("vitre32-dim"), QIcon::fromTheme(QStringLiteral("weather-clear-night"))).paint(&painter, 0, 3, 16, 16);
        QIcon::fromTheme(QStringLiteral("vitre32-bright"), QIcon::fromTheme(QStringLiteral("weather-clear"))).paint(&painter, width() - 16, 3, 16, 16);
    }
};

class PowerPage final : public SettingsPage {
public:
    explicit PowerPage(QWidget* parent)
        : SettingsPage(parent)
    {
        bool const isSeven = XdgPaths::IsSince("7");
        m_hasBattery = m_battery.Current().isPresent;
        AddTitle(tr("Select a power plan"), 23, 20);
        m_intro = AddText(tr("Power plans can help you maximize your computer's performance or conserve energy. Make a plan active by selecting it, or choose a plan and customize it by changing its power settings."), 23, 46, 400);
        m_heading = AddText(m_hasBattery ? tr("Plans shown on the battery meter") : tr("Preferred plans"), 24, 0, 300);
        m_heading->setWordWrap(false);
        m_heading->adjustSize();
        m_rule = new Rule(this);
        m_plan = CurrentPowerPlan(Settings(), m_battery.Current().isInUse);
        auto* group = new QButtonGroup(this);
        for (int i = 0; i < int(std::size(PowerPlans)); ++i) {
            auto const& plan = PowerPlans[i];
            auto* button = new QRadioButton(isSeven && i == 0 ? tr("%1 (recommended)").arg(NameOf(plan)) : NameOf(plan), this);
            button->setChecked(i == m_plan);
            group->addButton(button);
            m_buttons << button;
            connect(button, &QRadioButton::clicked, this, [this, &plan, i] {
                auto settings = Settings();
                SetPowerPlan(settings, plan);
                Save(settings);
                m_plan = i;
                Arrange();
            });
            auto* change = AddLink(tr("Change plan settings"), 0, 0);
            connect(change, &QAbstractButton::clicked, this, [this] { Q_EMIT Chosen(QStringLiteral("PlanSettings")); });
            m_changes << change;
            if (isSeven) {
                m_texts << AddText(QCoreApplication::translate("PowerSchemes", plan.text), 0, 0, 380);
                continue;
            }
            for (auto const& [name, count, color] : { std::tuple { tr("Battery life:"), plan.batteryLife, QColor(66, 130, 214) }, { tr("Performance:"), plan.performance, QColor(140, 84, 190) } }) {
                auto* label = AddText(name, 0, 0, 90);
                label->setAlignment(Qt::AlignRight | Qt::AlignTop);
                m_details << label;
                m_details << new Points(count, color, this);
            }
        }
        m_more = AddLink({}, 24, 0);
        connect(m_more, &QAbstractButton::clicked, this, [this] {
            m_showsAll = !m_showsAll;
            Arrange();
        });
        // That of 7 hides the one that needs most.
        m_showsAll = !isSeven || m_plan == 2;
        if (!isSeven)
            return;
        // At the foot, once a screen answers that it can be changed
        m_light = new Brightness(this);
        m_lightRule = new Rule(this);
        m_lightText = AddText(tr("Screen brightness:"), 0, 0, 130);
        m_lightSlider = new BrightnessSlider(186, this);
        auto const show = [this] {
            for (QWidget* widget : { m_lightRule, static_cast<QWidget*>(m_lightText), static_cast<QWidget*>(m_lightSlider) })
                widget->setVisible(m_light->IsAvailable());
            QSignalBlocker const blocker(m_lightSlider->slider);
            if (!m_lightSlider->slider->isSliderDown())
                m_lightSlider->slider->setValue(m_light->Percent());
        };
        show();
        connect(m_light, &Brightness::Changed, this, show);
        connect(m_lightSlider->slider, &QSlider::valueChanged, m_light, &Brightness::Set);
        // It belongs to the plan from then on.
        auto const keep = [this] {
            auto settings = Settings();
            settings.Set("Power", m_battery.Current().isPresent && m_battery.Current().isInUse ? "BrightnessBattery" : "Brightness", std::to_string(m_lightSlider->slider->value()));
            Save(settings);
        };
        connect(m_lightSlider->slider, &QSlider::sliderReleased, this, keep);
        connect(m_lightSlider->slider, &QSlider::actionTriggered, this, keep, Qt::QueuedConnection);
    }
    int ContentHeight(int) const override { return XdgPaths::IsSince("7") ? 380 : 0; }

private:
    void resizeEvent(QResizeEvent* event) override
    {
        SettingsPage::resizeEvent(event);
        Arrange();
    }

    void Arrange()
    {
        bool const isSeven = XdgPaths::IsSince("7");
        int const wide = std::max(200, width() - 40);
        m_intro->setGeometry(23, 46, wide, m_intro->heightForWidth(wide));
        int y = m_intro->geometry().bottom() + 14;
        m_heading->move(24, y);
        m_rule->setGeometry(m_heading->geometry().right() + 6, y + 8, width() - 16 - m_heading->geometry().right() - 6, 1);
        y += isSeven ? 24 : 25;
        for (int i = 0; i < m_buttons.size(); ++i) {
            bool const isShown = m_showsAll || i < 2;
            auto used = font();
            used.setBold(isSeven && i == m_plan);
            m_buttons[i]->setFont(used);
            m_buttons[i]->adjustSize();
            m_buttons[i]->setVisible(isShown);
            m_changes[i]->setVisible(isShown);
            m_buttons[i]->move(44, y - 2);
            if (isSeven) {
                m_texts[i]->setVisible(isShown);
                m_texts[i]->setGeometry(54, y + 18, width() - 80, m_texts[i]->heightForWidth(width() - 80));
                m_changes[i]->move(std::max(m_buttons[i]->geometry().right() + 10, width() - 28 - m_changes[i]->width()), y);
            } else {
                m_changes[i]->move(55, y + 17);
                for (int row = 0; row < 2; ++row) {
                    m_details[4 * i + 2 * row]->move(306, y + row * 15);
                    m_details[4 * i + 2 * row + 1]->move(402, y + 4 + row * 15);
                }
            }
            if (isShown)
                y += isSeven ? 52 : 50;
        }
        m_more->setVisible(isSeven);
        m_more->setText(m_showsAll ? tr("Hide additional plans") : tr("Show additional plans"));
        m_more->resize(m_more->sizeHint());
        m_more->move(24, y);
        if (!m_light)
            return;
        m_lightRule->setGeometry(0, height() - 50, width(), 1);
        int const text = m_lightText->fontMetrics().horizontalAdvance(m_lightText->text());
        int const left = (width() - text - 6 - m_lightSlider->width()) / 2;
        m_lightText->move(left, height() - 38);
        m_lightSlider->move(left + text + 6, height() - 41);
    }

    Battery m_battery;
    Brightness* m_light { nullptr };
    QWidget* m_lightRule { nullptr };
    QLabel* m_lightText { nullptr };
    BrightnessSlider* m_lightSlider { nullptr };
    bool m_hasBattery { false };
    bool m_showsAll { true };
    int m_plan { 0 };
    QLabel* m_intro;
    QLabel* m_heading;
    QWidget* m_rule;
    QAbstractButton* m_more;
    QList<QRadioButton*> m_buttons;
    QList<QAbstractButton*> m_changes;
    QList<QLabel*> m_texts;
    QList<QWidget*> m_details;
};

// When the screen turns off and the computer sleeps

class PlanPage final : public SettingsPage {
public:
    explicit PlanPage(QWidget* parent)
        : SettingsPage(parent)
    {
        auto const settings = Settings();
        int const left = XdgPaths::IsSince("7") ? s_left : 110;
        Battery const battery;
        bool const hasBattery = battery.Current().isPresent;
        AddTitle(tr("Change settings for the plan: %1").arg(NameOf(PowerPlans[CurrentPowerPlan(settings, battery.Current().isInUse)])), left, 20);
        AddText(tr("Choose the sleep and display settings that you want your computer to use."), left, 46, 480);
        bool const isSeven = XdgPaths::IsSince("7");
        // Windows 7 has a picture before each row, and more space.
        int const texts = isSeven ? 24 : 0;
        int const first = isSeven ? left + 180 : 256;
        int const second = hasBattery ? first + 166 : first;
        int const step = isSeven ? 43 : 34;
        auto const head = [&](char const* icon, QString const& text, int x) {
            auto* picture = new QLabel(this);
            picture->setPixmap(QIcon::fromTheme(QLatin1String(icon), QIcon::fromTheme(QStringLiteral("battery"))).pixmap(32, 32));
            picture->setGeometry(x + 24, 76, 32, 32);
            AddText(text, x + 66, 84, 110);
        };
        if (hasBattery) {
            head("battery-full", tr("On battery"), first);
            head("power-plug", tr("Plugged in"), second);
        }
        int y = isSeven ? (hasBattery ? 124 : 92) : hasBattery ? 126 : 86;
        auto const name = [&](QString const& text, char const* icon) {
            QList<QWidget*> made { AddText(text, left + texts, y + 3, 145) };
            if (!isSeven)
                return made;
            auto* picture = new QLabel(this);
            picture->setPixmap(QIcon::fromTheme(QLatin1String(icon)).pixmap(16, 16));
            picture->setGeometry(left, y + 3, 16, 16);
            made << picture;
            return made;
        };
        auto const row = [&](QString const& text, char const* icon, char const* key, char const* batteryKey, int fallback) {
            name(text, icon);
            if (hasBattery)
                m_boxes << AddBox(first, y, batteryKey, settings.GetInt("Power", batteryKey).value_or(settings.GetInt("Power", key).value_or(fallback)));
            m_boxes << AddBox(second, y, key, settings.GetInt("Power", key).value_or(fallback));
            y += step;
        };
        // Only there on laptops in the original. Until it is chosen, it is half of the other.
        if (isSeven)
            row(tr("Dim the display:"), "vitre32-dim", "Dim", "DimBattery", settings.GetInt("Power", "ScreenOff").value_or(20) / 2);
        row(tr("Turn off the display:"), "vitre32-display-off", "ScreenOff", "ScreenOffBattery", 20);
        row(tr("Put the computer to sleep:"), "vitre32-sleep", "Suspend", "SuspendBattery", 0);
        if (isSeven) {
            m_light = new Brightness(this);
            m_lightRow = name(tr("Adjust plan brightness:"), "vitre32-bright");
            auto const add = [&](int x, char const* key) {
                auto* slider = new BrightnessSlider(150, this);
                slider->move(x, y);
                slider->slider->setProperty("key", QString::fromLatin1(key));
                if (auto const percent = settings.GetInt("Power", key))
                    slider->slider->setProperty("known", *percent);
                connect(slider->slider, &QSlider::valueChanged, this, [this, slider] {
                    slider->slider->setProperty("known", slider->slider->value());
                    m_accept->setEnabled(true);
                });
                m_lights << slider;
                m_lightRow << slider;
            };
            if (hasBattery)
                add(first, "BrightnessBattery");
            add(second, "Brightness");
            m_below = y;
            connect(m_light, &Brightness::Changed, this, &PlanPage::ShowLight);
        }
        auto* advanced = AddLink(tr("Change advanced power settings"), left, isSeven ? y : y + 24);
        connect(advanced, &QAbstractButton::clicked, this, [] { Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/Applets"), QStringLiteral("power") }); });
        AddFoot(tr("Save changes"));
        m_accept->setEnabled(false);
        if (!isSeven)
            return;
        m_links << advanced << AddLink(tr("Restore default settings for this plan"), left, y);
        connect(m_links.last(), &QAbstractButton::clicked, this, [this] {
            for (auto* box : std::as_const(m_boxes))
                box->setCurrentIndex(box->findData(box->property("key").toString().startsWith(QLatin1String("Suspend")) ? 0 : box->property("key").toString().startsWith(QLatin1String("Dim")) ? 10 : 20));
        });
        ShowLight();
    }

    bool HasPane() const override { return false; }
    bool IsCentered() const override { return XdgPaths::IsSince("7"); }

private:
    // The row is only there if a screen can be changed.
    void ShowLight()
    {
        bool const isAvailable = m_light->IsAvailable();
        for (auto* widget : std::as_const(m_lightRow))
            widget->setVisible(isAvailable);
        for (auto const* light : std::as_const(m_lights)) {
            QSignalBlocker const blocker(light->slider);
            auto const known = light->slider->property("known");
            light->slider->setValue(known.isValid() ? known.toInt() : m_light->Percent());
        }
        int const y = m_below + (isAvailable ? 72 : 17);
        m_links[0]->move(s_left, y);
        m_links[1]->move(s_left, y + 29);
        m_line = y + 61;
        m_accept->setGeometry(s_left + 396, m_line + 11, 101, 21);
        m_cancel->setGeometry(s_left + 505, m_line + 11, 74, 21);
        update();
    }

    // The buttons of this page follow the content.
    void resizeEvent(QResizeEvent* event) override
    {
        SettingsPage::resizeEvent(event);
        if (m_light)
            ShowLight();
    }
    void paintEvent(QPaintEvent* event) override
    {
        if (!m_light) {
            SettingsPage::paintEvent(event);
            return;
        }
        QPainter painter(this);
        painter.fillRect(rect(), IsClassic() ? ToQColor(ThemeWatcher::Instance().Current()[ColorRole::Window]) : QColor(Qt::white));
        PaintBands(painter, rect());
    }
    void PaintBands(QPainter& painter, QRect const& all) const override
    {
        if (m_light)
            painter.fillRect(all.x(), all.y() + m_line, all.width(), 1, QColor(204, 204, 204));
        else
            SettingsPage::PaintBands(painter, all);
    }
    static constexpr int s_left = 102;

    QComboBox* AddBox(int x, int y, char const* key, int minutes)
    {
        auto* box = new QComboBox(this);
        box->setGeometry(x, y, 150, 23);
        box->setProperty("key", QString::fromLatin1(key));
        QList<int> times { 1, 2, 3, 5, 10, 15, 20, 25, 30, 45, 60, 120, 180, 240, 300, 0 };
        if (!times.contains(minutes))
            times.insert(std::ranges::find_if(times, [&](int time) { return time == 0 || time > minutes; }), minutes);
        for (int const time : times)
            box->addItem(time == 0 ? tr("Never") : time == 1 ? tr("1 minute") : time < 60 || time % 60 ? tr("%1 minutes").arg(time) : time == 60 ? tr("1 hour") : tr("%1 hours").arg(time / 60), time);
        box->setCurrentIndex(int(times.indexOf(minutes)));
        connect(box, &QComboBox::currentIndexChanged, this, [this] { m_accept->setEnabled(true); });
        return box;
    }

    void Accept() override
    {
        auto settings = Settings();
        for (auto const* box : std::as_const(m_boxes))
            settings.Set("Power", box->property("key").toString().toStdString(), std::to_string(box->currentData().toInt()));
        for (auto const* light : std::as_const(m_lights)) {
            if (light->slider->property("known").isValid())
                settings.Set("Power", light->slider->property("key").toString().toStdString(), std::to_string(light->slider->property("known").toInt()));
        }
        // The taskbar only changes it as the plug comes or goes.
        if (Battery const battery; !m_lights.isEmpty() && m_light->IsAvailable()) {
            auto const* now = battery.Current().isPresent && battery.Current().isInUse ? m_lights.first() : m_lights.last();
            if (now->slider->property("known").isValid())
                m_light->Set(now->slider->value());
        }
        Save(settings);
        SettingsPage::Accept();
    }

    QList<QComboBox*> m_boxes;
    Brightness* m_light { nullptr };
    QList<BrightnessSlider*> m_lights;
    QList<QWidget*> m_lightRow;
    QList<QAbstractButton*> m_links;
    int m_below { 0 };
    int m_line { 0 };
};

// The login screen, which all users share

class LoginPage final : public SettingsPage {
public:
    explicit LoginPage(QWidget* parent)
        : SettingsPage(parent)
        , m_shared(ConfigFile::Load(Import::LoginSettings).value_or(ConfigFile {}))
    {
        AddTitle(tr("Change how the login screen looks"), 96, 20);
        AddText(tr("All users of this computer see it, so saving needs the password of an administrator."), 96, 46, 560);
        m_preview = new QLabel(this);
        m_preview->setGeometry(96, 78, 240, 150);
        m_preview->setFrameStyle(int(QFrame::Box) | int(QFrame::Plain));
        m_preview->setAccessibleName(tr("Preview"));

        AddText(tr("Version:"), 360, 80, 100);
        m_edition = new QComboBox(this);
        m_edition->setAccessibleName(tr("Version"));
        m_edition->setGeometry(360, 99, 190, 23);
        for (auto const* edition : { "2000", "XP", "Vista", "7" }) {
            if (XdgPaths::FindImport(edition))
                m_edition->addItem(QStringLiteral("Windows %1").arg(QLatin1String(edition)), QLatin1String(edition));
        }
        auto const current = QString::fromStdString(m_shared.Get("Shell", "Edition").value_or(XdgPaths::Edition()));
        if (m_edition->findData(current) < 0)
            m_edition->addItem(QStringLiteral("Windows %1").arg(current), current);
        m_edition->setCurrentIndex(m_edition->findData(current));

        m_orb = new QCheckBox(tr("Show the startup &animation"), this);
        m_orb->move(360, 134);
        m_orb->adjustSize();
        m_orbNote = AddText({}, 378, 154, 300, true);
        m_bootNote = AddText(tr("The files of this version were copied by an older version of Vitre32 and lack its boot screen. Setup can take them from the ISO again."), 360, 180, 300, true);

        AddText(tr("Background:"), 96, 246, 200);
        m_own = new QRadioButton(tr("That of &Windows"), this);
        m_own->move(96, 266);
        m_own->adjustSize();
        m_picked = new QRadioButton(tr("A &picture:"), this);
        m_picked->move(96, 290);
        m_picked->adjustSize();
        m_file = AddText({}, m_picked->geometry().right() + 8, 292, 260, true);
        m_browse = new QPushButton(tr("&Browse..."), this);
        m_browse->setGeometry(116, 316, 90, 23);
        auto const picture = QString::fromStdString(m_shared.Get("Login", "Background").value_or(""));
        (picture.isEmpty() ? m_own : m_picked)->setChecked(true);
        if (!picture.isEmpty())
            m_picture = QImage(picture);

        AddFoot(tr("Save changes"));
        if (!QFileInfo::exists(QString::fromLatin1(Import::LoginSettings))) {
            AddText(tr("The login screen of Vitre32 is not in use. \"vitre32 login-screen on\" in a terminal turns it on."), 96, 356, 560);
            m_isMissing = true;
        }
        UpdateOrb(true);
        connect(m_edition, &QComboBox::currentIndexChanged, this, [this] {
            UpdateOrb(true);
            Change();
        });
        connect(m_orb, &QCheckBox::clicked, this, [this] { Change(); });
        connect(m_own, &QRadioButton::toggled, this, [this] { Change(); });
        connect(m_picked, &QRadioButton::clicked, this, [this] {
            if (m_picture.isNull())
                Browse();
        });
        connect(m_browse, &QPushButton::clicked, this, [this] { Browse(); });
        ShowPreview();
        m_accept->setEnabled(false);
    }

    bool HasPane() const override { return false; }
    bool IsCentered() const override { return XdgPaths::IsSince("7"); }

private:
    QString Edition() const { return m_edition->currentData().toString(); }

    void UpdateOrb(bool isNew)
    {
        bool const isPossible = Edition() == QLatin1String("Vista") || Edition() == QLatin1String("7");
        m_orb->setEnabled(isPossible);
        auto const before = Edition().toStdString() == m_shared.Get("Shell", "Edition").value_or("") ? m_shared.GetBool("Login", "ShowOrb") : std::nullopt;
        if (isNew)
            m_orb->setChecked(isPossible && before.value_or(Edition() == QLatin1String("Vista")));
        auto const import = XdgPaths::FindImport(Edition().toStdString());
        m_bootNote->setVisible(import && !Import::HasBootScreen(*import));
        m_orbNote->setText(isPossible ? tr("Once after the computer was turned on") : tr("Only since Windows Vista"));
        // The older ones have a window, or a design of their own.
        m_own->setEnabled(isPossible);
        m_picked->setEnabled(isPossible);
        m_browse->setEnabled(isPossible);
    }

    void Change()
    {
        m_accept->setEnabled(!m_isMissing);
        ShowPreview();
    }

    void Browse()
    {
        auto const path = QFileDialog::getOpenFileName(this, tr("Browse"), {}, tr("Pictures (*.png *.jpg *.jpeg *.bmp *.webp)"));
        QImageReader reader(path);
        reader.setAutoTransform(true);
        auto const picture = path.isEmpty() ? QImage() : reader.read();
        if (picture.isNull()) {
            if (!path.isEmpty())
                QMessageBox::warning(this, tr("Login Screen"), tr("\"%1\" can't be read as a picture.").arg(QFileInfo(path).fileName()));
            if (m_picture.isNull())
                m_own->setChecked(true);
            return;
        }
        m_picture = picture;
        m_isNewPicture = true;
        m_file->setText(QFileInfo(path).fileName());
        m_picked->setChecked(true);
        Change();
    }

    void ShowPreview()
    {
        QSize const size = m_preview->size() - QSize(2, 2);
        QImage picture;
        bool const hasOwn = Edition() == QLatin1String("Vista") || Edition() == QLatin1String("7");
        if (hasOwn && m_picked->isChecked()) {
            picture = m_picture;
        } else if (auto const import = XdgPaths::FindImport(Edition().toStdString()); import && hasOwn) {
            picture = QImage(QString::fromStdString((*import / "Bitmaps/Logon1920x1200.jpg").string()));
        }
        if (picture.isNull()) {
            picture = QImage(size, QImage::Format_RGB32);
            picture.fill(Edition() == QLatin1String("XP") ? QColor(90, 126, 220) : QColor(58, 110, 165));
        }
        m_preview->setPixmap(QPixmap::fromImage(picture.scaled(size, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation).copy(QRect({}, size))));
    }

    // Everything is prepared as the user. Root only copies it.
    void Accept() override
    {
        QTemporaryDir directory;
        auto settings = Settings();
        settings.Set("Login", "Edition", Edition().toStdString());
        if (m_orb->isEnabled())
            settings.Set("Login", "ShowOrb", m_orb->isChecked() ? "true" : "false");
        bool const hasPicture = m_picked->isChecked() && m_picked->isEnabled() && !m_picture.isNull();
        if (!hasPicture)
            settings.Set("Login", "Background", "");
        auto const file = directory.filePath(QStringLiteral("Settings.ini"));
        if (!directory.isValid() || !settings.Save(file.toStdString())) {
            QMessageBox::warning(this, tr("Login Screen"), tr("The settings could not be saved."));
            return;
        }
        QStringList command { QCoreApplication::applicationDirPath() + QStringLiteral("/ImportWindows") };
        // The login screen can't read what the user has imported, so it has a copy,
        // which may be missing or from an older version.
        auto const mine = XdgPaths::FindImport(Edition().toStdString());
        auto const shared = std::filesystem::path("/usr/local/share/Vitre32/Windows") / Edition().toStdString();
        std::error_code missing;
        if (mine && *mine != shared && (!std::filesystem::exists(shared / "Manifest.ini", missing) || Import::IsNewer(*mine, shared)))
            command << QStringLiteral("--share") << QString::fromStdString(mine->string()) << file;
        else
            command << QStringLiteral("--share-settings") << file;
        if (hasPicture && m_isNewPicture) {
            auto const picture = directory.filePath(QStringLiteral("Background.jpg"));
            QSize const most(3840, 2400);
            auto const smaller = m_picture.width() > most.width() || m_picture.height() > most.height() ? m_picture.scaled(most, Qt::KeepAspectRatio, Qt::SmoothTransformation) : m_picture;
            if (!smaller.convertToFormat(QImage::Format_RGB32).save(picture, "JPG", 93)) {
                QMessageBox::warning(this, tr("Login Screen"), tr("The picture could not be saved."));
                return;
            }
            command << picture;
        }
        if (RootDialog::Run(this, tr("Login Screen"), tr("change the login screen"), command))
            SettingsPage::Accept();
    }

    ConfigFile m_shared;
    QLabel* m_preview;
    QComboBox* m_edition;
    QCheckBox* m_orb;
    QLabel* m_orbNote;
    QLabel* m_bootNote;
    QRadioButton* m_own;
    QRadioButton* m_picked;
    QLabel* m_file;
    QPushButton* m_browse;
    QImage m_picture;
    bool m_isNewPicture { false };
    bool m_isMissing { false };
};

// What is to be seen before that. In the versions before Vista, Applets has it.

class BootPage final : public SettingsPage {
public:
    explicit BootPage(QWidget* parent)
        : SettingsPage(parent)
        , m_now(BootSettings::Read())
    {
        AddTitle(tr("Change what is shown while the computer starts"), 96, 20);
        AddText(tr("All users of this computer see it, so saving needs the password of an administrator."), 96, 46, 560);
        auto* frame = new QFrame(this);
        frame->setFrameStyle(int(QFrame::Box) | int(QFrame::Plain));
        frame->setGeometry(96, 78, 258, 146);
        m_preview = new BootPreview(BootSettings::EditionOf(m_now.version), frame);
        m_preview->setGeometry(1, 1, 256, 144);
        AddText(tr("Version:"), 372, 80, 100);
        m_version = new QComboBox(this);
        m_version->setAccessibleName(tr("Version"));
        m_version->setGeometry(372, 99, 240, 23);
        m_now.Fill(*m_version);
        connect(m_version, &QComboBox::currentIndexChanged, this, [this] {
            m_preview->SetEdition(BootSettings::EditionOf(m_version->currentData().toString()));
            Compare();
        });
        auto* link = AddLink(tr("Change the login screen"), 372, 132);
        connect(link, &QAbstractButton::clicked, this, [this] { Q_EMIT Chosen(QStringLiteral("LoginScreen")); });

        auto const add = [&](QString const& text, int y, bool isPossible) {
            auto* box = new QCheckBox(text, this);
            box->move(96, y);
            box->adjustSize();
            box->setEnabled(isPossible);
            connect(box, &QCheckBox::clicked, this, [this] {
                m_preview->SetIsOn(m_show->isChecked());
                Compare();
            });
            return box;
        };
        m_show = add(tr("&Show the boot screen"), 242, m_now.hasLogin);
        AddText(tr("Turning it on or off can take a minute."), 114, 262, 500, true);
        m_hide = add(tr("&Hide the messages of the kernel before it"), 288, m_now.canHide);
        AddText(tr("This adds the option \"quiet\" to the settings of the boot loader."), 114, 308, 500, true);
        if (auto const problem = m_now.Problem(); !problem.isEmpty())
            AddText(problem, 96, 338, 560);
        m_show->setChecked(m_now.isOn);
        m_version->setEnabled(m_now.isOn);
        m_hide->setChecked(m_now.isQuiet);
        m_preview->SetIsOn(m_now.isOn);
        AddFoot(tr("Save changes"));
        m_accept->setEnabled(m_now.CanRenew());
    }

    bool HasPane() const override { return false; }
    bool IsCentered() const override { return XdgPaths::IsSince("7"); }

private:
    void Accept() override
    {
        if (RootDialog::Run(this, tr("Boot Screen"), tr("change what is shown while the computer starts"), Command())) {
            SettingsPage::Accept();
            return;
        }
        // Half of it may have been done.
        m_now = BootSettings::Read();
        Compare();
    }

    QStringList Command() const { return m_now.CommandFor(m_show->isChecked(), m_hide->isChecked(), m_version->currentData().toString()); }
    void Compare()
    {
        m_version->setEnabled(m_show->isChecked());
        m_accept->setEnabled(!Command().isEmpty());
    }

    BootSettings m_now;
    BootPreview* m_preview;
    QComboBox* m_version;
    QCheckBox* m_show;
    QCheckBox* m_hide;
};

}

SettingsPage* SettingsPage::Make(QString const& page, QWidget* parent)
{
    if (page == QLatin1String("Personalization") && XdgPaths::IsSince("7") && !IsClassic())
        return new ThemePage(parent);
    if (page == QLatin1String("WindowColor"))
        return new ColorPage(parent);
    if (page == QLatin1String("PowerOptions"))
        return new PowerPage(parent);
    if (page == QLatin1String("PlanSettings"))
        return new PlanPage(parent);
    if (page == QLatin1String("LoginScreen"))
        return new LoginPage(parent);
    if (page == QLatin1String("BootScreen"))
        return new BootPage(parent);
    if (auto* made = MakeDefaultsPage(page, parent))
        return made;
    if (auto* made = MakeBackupPage(page, parent))
        return made;
    if (auto* made = MakeAccountPage(page, parent))
        return made;
    if (XdgPaths::IsSince("7")) {
        for (auto* make : { &MakeActionPage, &MakeDisplayPage, &MakeAccessPage, &MakePlacePage, &MakeFontPage }) {
            if (auto* made = make(page, parent))
                return made;
        }
    }
    return nullptr;
}

}
