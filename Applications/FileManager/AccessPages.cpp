// SPDX-License-Identifier: BSD-2-Clause
// The Ease of Access Center of Windows 7, with what this desktop can do
#include "SettingsPages.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/Launcher.h>

#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QLabel>
#include <QLocale>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QStandardPaths>

#include <algorithm>

namespace Vitre {

namespace {

// Of what other programs can do, the first one that is there
QStringList FindTool(std::initializer_list<char const*> commands)
{
    for (auto const* command : commands) {
        auto const parts = QString::fromLatin1(command).split(QLatin1Char(' '));
        if (!QStandardPaths::findExecutable(parts.first()).isEmpty())
            return parts;
    }
    return {};
}

// A large picture and text that start something
class ToolButton final : public QAbstractButton {
public:
    ToolButton(char const* icon, QString const& name, QWidget* parent)
        : QAbstractButton(parent)
    {
        setText(name);
        setIcon(QIcon::fromTheme(QLatin1String(icon), QIcon::fromTheme(QStringLiteral("preferences-desktop-accessibility"))));
        setAccessibleName(name);
        setCursor(Qt::PointingHandCursor);
        setAttribute(Qt::WA_Hover);
        resize(230, 28);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        icon().paint(&painter, 0, 2, 24, 24);
        auto large = font();
        large.setPixelSize(16);
        large.setUnderline(underMouse());
        painter.setFont(large);
        painter.setPen(palette().color(isEnabled() ? QPalette::Active : QPalette::Disabled, QPalette::WindowText));
        painter.drawText(rect().adjusted(34, 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter, text());
    }
};

class CenterPage final : public SettingsPage {
public:
    explicit CenterPage(QWidget* parent)
        : SettingsPage(parent)
    {
        AddTitle(tr("Make your computer easier to use"), 23, 20);
        auto large = font();
        large.setPixelSize(16);
        auto* quick = AddText(tr("Quick access to common tools"), 43, 56, 400);
        quick->setFont(large);
        quick->setWordWrap(false);
        quick->adjustSize();
        AddText(tr("You can use the tools in this section to help you get started."), 43, 82, 480);
        auto const tool = [&](char const* icon, QString const& name, QString const& what, QStringList const& command, int x, int y) {
            auto* button = new ToolButton(icon, name, this);
            button->move(x, y);
            connect(button, &QAbstractButton::clicked, this, [this, command, what] {
                if (command.isEmpty())
                    QMessageBox::information(this, tr("Ease of Access Center"), tr("No program for this is installed. %1").arg(what));
                else
                    Launcher::Run(command);
            });
        };
        tool("access-magnify", tr("Start Magnifier"), QString(), QStringList { QCoreApplication::applicationDirPath() + QStringLiteral("/Applets"), QStringLiteral("magnifier") }, 48, 122);
        tool("access-speak", tr("Start Narrator"), tr("Orca is one."), FindTool({ "orca" }), 310, 122);
        tool("access-screen-keyboard", tr("Start On-Screen Keyboard"), tr("Onboard and wvkbd are such programs."), FindTool({ "wvkbd-mobintl", "onboard", "squeekboard" }), 48, 153);
        auto* contrast = new ToolButton("access-high-contrast", tr("Set up High Contrast"), this);
        contrast->move(310, 153);
        connect(contrast, &QAbstractButton::clicked, this, [this] { Q_EMIT Chosen(QStringLiteral("EaseOfAccessSee")); });

        auto* explore = AddTitle(tr("Explore all settings"), 23, 214);
        explore->adjustSize();
        AddText(tr("When you select these settings, they will automatically start each time you log on."), 23, 236, 520);
        int y = 262;
        auto const entry = [&](char const* icon, QString const& name, QString const& text, char const* page) {
            auto* picture = new QLabel(this);
            picture->setPixmap(QIcon::fromTheme(QLatin1String(icon), QIcon::fromTheme(QStringLiteral("preferences-desktop-accessibility"))).pixmap(32, 32));
            picture->setGeometry(33, y, 32, 32);
            auto* link = AddLink(name, 75, y);
            AddText(text, 75, y + 19, 420);
            connect(link, &QAbstractButton::clicked, this, [this, page] {
                if (qstrcmp(page, "sounds") == 0)
                    Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/SoundSettings"), QStringLiteral("sounds") });
                else
                    Q_EMIT Chosen(QLatin1String(page));
            });
            y += 49;
        };
        entry("access-magnifier", tr("Make the computer easier to see"), tr("Optimize visual display"), "EaseOfAccessSee");
        entry("access-mouse", tr("Make the mouse easier to use"), tr("Adjust settings for the mouse or other pointing devices"), "EaseOfAccessMouse");
        entry("access-keyboard", tr("Make the keyboard easier to use"), tr("Adjust settings for the keyboard"), "EaseOfAccessKeyboard");
        entry("access-sounds", tr("Use text or visual alternatives for sounds"), tr("Choose which sounds are heard"), "sounds");
        m_height = y + 10;
    }
    int ContentHeight(int) const override { return m_height; }

private:
    void paintEvent(QPaintEvent* event) override
    {
        SettingsPage::paintEvent(event);
        QPainter painter(this);
        QRect const box(23, 48, std::max(300, width() - 46), 144);
        QLinearGradient light(box.topLeft(), box.topRight());
        light.setColorAt(0, QColor(222, 225, 230));
        light.setColorAt(1, Qt::white);
        painter.fillRect(box.x(), box.y(), box.width(), 64, light);
        painter.setPen(QColor(204, 204, 204));
        painter.drawRect(box.adjusted(0, 0, -1, -1));
        painter.fillRect(box.x(), box.y() + 64, box.width(), 1, QColor(204, 204, 204));
    }
    int m_height { 0 };
};

static constexpr char const* s_section = "Accessibility";

// Pages with boxes, whose changes count with OK
class BoxesPage : public SettingsPage {
public:
    BoxesPage(QString const& title, QWidget* parent)
        : SettingsPage(parent)
        , m_now(Settings())
    {
        AddTitle(title, 93, 20);
        AddText(tr("When you select these settings, they will automatically start each time you log on."), 93, 42, 560);
    }
    bool HasPane() const override { return false; }
    int ContentHeight(int) const override { return m_y + 70; }

protected:
    void Heading(QString const& text)
    {
        m_y += 12;
        AddHeading(text, 93, m_y, 560);
        m_y += 24;
    }
    QCheckBox* Box(QString const& text, bool isOn, QString const& more = {})
    {
        auto* box = new QCheckBox(text, this);
        box->setChecked(isOn);
        box->move(118, m_y);
        box->adjustSize();
        connect(box, &QCheckBox::clicked, this, [this] { m_apply->setEnabled(true); });
        m_y += 24;
        if (!more.isEmpty()) {
            auto* label = AddText(more, 135, m_y, 500);
            m_y += label->height() + 10;
        }
        return box;
    }
    QComboBox* Choice(QString const& text)
    {
        auto* label = AddText(text, 135, m_y + 3, 250);
        auto* box = new QComboBox(this);
        box->setGeometry(390, m_y, 200, 23);
        box->setAccessibleName(label->text());
        connect(box, &QComboBox::activated, this, [this] { m_apply->setEnabled(true); });
        m_y += 34;
        return box;
    }
    void Link(QString const& text, std::function<void()> act)
    {
        connect(AddLink(text, 118, m_y), &QAbstractButton::clicked, this, std::move(act));
        m_y += 26;
    }
    virtual void Write(ConfigFile&) = 0;
    void Accept() override
    {
        Apply();
        SettingsPage::Accept();
    }
    void Apply() override
    {
        auto settings = Settings();
        Write(settings);
        Save(settings);
        m_apply->setEnabled(false);
    }

