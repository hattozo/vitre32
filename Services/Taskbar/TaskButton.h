// SPDX-License-Identifier: BSD-2-Clause
#pragma once


#include <QAbstractButton>
#include <QVariantAnimation>

namespace Vitre {

class Skin;

// A button with a small icon and a left-aligned label: windows, quick launch
// (flat, without a label) and the system menu.
class TaskButton final : public QAbstractButton {
    Q_OBJECT
public:
    explicit TaskButton(QWidget* parent = nullptr);

    void SetFlat(bool flat) { m_flat = flat; }
    void SetBold(bool bold) { m_bold = bold; }
    // For several windows of a program: how many
    void SetCount(int);
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent*) override;
    bool event(QEvent*) override;
    bool hitButton(QPoint const&) const override;

private:
    void PaintAsVista(QPainter&, Skin const&);
    QFont LabelFont() const;
    QVariantAnimation m_fade; // of the Start button, since Windows 7
    int m_look { 0 };
    int m_lookBefore { 0 };
    bool m_flat { false };
    bool m_bold { false };
    int m_count { 0 };
};

}
