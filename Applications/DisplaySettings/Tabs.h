// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreSettings/SettingsWindow.h>
#include <LibVitreTheme/Theme.h>
#include <LibVitreWayland/MonitorClient.h>


class QCheckBox;
class QComboBox;
class QFontComboBox;
class QGroupBox;
class QPushButton;
class QToolButton;
class QLabel;
class QListWidget;
class QRadioButton;
class QSpinBox;

namespace Vitre {

class MonitorPicture;
class SaverWidget;
class AppearancePreview;

class BackgroundTab final : public SettingsTab {
    Q_OBJECT
public:
    BackgroundTab();
    void Load(ConfigFile const&) override;
    void Save(ConfigFile&) override;
    bool HasNewColor() const { return m_colorChanged; }
    QString Wallpaper() const;
    QString Mode() const;
    void Choose(QString const& wallpaper, QString const& mode);

private:
    void Select(QString const& path);
    void SetColor(QColor const&);
    void Browse();

    MonitorPicture* m_picture;
    QListWidget* m_wallpapers;
    QComboBox* m_mode;
    QPushButton* m_color;
    bool m_colorChanged { false };
};

class ScreenSaverTab final : public SettingsTab {
    Q_OBJECT
public:
    ScreenSaverTab();
    void Load(ConfigFile const&) override;
    void Save(ConfigFile&) override;

private:
    void ArrangeNew();
    void Connect();
    void ShowPreview();

    QComboBox* m_savers;
    MonitorPicture* m_picture;
    SaverWidget* m_preview { nullptr };
    QPushButton* m_change;
    QPushButton* m_try;
    ConfigFile m_options; // those of the savers, as they will be saved
    QCheckBox* m_lock;
    QSpinBox* m_minutes;
    QCheckBox* m_beforeSleep;
    QLabel* m_wait { nullptr };
    QLabel* m_unit { nullptr };
};

class AppearanceTab final : public SettingsTab {
    Q_OBJECT
public:
    explicit AppearanceTab(BackgroundTab const&);
    void Load(ConfigFile const&) override;
    void Save(ConfigFile&) override;

private:
    void ListSchemes(QString const& current);
    void ShowTheme();
    void ShowItem();
    void Edited();
    void SaveAs();
    bool Write(QString const& name);
    void Delete();

    BackgroundTab const& m_background;
    Theme m_theme;
    bool m_edited { false }; // it is not that of a file any more
    bool m_chosen { false }; // another one of the list
    bool m_showing { false };
    AppearancePreview* m_preview;
    QComboBox* m_schemes;
    QPushButton* m_delete;
    QComboBox* m_items;
    QSpinBox* m_size;
    QToolButton* m_color;
    QToolButton* m_secondColor;
    QFontComboBox* m_font;
    QSpinBox* m_fontSize;
    QToolButton* m_textColor;
    QToolButton* m_bold;
    QToolButton* m_italic;
};

class MonitorTab final : public SettingsTab {
    Q_OBJECT
public:
    MonitorTab();
    void Load(ConfigFile const&) override;
    bool Confirm() override;
    void Save(ConfigFile&) override;

private:
    Monitor* Selected();
    void ShowLayout();
    void ShowMonitor();
    void ModeChosen();
    void PlaceBeside();
    void Changed();

    MonitorClient m_client;
    MonitorLayout m_layout; // as chosen here
    bool m_changed { false };
    MonitorPicture* m_picture;
    QComboBox* m_screens;
    QCheckBox* m_main;
    QComboBox* m_resolution;
    QComboBox* m_refresh;
    QLabel* m_dpi;
    QRadioButton* m_scale1;
    QRadioButton* m_scale2;
    QWidget* m_place;
    QComboBox* m_side;
    QComboBox* m_other;
};

class EffectsTab final : public SettingsTab {
    Q_OBJECT
public:
    EffectsTab();
    void Load(ConfigFile const&) override;
    void Save(ConfigFile&) override;

private:
    QCheckBox* Add(QLayout&, char const* key, QString const& text);
    QList<std::pair<char const*, QCheckBox*>> m_switches;
    QComboBox* m_geometry;
    QCheckBox* m_menus;
    QComboBox* m_menuEffect;
};

}
