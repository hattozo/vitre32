// SPDX-License-Identifier: BSD-2-Clause
#include "Widgets.h"

#include <LibVitreCore/XdgPaths.h>

#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QGroupBox>

namespace Vitre {

namespace {

constexpr char const* s_section = "Accessibility";

// A box with one feature, as all of these pages have them.
struct Feature {
    QCheckBox* use;
    QPushButton* settings;
};
Feature AddFeature(SettingsTab* page, int number, QString const& title, char const* icon, QString const& text, QString const& use)
{
    int const y = 14 + number * 96;
    (new QGroupBox(title, page))->setGeometry(13, y, 319, 84);
    Picture(page, icon, 23, y + 22);
    Text(page, text, 62, y + 22, 262, 28);
    auto* box = new QCheckBox(use, page);
    box->setGeometry(62, y + 59, 170, 17);
    auto* settings = Button(page, SettingsTab::tr("Settings..."), 244, y + 55);
    settings->setAccessibleName(SettingsTab::tr("Settings of %1").arg(title));
    QObject::connect(box, &QCheckBox::clicked, page, &SettingsTab::Modified);
    return { box, settings };
}

// Asks for one value. True if it was changed.
bool AskForChoice(QWidget* parent, QString const& title, QString const& text, QComboBox& choices)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(title);
    dialog.setFixedSize(300, 122);
    Text(&dialog, text, 11, 11, 278, 30);
    choices.setParent(&dialog);
    choices.setGeometry(11, 46, 278, 21);
    choices.show();
    int const before = choices.currentIndex();
    auto* ok = Button(&dialog, SettingsTab::tr("OK"), 133, 88);
    ok->setDefault(true);
    auto* cancel = Button(&dialog, SettingsTab::tr("Cancel"), 214, 88);
    QObject::connect(ok, &QPushButton::clicked, &dialog, &QDialog::accept);
    QObject::connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
    bool const accepted = dialog.exec() == QDialog::Accepted;
    choices.setParent(nullptr);
    return accepted && choices.currentIndex() != before;
}

class KeysTab final : public SettingsTab {
    Q_OBJECT
public:
    KeysTab()
    {
        auto const sticky = AddFeature(this, 0, tr("StickyKeys"), "accessibility-sticky-keys", tr("Use StickyKeys if you want to use Shift, Ctrl, or Alt key by pressing one key at a time."), tr("&Use StickyKeys"));
        m_sticky = sticky.use;
        sticky.settings->hide(); // there are none
        auto const filter = AddFeature(this, 1, tr("FilterKeys"), "accessibility-filter-keys", tr("Use FilterKeys if you want Windows to ignore brief or repeated keystrokes."), tr("Use &FilterKeys"));
        m_filter = filter.use;
        auto const toggle = AddFeature(this, 2, tr("ToggleKeys"), "accessibility-toggle-keys", tr("Use ToggleKeys if you want to hear tones when pressing Caps Lock and Num Lock."), tr("Use &ToggleKeys"));
        m_toggle = toggle.use;
        toggle.settings->hide();
        connect(filter.settings, &QPushButton::clicked, this, [this] {
            QComboBox times;
            for (int const time : { 200, 300, 500, 700, 1000, 1500, 2000 })
                times.addItem(tr("%1 seconds").arg(QLocale().toString(time / 1000.0, 'f', 1)), time);
            times.setCurrentIndex(std::max(0, times.findData(m_bounce)));
            if (!AskForChoice(this, tr("Settings for FilterKeys"), tr("Ignore keystrokes of the same key that are repeated faster than:"), times))
                return;
            m_bounce = times.currentData().toInt();
            Q_EMIT Modified();
        });
    }
    void Load(ConfigFile const& settings) override
    {
        m_sticky->setChecked(settings.GetBool(s_section, "StickyKeys").value_or(false));
        int const bounce = settings.GetInt(s_section, "BounceTime").value_or(0);
        m_filter->setChecked(bounce > 0);
        if (bounce > 0)
            m_bounce = bounce;
        m_toggle->setChecked(settings.GetBool(s_section, "ToggleKeys").value_or(false));
    }
    void Save(ConfigFile& settings) override
    {
        settings.Set(s_section, "StickyKeys", m_sticky->isChecked() ? "true" : "false");
        settings.Set(s_section, "BounceTime", std::to_string(m_filter->isChecked() ? m_bounce : 0));
        settings.Set(s_section, "ToggleKeys", m_toggle->isChecked() ? "true" : "false");
    }

private:
    QCheckBox* m_sticky;
    QCheckBox* m_filter;
    QCheckBox* m_toggle;
    int m_bounce { 500 };
};

class DisplayTab final : public SettingsTab {
    Q_OBJECT
public:
    DisplayTab()
    {
        auto const contrast = AddFeature(this, 0, tr("High Contrast"), "accessibility-contrast", tr("Use this option if you want Windows to use colors and fonts designed for easy reading."), tr("Use &High Contrast"));
        m_use = contrast.use;
        connect(contrast.settings, &QPushButton::clicked, this, [this] {
            QComboBox schemes;
            schemes.addItems(Schemes());
            schemes.setCurrentText(m_scheme);
            if (!AskForChoice(this, tr("Settings for High Contrast"), tr("Your current high contrast scheme is:"), schemes))
                return;
            m_scheme = schemes.currentText();
            Q_EMIT Modified();
        });
        m_use->setEnabled(!Schemes().isEmpty());
        contrast.settings->setEnabled(m_use->isEnabled());
        if (!m_use->isEnabled())
            m_use->setToolTip(tr("The color schemes come with the ISO of Windows."));
    }
    void Load(ConfigFile const& settings) override
    {
        auto const current = QString::fromStdString(settings.Get("Theme", "Scheme").value_or(""));
        m_use->setChecked(current.startsWith(QLatin1String("High Contrast")));
        if (m_use->isChecked())
            m_scheme = current;
        else
            m_scheme = QString::fromStdString(settings.Get(s_section, "HighContrast").value_or("High Contrast Black"));
        if (auto const all = Schemes(); !all.contains(m_scheme) && !all.isEmpty())
            m_scheme = all.first();
    }
    void Save(ConfigFile& settings) override
    {
        auto const current = settings.Get("Theme", "Scheme").value_or("");
        bool const isOn = current.starts_with("High Contrast");
        settings.Set(s_section, "HighContrast", m_scheme.toStdString());
        if (m_use->isChecked()) {
            // To go back to
            if (!isOn)
                settings.Set(s_section, "SchemeBefore", current);
            settings.Set("Theme", "Scheme", m_scheme.toStdString());
        } else if (isOn) {
            auto const before = settings.Get(s_section, "SchemeBefore").value_or("");
            before.empty() ? settings.Remove("Theme", "Scheme") : settings.Set("Theme", "Scheme", before);
        }
    }

private:
    static QStringList Schemes()
    {
        QStringList names;
        for (auto const& directory : XdgPaths::ResourceDirs()) {
            for (auto const& file : QDir(QString::fromStdString((directory / "Schemes").string())).entryInfoList({ QStringLiteral("High Contrast*.ini") }, QDir::Files, QDir::Name)) {
                if (!names.contains(file.completeBaseName()))
                    names << file.completeBaseName();
            }
        }
        return names;
    }
    QCheckBox* m_use;
    QString m_scheme;
};

class PointerTab final : public SettingsTab {
    Q_OBJECT
public:
    PointerTab()
    {
        auto const keys = AddFeature(this, 0, tr("MouseKeys"), "accessibility-mouse-keys", tr("Use MouseKeys if you want to control the pointer with the numeric keypad on your keyboard."), tr("Use &MouseKeys"));
        m_use = keys.use;
        connect(keys.settings, &QPushButton::clicked, this, [this] {
            QComboBox speeds;
            for (auto const& [name, speed] : { std::pair { tr("Slow"), 2 }, { tr("Medium"), 5 }, { tr("Fast"), 10 } })
                speeds.addItem(name, speed);
            speeds.setCurrentIndex(std::max(0, speeds.findData(m_speed)));
            if (!AskForChoice(this, tr("Settings for MouseKeys"), tr("Top speed of the pointer:"), speeds))
                return;
            m_speed = speeds.currentData().toInt();
            Q_EMIT Modified();
        });
        Text(this, tr("While Num Lock is on, 1 to 9 move the pointer, 5 clicks, + clicks twice, 0 holds the button down, and the decimal point releases it. "
                      "/ chooses the left button, * the middle one, and - the right one."), 15, 112, 315, 60);
    }
    void Load(ConfigFile const& settings) override
    {
        m_use->setChecked(settings.GetBool(s_section, "MouseKeys").value_or(false));
        m_speed = settings.GetInt(s_section, "MouseKeysSpeed").value_or(5);
    }
    void Save(ConfigFile& settings) override
    {
        settings.Set(s_section, "MouseKeys", m_use->isChecked() ? "true" : "false");
        settings.Set(s_section, "MouseKeysSpeed", std::to_string(m_speed));
    }

private:
    QCheckBox* m_use;
    int m_speed { 5 };
};

}

void ShowAccessibility()
{
    UseLetters(Letters::Old);
    auto* window = new SettingsWindow(KeysTab::tr("Accessibility Options"));
    window->setAttribute(Qt::WA_DeleteOnClose);
    window->setFixedSize(359, 415);
    window->AddTab(new KeysTab, KeysTab::tr("Keyboard"), QStringLiteral("keyboard"));
    window->AddTab(new DisplayTab, KeysTab::tr("Display"), QStringLiteral("display"));
    window->AddTab(new PointerTab, KeysTab::tr("Mouse"), QStringLiteral("mouse"));
    window->show();
}

}

#include "Accessibility.moc"
