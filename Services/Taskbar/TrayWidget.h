// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QHash>
#include <QWidget>

class QHBoxLayout;

namespace Vitre32 {

class TrayItem;

// The icons that programs put into the tray.
class TrayWidget final : public QWidget {
    Q_OBJECT
public:
    explicit TrayWidget(QWidget* parent = nullptr);

private:
    void Add(TrayItem*);
    void UpdateVisibility();

    QHBoxLayout* m_layout;
    QHash<TrayItem*, QWidget*> m_icons;
};

}
