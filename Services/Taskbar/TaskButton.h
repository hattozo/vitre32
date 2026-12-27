// SPDX-License-Identifier: BSD-2-Clause
#pragma once


#include <QAbstractButton>
#include <QElapsedTimer>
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
    // How strongly it is lit, as its program wants attention
    void SetFlash(double);
    // Its menu is gone.
    void Release();
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent*) override;
    bool event(QEvent*) override;
    bool hitButton(QPoint const&) const override;

private:
    int PaintCount(QPainter&, QRect const& area, QColor const& number, QColor const& arrow) const;
    void PaintAsVista(QPainter&, Skin const&);
    QFont LabelFont() const;
    void SetHot(bool);
    bool eventFilter(QObject*, QEvent*) override;
    QVariantAnimation m_light; // of the pointer on the Start button, since Windows 7
    QElapsedTimer m_released;  // since its menu closed
    bool m_isHot { false };
    bool m_flat { false };
    bool m_bold { false };
    int m_count { 0 };
    double m_flash { 0 };
};

}
