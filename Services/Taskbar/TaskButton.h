// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QAbstractButton>

namespace Vitre32 {

// A button with a small icon and a left-aligned label: windows, quick launch
// (flat, without a label) and the system menu.
class TaskButton final : public QAbstractButton {
    Q_OBJECT
public:
    explicit TaskButton(QWidget* parent = nullptr);

    void SetFlat(bool flat) { m_flat = flat; }
    void SetBold(bool bold) { m_bold = bold; }
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent*) override;
    bool event(QEvent*) override;

private:
    QFont LabelFont() const;
    bool m_flat { false };
    bool m_bold { false };
};

}
