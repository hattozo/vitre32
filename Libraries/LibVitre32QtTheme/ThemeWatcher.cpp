// SPDX-License-Identifier: BSD-2-Clause
#include "ThemeWatcher.h"

#include <LibVitre32Core/XdgPaths.h>

#include <QCoreApplication>
#include <QFileSystemWatcher>
#include <QTimer>

namespace Vitre32 {

static std::string ReadSettings()
{
    auto const file = ConfigFile::Load(XdgPaths::SettingsFile());
    return file ? file->ToString() : std::string {};
}

ThemeWatcher& ThemeWatcher::Instance()
{
    // Never destroyed: plugins may still use it while the process exits.
    static auto* const instance = new ThemeWatcher;
    return *instance;
}

ThemeWatcher::ThemeWatcher()
    : m_theme(Theme::Load(Theme::ActivePath()).value_or(Theme {}))
    , m_settings(ReadSettings())
{
}

void ThemeWatcher::Start()
{
    // The platform theme is created before the event dispatcher exists, which
    // file watching needs. A queued call runs once there is an event loop.
    QMetaObject::invokeMethod(this, &ThemeWatcher::Watch, Qt::QueuedConnection);
}

void ThemeWatcher::Watch()
{
    if (m_watcher || !QCoreApplication::instance())
        return;
    // Owned by the application, so that they go away before its event loop.
    m_watcher = new QFileSystemWatcher(QCoreApplication::instance());
    m_timer = new QTimer(m_watcher);
    m_timer->setSingleShot(true);
    // One save causes several notifications.
    m_timer->setInterval(50);
    connect(m_timer, &QTimer::timeout, this, &ThemeWatcher::Reload);
    connect(m_watcher, &QFileSystemWatcher::fileChanged, m_timer, qOverload<>(&QTimer::start));
    connect(m_watcher, &QFileSystemWatcher::directoryChanged, m_timer, qOverload<>(&QTimer::start));
    connect(m_watcher, &QObject::destroyed, this, [this] {
        m_watcher = nullptr;
        m_timer = nullptr;
    });
    UpdateWatchedPaths();
    // Catch a change made since the theme was loaded.
    Reload();
}

void ThemeWatcher::UpdateWatchedPaths()
{
    // Directories too: saving replaces the file, which ends a watch on it.
    QStringList wanted;
    std::error_code ec;
    for (auto const& file : { XdgPaths::SettingsFile(), Theme::ActivePath() }) {
        if (file.empty())
            continue;
        if (std::filesystem::exists(file, ec))
            wanted << QString::fromStdString(file.string());
        // The settings directory may not exist yet. Watch its nearest parent.
        auto directory = file.parent_path();
        while (!std::filesystem::exists(directory, ec) && directory.has_relative_path())
            directory = directory.parent_path();
        wanted << QString::fromStdString(directory.string());
    }
    wanted.removeDuplicates();

    auto const watched = m_watcher->files() + m_watcher->directories();
    for (auto const& path : watched) {
        if (!wanted.contains(path))
            m_watcher->removePath(path);
    }
    for (auto const& path : wanted) {
        if (!watched.contains(path))
            m_watcher->addPath(path);
    }
}

void ThemeWatcher::Reload()
{
    UpdateWatchedPaths();
    auto const settings = ReadSettings();
    // Keep the old theme if the new one can't be read.
    auto const theme = Theme::Load(Theme::ActivePath()).value_or(m_theme);
    if (theme == m_theme && settings == m_settings)
        return;
    m_theme = theme;
    m_settings = settings;
    Q_EMIT Changed();
}

}
