// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Camera.h"

#include <QWidget>

class QButtonGroup;
class QCheckBox;
class QLabel;
class QPushButton;
class QSpinBox;

namespace Vitre32 {

// Takes screenshots, and shows the last one until it is saved or copied.
class ShotWindow final : public QWidget {
    Q_OBJECT
public:
    ShotWindow();
    // Appears when the picture is taken, or not at all if the user cancels.
    void Take(ShotKind);

protected:
    void closeEvent(QCloseEvent*) override;
    void keyPressEvent(QKeyEvent*) override;

private:
    void TakeAsChosen();
    void Take(ShotOptions const&);
    void Show(QImage const&);
    void Save();

    QImage m_image;
    bool m_shown { false };
    QLabel* m_preview;
    QLabel* m_size;
    QButtonGroup* m_kind;
    QSpinBox* m_delay;
    QCheckBox* m_cursor;
    QPushButton* m_copy;
    QPushButton* m_save;
};

}
