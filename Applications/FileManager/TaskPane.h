// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QIcon>
#include <QPixmap>
#include <QScrollArea>

#include <functional>

namespace Vitre {

// The blue pane beside the files in Windows XP: groups of things to do, other
// places, and details of what is selected.
class TaskPane final : public QScrollArea {
    Q_OBJECT
public:
    struct Task {
        QIcon icon;
        QString text;
        std::function<void()> action;
    };
    struct Group {
        QString title;
        QList<Task> tasks {};
        QStringList details {}; // instead of tasks. The first one is bold.
        QIcon icon {}; // before the title
        bool isSpecial { false }; // the one of folders with pictures, for example
        QPixmap background {};    // in its lower right corner
    };

    TaskPane();

    // Those that the user has closed stay closed.
    void SetGroups(QList<Group>);
    // All of them come out of the upper edge, as with each page of the Control Panel.
    void Unfold();
    // With the pictures for it
    static bool IsAvailable();

private:
    class Page;
    Page* m_page;
};

}
