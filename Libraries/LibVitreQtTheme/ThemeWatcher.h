// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreTheme/Theme.h>

#include <QObject>

class QFileSystemWatcher;
class QTimer;

namespace Vitre {

// The active theme of this process. Reloads it when the settings file or the
// theme file changes.
class ThemeWatcher final : public QObject {
    Q_OBJECT
public:
    static ThemeWatcher& Instance();

    Theme const& Current() const { return m_theme; }

    // Set by the platform theme, which then takes care of palettes and fonts.
    bool HasPlatformTheme() const { return m_hasPlatformTheme; }
    void SetHasPlatformTheme(bool value) { m_hasPlatformTheme = value; }

    // Begins watching once the event loop runs. Harmless to call again.
    void Start();

    // Reads both at once, for whoever has just changed them.
    void Reload();

Q_SIGNALS:
    // The theme or the settings changed.
    void Changed();

private:
    ThemeWatcher();
    void Watch();
    void UpdateWatchedPaths();

    Theme m_theme;
    std::string m_settings;
    bool m_hasPlatformTheme { false };
    QFileSystemWatcher* m_watcher { nullptr };
    QTimer* m_timer { nullptr };
};

}
