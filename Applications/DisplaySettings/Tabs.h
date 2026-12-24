// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitre32Settings/SettingsWindow.h>
#include <LibVitre32Wayland/MonitorClient.h>
#include <LibVitre32Wayland/ShellClient.h>

#include <QFont>

class QCheckBox;
class QComboBox;
class QGroupBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QRadioButton;
class QSpinBox;
class QVBoxLayout;

namespace Vitre32 {

class MonitorPicture;
class ThemePreview;

class BackgroundTab final : public SettingsTab {
    Q_OBJECT
public:
    BackgroundTab();
    void Load(ConfigFile const&) override;
    void Save(ConfigFile&) override;
    bool HasNewColor() const { return m_colorChanged; }

private:
    void Select(QString const& path);
    void SetColor(QColor const&);
    void Browse();

    MonitorPicture* m_picture;
    QListWidget* m_wallpapers;
    QComboBox* m_mode;
    QLineEdit* m_color;
    QAction* m_colorButton;
    bool m_colorChanged { false };
};

class ThemesTab final : public SettingsTab {
    Q_OBJECT
public:
    explicit ThemesTab(BackgroundTab const&);
    void Load(ConfigFile const&) override;
    void Save(ConfigFile&) override;

private:
    BackgroundTab const& m_background;
    ThemePreview* m_preview;
    QComboBox* m_themes;
    QCheckBox* m_customScheme;
    QComboBox* m_schemes;
    QString m_active;
};

class FontsTab final : public SettingsTab {
    Q_OBJECT
public:
    FontsTab();
    void Load(ConfigFile const&) override;
    void Save(ConfigFile&) override;

private:
    struct Row {
        char const* familyKey;
        char const* sizeKey;
        QLabel* label { nullptr };
        QFont font;
        bool changed { false };
    };
    void Show(Row&);
    Row m_rows[3] { { "Family", "Size", nullptr, {}, false }, { "TitleFamily", "TitleSize", nullptr, {}, false }, { "FixedFamily", "FixedSize", nullptr, {}, false } };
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

class WorkspacesTab final : public SettingsTab {
    Q_OBJECT
public:
    WorkspacesTab();
    void Load(ConfigFile const&) override;
    void Save(ConfigFile&) override;

private:
    void Show();
    ShellClient m_shell;
    QSpinBox* m_rows;
    QSpinBox* m_columns;
    bool m_changed { false };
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
};

// A group with a picture at its left, and a column for its widgets.
QVBoxLayout* AddPictureGroup(QLayout&, QString const& title, char const* icon);

}
