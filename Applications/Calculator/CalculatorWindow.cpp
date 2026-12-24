/*
 * Copyright (c) 2019-2020, Sergey Bugaev <bugaevc@serenityos.org>
 * Copyright (c) 2021, Glenford Williams <gw_dev@outlook.com>
 * Copyright (c) 2021, Max Wipfli <mail@maxwipfli.ch>
 * Copyright (c) 2022, the SerenityOS developers.
 * Copyright (c) 2026, the Serene developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * The layout is that of SerenityOS's CalculatorWindow.gml.
 */
#include "CalculatorWindow.h"

#include <LibVitre32QtTheme/QtCanvas.h>
#include <LibVitre32QtTheme/ThemeWatcher.h>
#include <LibVitre32Shell/HelpMenu.h>

#include <QActionGroup>
#include <QApplication>
#include <QClipboard>
#include <QFontDatabase>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenuBar>
#include <QPushButton>

#include <cmath>

namespace Vitre32 {

CalculatorWindow::CalculatorWindow()
{
    using R = ColorRole;
    using O = Calculator::Operation;
    setWindowTitle(tr("Calculator"));
    setWindowIcon(QIcon::fromTheme(QStringLiteral("accessories-calculator")));

    auto* keypad = new QWidget;
    keypad->setFixedSize(254, 215);
    setCentralWidget(keypad);
    m_display = new QLineEdit(keypad);
    m_display->setGeometry(11, 12, 232, 22);
    m_display->setReadOnly(true);
    m_display->setAlignment(Qt::AlignRight);
    m_display->setFocusPolicy(Qt::NoFocus);
    m_display->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_display->setAccessibleName(tr("Result"));
    m_error = new QLabel(keypad);
    m_error->setGeometry(11, 39, 35, 27);
    m_error->setAlignment(Qt::AlignCenter);
    m_error->setFrameStyle(int(QFrame::Panel) | int(QFrame::Sunken));

    auto const operation = [this](O o) { return [this, o] { m_calculator.Perform(o); }; };
    auto const digit = [this](int d) { return [this, d] { m_calculator.Digit(d); }; };
    int const top = 38;
    AddKey(tr("Backspace"), 56, top, 65, R::SyntaxControlKeyword, QStringLiteral("\b"), [this] { m_calculator.Backspace(); });
    AddKey(tr("CE"), 124, top, 56, R::SyntaxControlKeyword, {}, [this] { m_calculator.ClearEntry(); });
    AddKey(tr("C"), 183, top, 60, R::SyntaxControlKeyword, QStringLiteral("\x1b\x7f"), [this] { m_calculator.Clear(); });

    struct Entry {
        QString text;
        R color;
        QString keys;
        std::function<void()> pressed;
    };
    QList<QList<Entry>> const rows {
        { { QStringLiteral("MC"), R::SyntaxPreprocessorValue, {}, operation(O::MemClear) }, { QStringLiteral("7"), R::SyntaxNumber, QStringLiteral("7"), digit(7) },
            { QStringLiteral("8"), R::SyntaxNumber, QStringLiteral("8"), digit(8) }, { QStringLiteral("9"), R::SyntaxNumber, QStringLiteral("9"), digit(9) },
            { QStringLiteral("/"), R::SyntaxOperator, QStringLiteral("/"), operation(O::Divide) }, { QStringLiteral("sqrt"), R::SyntaxFunction, QStringLiteral("s"), operation(O::Sqrt) } },
        { { QStringLiteral("MR"), R::SyntaxPreprocessorValue, {}, operation(O::MemRecall) }, { QStringLiteral("4"), R::SyntaxNumber, QStringLiteral("4"), digit(4) },
            { QStringLiteral("5"), R::SyntaxNumber, QStringLiteral("5"), digit(5) }, { QStringLiteral("6"), R::SyntaxNumber, QStringLiteral("6"), digit(6) },
            { QStringLiteral("*"), R::SyntaxOperator, QStringLiteral("*"), operation(O::Multiply) }, { QStringLiteral("%"), R::SyntaxFunction, QStringLiteral("%"), operation(O::Percent) } },
        { { QStringLiteral("MS"), R::SyntaxPreprocessorValue, {}, operation(O::MemSave) }, { QStringLiteral("1"), R::SyntaxNumber, QStringLiteral("1"), digit(1) },
            { QStringLiteral("2"), R::SyntaxNumber, QStringLiteral("2"), digit(2) }, { QStringLiteral("3"), R::SyntaxNumber, QStringLiteral("3"), digit(3) },
            { QStringLiteral("-"), R::SyntaxOperator, QStringLiteral("-"), operation(O::Subtract) }, { QStringLiteral("1/x"), R::SyntaxFunction, QStringLiteral("i"), operation(O::Inverse) } },
        { { QStringLiteral("M+"), R::SyntaxPreprocessorValue, {}, operation(O::MemAdd) }, { QStringLiteral("0"), R::SyntaxNumber, QStringLiteral("0"), digit(0) },
            { QStringLiteral("+/-"), R::SyntaxNumber, QStringLiteral("\\"), operation(O::ToggleSign) },
            { QStringLiteral("."), R::SyntaxNumber, QStringLiteral(".,"), [this] { m_calculator.DecimalPoint(); } },
            { QStringLiteral("+"), R::SyntaxOperator, QStringLiteral("+"), operation(O::Add) },
            { QStringLiteral("="), R::SyntaxPreprocessorValue, QStringLiteral("=\r\n"), operation(O::Equals) } },
    };
    for (int y = 0; y < rows.size(); ++y) {
        for (int x = 0; x < rows[y].size(); ++x) {
            auto const& entry = rows[y][x];
            AddKey(entry.text, x == 0 ? 11 : 56 + (x - 1) * 38, top + 34 + y * 34, 35, entry.color, entry.keys, entry.pressed);
        }
    }
    AddMenus();
    connect(&ThemeWatcher::Instance(), &ThemeWatcher::Changed, this, &CalculatorWindow::UpdateColors);
    UpdateColors();
    UpdateDisplay();
    setFixedSize(254, 215 + menuBar()->sizeHint().height());
}

void CalculatorWindow::AddKey(QString const& text, int x, int y, int width, ColorRole color, QString const& keys, std::function<void()> pressed)
{
    auto* button = new QPushButton(text, centralWidget());
    button->setGeometry(x, y, width, 28);
    button->setFocusPolicy(Qt::NoFocus);
    connect(button, &QPushButton::clicked, this, [this, pressed = std::move(pressed)] {
        pressed();
        UpdateDisplay();
    });
    for (auto const key : keys)
        m_shortcuts.insert(key, button);
    m_keys.append({ button, color });
}

void CalculatorWindow::AddMenus()
{
    auto* file = menuBar()->addMenu(tr("&File"));
    file->addAction(tr("&Quit"), QKeySequence(Qt::CTRL | Qt::Key_Q), this, &QWidget::close);
    auto* edit = menuBar()->addMenu(tr("&Edit"));
    edit->addAction(QIcon::fromTheme(QStringLiteral("edit-copy")), tr("&Copy"), QKeySequence::Copy, this, [this] { QApplication::clipboard()->setText(m_display->text()); });
    edit->addAction(QIcon::fromTheme(QStringLiteral("edit-paste")), tr("&Paste"), QKeySequence::Paste, this, [this] {
        auto text = QApplication::clipboard()->text().trimmed();
        bool valid = false;
        text.toDouble(&valid);
        if (!valid)
            return;
        if (auto const value = std::strtold(text.toLatin1().constData(), nullptr); std::isfinite(value))
            m_calculator.Enter(value);
        UpdateDisplay();
    });
    auto* constants = menuBar()->addMenu(tr("&Constants"));
    for (auto const& [name, icon, value] : { std::tuple { tr("&Pi"), "vitre32-pi", 3.14159265358979323846L }, { tr("&Euler's Number"), "vitre32-eulers_number", 2.71828182845904523536L },
             { tr("P&hi"), "vitre32-phi", 1.61803398874989484820L } }) {
        constants->addAction(QIcon::fromTheme(QLatin1String(icon)), name, this, [this, value] {
            m_calculator.Enter(value);
            UpdateDisplay();
        });
    }

    auto* round = menuBar()->addMenu(tr("&Round"));
    auto* group = new QActionGroup(this);
    auto const ask = [this](QString const& title) {
        bool ok = false;
        int const digits = QInputDialog::getInt(this, tr("Calculator"), title, m_calculator.Digits(), 0, Calculator::MaxDigits, 1, &ok);
        return ok ? digits : -1;
    };
    for (int digits : { 0, 2, 4 }) {
        auto* action = round->addAction(tr("To &%1 Digits").arg(digits), this, [this, digits] { SetDigits(digits); });
        action->setCheckable(true);
        action->setData(digits);
        action->setChecked(digits == m_calculator.Digits());
        group->addAction(action);
    }
    m_custom = round->addAction(QString());
    m_custom->setCheckable(true);
    group->addAction(m_custom);
    auto const set = [this, group](int digits) {
        for (auto* action : group->actions()) {
            if (action == m_custom || action->data().toInt() == digits) {
                action->setChecked(true);
                break;
            }
        }
        SetDigits(digits);
    };
    connect(m_custom, &QAction::triggered, this, [this, ask, set] {
        int const digits = ask(tr("Digits to round to:"));
        set(digits < 0 ? m_calculator.Digits() : digits);
    });
    round->addSeparator();
    round->addAction(QIcon::fromTheme(QStringLiteral("edit-cut")), tr("&Shrink..."), this, [this, ask, set] {
        if (int const digits = ask(tr("Digits to keep:")); digits >= 0) {
            set(digits);
            m_calculator.Shrink();
            UpdateDisplay();
        }
    });
    SetDigits(m_calculator.Digits());
    AddHelpMenu(*this, tr("Calculator"));
}

void CalculatorWindow::SetDigits(int digits)
{
    m_calculator.SetDigits(digits);
    m_custom->setText(tr("&Custom - %1...").arg(digits));
    UpdateDisplay();
}

void CalculatorWindow::UpdateDisplay()
{
    m_display->setText(QString::fromStdString(m_calculator.Display()));
    m_error->setText(m_calculator.HasError() ? QStringLiteral("E") : QString());
}

void CalculatorWindow::UpdateColors()
{
    auto const& theme = ThemeWatcher::Instance().Current();
    for (auto const& key : m_keys) {
        auto palette = QApplication::palette(key.button);
        palette.setColor(QPalette::ButtonText, ToQColor(theme[key.color]));
        key.button->setPalette(palette);
    }
}

void CalculatorWindow::keyPressEvent(QKeyEvent* event)
{
    auto const text = event->text().toLower();
    if (auto* button = text.isEmpty() || event->modifiers() & (Qt::ControlModifier | Qt::AltModifier) ? nullptr : m_shortcuts.value(text.front()))
        button->animateClick();
    else
        QMainWindow::keyPressEvent(event);
}

}
