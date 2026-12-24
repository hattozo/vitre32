// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibSereneCore/DesktopEntry.h>

#include <QIcon>
#include <QObject>

class QFileSystemWatcher;
class QWidget;

namespace Serene {

// The installed programs, and how to start them.
class Launcher final : public QObject {
    Q_OBJECT
public:
    explicit Launcher(QObject* parent = nullptr);

    std::vector<DesktopEntry> const& Entries();
    DesktopEntry const* Find(QString const& id);
    DesktopEntry const* FindForWindow(QString const& appId);
    DesktopEntry const* FirstInCategory(char const* category);

    static QIcon IconFor(DesktopEntry const*);
    // These report failures in a message box.
    void Launch(DesktopEntry const&);
    static bool Run(QStringList command, QString const& workingDirectory = {});

private:
    std::vector<DesktopEntry> m_entries;
    QFileSystemWatcher* m_watcher;
    bool m_stale { true };
};

}