    ConfigFile m_now;
    int m_y { 62 };
};

class SeePage final : public BoxesPage {
public:
    explicit SeePage(QWidget* parent)
        : BoxesPage(tr("Make the computer easier to see"), parent)
    {
        auto const current = QString::fromStdString(m_now.Get("Theme", "Scheme").value_or(""));
        Heading(tr("High Contrast"));
        m_contrast = Box(tr("Turn on High Contrast"), current.startsWith(QLatin1String("High Contrast")));
        m_scheme = Choice(tr("High contrast theme:"));
        for (auto const* name : { "High Contrast #1", "High Contrast #2", "High Contrast Black", "High Contrast White" }) {
            if (XdgPaths::FindResource(std::string("Schemes/") + name + ".ini"))
                m_scheme->addItem(QString::fromLatin1(name));
        }
        m_scheme->setCurrentText(m_contrast->isChecked() ? current : QString::fromStdString(m_now.Get(s_section, "HighContrast").value_or("High Contrast Black")));
        m_contrast->setEnabled(m_scheme->count() > 0);
        Heading(tr("Make things on the screen larger"));
        Link(tr("Change the size of text and icons"), [this] { Q_EMIT Chosen(QStringLiteral("Display")); });
        Heading(tr("Make things on the screen easier to see"));
        m_blink = Choice(tr("Blinking cursor:"));
        for (auto const& [name, time] : { std::pair { tr("Slow"), 1200 }, { tr("Medium"), 1060 }, { tr("Fast"), 500 }, { tr("Does not blink"), 0 } })
            m_blink->addItem(name, time);
        m_blink->setCurrentIndex(std::max(0, m_blink->findData(m_now.GetInt("Keyboard", "CursorBlink").value_or(1060))));
        m_animations = Box(tr("Turn off all unnecessary animations (when possible)"), !m_now.GetBool("Appearance", "AnimateWindows").value_or(true));
        AddFoot(tr("OK"), true);
    }

private:
    void Write(ConfigFile& settings) override
    {
        auto const current = settings.Get("Theme", "Scheme").value_or("");
        bool const isOn = current.starts_with("High Contrast");
        settings.Set(s_section, "HighContrast", m_scheme->currentText().toStdString());
        if (m_contrast->isChecked()) {
            if (!isOn)
                settings.Set(s_section, "SchemeBefore", current); // to go back to
            settings.Set("Theme", "Scheme", m_scheme->currentText().toStdString());
        } else if (isOn) {
            auto const before = settings.Get(s_section, "SchemeBefore").value_or("");
            before.empty() ? settings.Remove("Theme", "Scheme") : settings.Set("Theme", "Scheme", before);
        }
        settings.Set("Keyboard", "CursorBlink", std::to_string(m_blink->currentData().toInt()));
        settings.Set("Appearance", "AnimateWindows", m_animations->isChecked() ? "false" : "true");
    }
    QCheckBox* m_contrast;
    QComboBox* m_scheme;
    QComboBox* m_blink;
    QCheckBox* m_animations;
};

class MousePage final : public BoxesPage {
public:
    explicit MousePage(QWidget* parent)
        : BoxesPage(tr("Make the mouse easier to use"), parent)
    {
        Heading(tr("Mouse pointers"));
        Link(tr("Change the look of mouse pointers"), [] { Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/MouseSettings"), QStringLiteral("pointers") }); });
        Heading(tr("Control the mouse with the keyboard"));
        m_keys = Box(tr("Turn on Mouse Keys"), m_now.GetBool(s_section, "MouseKeys").value_or(false), tr("Use the numeric keypad to move the mouse around the screen."));
        m_speed = Choice(tr("Top speed:"));
        for (auto const& [name, speed] : { std::pair { tr("Slow"), 2 }, { tr("Medium"), 5 }, { tr("Fast"), 10 } })
            m_speed->addItem(name, speed);
        m_speed->setCurrentIndex(std::max(0, m_speed->findData(m_now.GetInt(s_section, "MouseKeysSpeed").value_or(5))));
        Heading(tr("Make it easier to manage windows"));
        m_snap = Box(tr("Prevent windows from being automatically arranged when moved to the edge of the screen"), !m_now.GetBool("Appearance", "SnapWindows").value_or(true));
        AddFoot(tr("OK"), true);
    }

private:
    void Write(ConfigFile& settings) override
    {
        settings.Set(s_section, "MouseKeys", m_keys->isChecked() ? "true" : "false");
        settings.Set(s_section, "MouseKeysSpeed", std::to_string(m_speed->currentData().toInt()));
        settings.Set("Appearance", "SnapWindows", m_snap->isChecked() ? "false" : "true");
    }
    QCheckBox* m_keys;
    QComboBox* m_speed;
    QCheckBox* m_snap;
};

class KeyboardPage final : public BoxesPage {
public:
    explicit KeyboardPage(QWidget* parent)
        : BoxesPage(tr("Make the keyboard easier to use"), parent)
    {
        Heading(tr("Make it easier to type"));
        m_sticky = Box(tr("Turn on Sticky Keys"), m_now.GetBool(s_section, "StickyKeys").value_or(false), tr("Press keyboard shortcuts (such as CTRL+ALT+DEL) one key at a time."));
        m_toggle = Box(tr("Turn on Toggle Keys"), m_now.GetBool(s_section, "ToggleKeys").value_or(false), tr("Hear a tone when you press CAPS LOCK or NUM LOCK."));
        int const bounce = m_now.GetInt(s_section, "BounceTime").value_or(0);
        m_filter = Box(tr("Turn on Filter Keys"), bounce > 0, tr("Ignore or slow down brief or repeated keystrokes."));
        m_time = Choice(tr("Ignore repeats faster than:"));
        for (int const time : { 200, 300, 500, 700, 1000, 1500, 2000 })
            m_time->addItem(tr("%1 seconds").arg(QLocale().toString(time / 1000.0, 'f', 1)), time);
        m_time->setCurrentIndex(std::max(0, m_time->findData(bounce > 0 ? bounce : 500)));
        Heading(tr("See also"));
        Link(tr("Keyboard settings"), [] { Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/Applets"), QStringLiteral("keyboard") }); });
        AddFoot(tr("OK"), true);
    }

private:
    void Write(ConfigFile& settings) override
    {
        settings.Set(s_section, "StickyKeys", m_sticky->isChecked() ? "true" : "false");
        settings.Set(s_section, "ToggleKeys", m_toggle->isChecked() ? "true" : "false");
        settings.Set(s_section, "BounceTime", std::to_string(m_filter->isChecked() ? m_time->currentData().toInt() : 0));
    }
    QCheckBox* m_sticky;
    QCheckBox* m_toggle;
    QCheckBox* m_filter;
    QComboBox* m_time;
};

}

SettingsPage* MakeAccessPage(QString const& page, QWidget* parent)
{
    if (page == QLatin1String("EaseOfAccess"))
        return new CenterPage(parent);
    if (page == QLatin1String("EaseOfAccessSee"))
        return new SeePage(parent);
    if (page == QLatin1String("EaseOfAccessMouse"))
        return new MousePage(parent);
    if (page == QLatin1String("EaseOfAccessKeyboard"))
        return new KeyboardPage(parent);
    return nullptr;
}

}
