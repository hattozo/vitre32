// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreShell/Launcher.h>

#include <QUrl>
#include <QWidget>

class QHBoxLayout;

namespace Vitre {

class ButtonSorter;

// The programs next to the start button. From the settings file:
//
//   [Taskbar]
//   QuickLaunch=show-desktop,a.desktop,b.desktop
//
// Without that, a few common ones. They can be removed with a right click, and
// added from a window's menu or by dropping a program on the taskbar. Dragging
// rearranges them.
class QuickLaunch final : public QWidget {
    Q_OBJECT
public:
    explicit QuickLaunch(Launcher&, QWidget* parent = nullptr);

    bool Contains(DesktopEntry const&) const;
    void Add(DesktopEntry const&);
    void Add(QList<QUrl> const& droppedFiles);

Q_SIGNALS:
    void Rearranged();
    void ShowDesktopClicked();

private:
    void Load();
    void Remove(QString const& id);
    void Save();
    void SaveOrder();
    void ShowMenu(QWidget& button, QString const& id);

    Launcher& m_launcher;
    QStringList m_ids;
    QHBoxLayout* m_row;
    ButtonSorter* m_sorter;
};

}
