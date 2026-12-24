// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Calculator.h"

#include <LibVitreTheme/Theme.h>

#include <QHash>
#include <QMainWindow>

#include <functional>

class QLabel;
class QLineEdit;
class QPushButton;

namespace Vitre {

class CalculatorWindow final : public QMainWindow {
    Q_OBJECT
public:
    CalculatorWindow();

protected:
    void keyPressEvent(QKeyEvent*) override;

private:
    struct Key {
        QPushButton* button;
        Color color;
    };
    void AddKey(QString const& text, int x, int y, int width, Color, QString const& keys, std::function<void()>);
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
