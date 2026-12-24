// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibSereneWayland/ShellClient.h>

#include <QWidget>

namespace Serene {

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
