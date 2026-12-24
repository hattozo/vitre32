// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Calculator.h"

#include <LibVitre32Theme/Theme.h>

#include <QHash>
#include <QMainWindow>

#include <functional>

class QLabel;
class QLineEdit;
class QPushButton;

namespace Vitre32 {

class CalculatorWindow final : public QMainWindow {
    Q_OBJECT
public:
    CalculatorWindow();

protected:
    void keyPressEvent(QKeyEvent*) override;

private:
    struct Key {
        QPushButton* button;
        ColorRole color;
    };
    void AddKey(QString const& text, int x, int y, int width, ColorRole, QString const& keys, std::function<void()>);
    void AddMenus();
    void SetDigits(int);
    void UpdateDisplay();
    void UpdateColors();

    Calculator m_calculator;
    QLineEdit* m_display;
    QLabel* m_error;
    QList<Key> m_keys;
    QHash<QChar, QPushButton*> m_shortcuts;
    QAction* m_custom;
};

}
