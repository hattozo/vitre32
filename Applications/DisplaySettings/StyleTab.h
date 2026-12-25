// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Tabs.h"

namespace Vitre {

// Appearance in Windows XP: chooses the visual style, its colors and the size of
// the letters. Single colors and the effects are in dialogs of their own.
class StyleTab final : public SettingsTab {
    Q_OBJECT
public:
    explicit StyleTab(BackgroundTab const&);
    void Load(ConfigFile const&) override;
    void Save(ConfigFile&) override;

    // The name of a color scheme, and to choose another
    QString Scheme() const;
    void Choose(QString const& scheme);

private:
    struct Entry {
        QString scheme;
        QString path;
        QString style;
        QString color;
        QString size;
    };
    void List();
    void Fill(QString const& style, QString const& color, QString const& size);
    void Show();
    void Browse();
    bool OpenPage(SettingsTab&, QString const& title);

    QList<Entry> m_entries;
    AppearancePreview* m_preview;
    QComboBox* m_styles;
    QComboBox* m_colors;
    QComboBox* m_sizes;
    AppearanceTab* m_advanced; // both are shown in a dialog
    EffectsTab* m_effects;
    bool m_chosen { false };
    bool m_advancedChanged { false };
    bool m_effectsChanged { false };
};

// Themes in Windows XP: a style with a wallpaper and sounds, under one name.
class ThemesTab final : public SettingsTab {
    Q_OBJECT
public:
    ThemesTab(BackgroundTab&, StyleTab&);
    void Load(ConfigFile const&) override;
    void Save(ConfigFile&) override;

private:
    void List(QString const& current);
    void Choose();
    void ShowSample();
    void SaveAs();
    void Delete();

    BackgroundTab& m_background;
    StyleTab& m_style;
    QComboBox* m_themes;
    QPushButton* m_delete;
    AppearancePreview* m_sample;
    QString m_sounds;
    bool m_choosing { false };
};

}
