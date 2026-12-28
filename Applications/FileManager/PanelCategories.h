// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "CategoryPage.h"
#include "TaskPane.h"

#include <functional>

class QWidget;

namespace Vitre {

class Launcher;

// What is in the categories of the Control Panel in Windows XP. What only Windows has is
// left out, and so are programs that aren't installed.
struct PanelCategory {
    QList<CategoryPage::Link> tasks;
    QList<CategoryPage::Link> programs;
    QList<TaskPane::Task> seeAlso;

    struct Context {
        Launcher& launcher;
        std::function<void(QString const& category)> open;
        std::function<void()> folderOptions;
    };
    static PanelCategory Of(QString const& id, QList<CategoryPage::Link> const& programs, Context const&);
};

}
