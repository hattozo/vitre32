// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "TabletTabs.h"

class QTreeWidget;

namespace Vitre {

// The pages of "Pen and Input Devices" in Windows Vista ("Pen and Touch" in 7), with the
// places from tabletpc.cpl. Those for fingers and for writing by hand are missing.
class PenOptionsTab final : public PenTab {
    Q_OBJECT
public:
    PenOptionsTab();

protected:
    void Show(PenSettings const&) override;
    void Take(PenSettings&) const override;

private:
    void Settings();
    void ListActions();

    PenSettings m_now;
    int m_doubleClickTime { 500 };
    QTreeWidget* m_actions;
    QCheckBox* m_right;
    QCheckBox* m_erases;
};

class PointerOptionsTab final : public PenTab {
    Q_OBJECT
public:
    PointerOptionsTab();

protected:
    void Show(PenSettings const&) override;
    void Take(PenSettings&) const override;

private:
    QCheckBox* m_feedback[4];
    QCheckBox* m_cursor;
};

// Where each flick leads, with pictures
class FlickPicture final : public QWidget {
    Q_OBJECT
public:
    explicit FlickPicture(QWidget* parent);
    void Set(PenSettings const&);

protected:
    void paintEvent(QPaintEvent*) override;

private:
    PenSettings m_pen;
};

class FlicksTab final : public PenTab {
    Q_OBJECT
public:
    FlicksTab();

protected:
    void Show(PenSettings const&) override;
    void Take(PenSettings&) const override;

private:
    void Update();
    void Customize();

    PenSettings m_now;
    QCheckBox* m_use;
    QRadioButton* m_navigational;
    QRadioButton* m_editing;
    QPushButton* m_customize;
    FlickPicture* m_picture;
    QSlider* m_precision;
};

}
