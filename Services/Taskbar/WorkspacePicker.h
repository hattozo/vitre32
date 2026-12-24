// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitre32Wayland/ShellClient.h>

#include <QWidget>

namespace Vitre32 {

// The workspaces as a small grid of two rows.
class WorkspacePicker final : public QWidget {
    Q_OBJECT
public:
    explicit WorkspacePicker(ShellClient&, QWidget* parent = nullptr);

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void wheelEvent(QWheelEvent*) override;

private:
    QRect CellRect(int index) const;
    ShellClient& m_shell;
    int m_cellHeight { 0 };
};

}
