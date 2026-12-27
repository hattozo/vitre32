/*
 * Copyright (c) 2019-2020, Sergey Bugaev <bugaevc@serenityos.org>
 * Copyright (c) 2021, Glenford Williams <gw_dev@outlook.com>
 * Copyright (c) 2021, Max Wipfli <mail@maxwipfli.ch>
 * Copyright (c) 2022, the SerenityOS developers.
 * Copyright (c) 2026, the Vitre32 developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * The layout is that of SerenityOS's CalculatorWindow.gml.
 */
#include "CalculatorWindow.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreShell/HelpMenu.h>

#include <QActionGroup>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenuBar>
#include <QPushButton>
#include <QRadioButton>

#include <cmath>

namespace Vitre {

CalculatorWindow::CalculatorWindow()
{
    // Blue numbers and red operators, as in Windows.
    static constexpr auto red = Color::FromRgb(0xff0000);
    static constexpr auto blue = Color::FromRgb(0x0000ff);
    static constexpr auto navy = Color::FromRgb(0x000080);
    using O = Calculator::Operation;
    setWindowTitle(tr("Calculator"));
    setWindowIcon(QIcon::fromTheme(QStringLiteral("accessories-calculator")));

    // Measured in Windows Vista, which has more space, and in XP, which is between both
    bool const isVista = XdgPaths::IsSince("Vista");
    bool const isXp = XdgPaths::Edition() == "XP";
    auto* keypad = new QWidget;
    keypad->setFixedSize(isVista ? QSize(256, 209) : isXp ? QSize(254, 211) : QSize(254, 215));
    m_scientific = new QWidget;
    m_scientific->setFixedSize(166, keypad->height());
    auto* central = new QWidget;
    auto* sides = new QHBoxLayout(central);
    sides->setContentsMargins(0, 0, 0, 0);
    sides->setSpacing(0);
    sides->addWidget(m_scientific);
    sides->addWidget(keypad);
    setCentralWidget(central);
    m_calculator.SetDigits(12);
    AddScientificKeys(*m_scientific);
    m_parent = keypad;
    m_display = new QLineEdit(keypad);
    m_display->setGeometry(isVista ? QRect(9, 2, 239, 23) : isXp ? QRect(8, 4, 239, 23) : QRect(11, 12, 232, 22));
    m_display->setReadOnly(true);
    m_display->setAlignment(Qt::AlignRight);
    m_display->setFocusPolicy(Qt::NoFocus);
    if (!isVista && !isXp)
        m_display->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_display->setAccessibleName(tr("Result"));
    m_error = new QLabel(keypad);
    m_error->setGeometry(isVista ? QRect(13, 39, 26, 26) : isXp ? QRect(12, 41, 27, 26) : QRect(11, 39, 35, 27));
    m_error->setAlignment(Qt::AlignCenter);
    m_error->setFrameStyle(int(QFrame::Panel) | int(QFrame::Sunken));

    auto const operation = [this](O o) { return [this, o] { m_calculator.Perform(o); }; };
    auto const digit = [this](int d) { return [this, d] { m_calculator.Digit(d); }; };
    int const top = isXp ? 39 : 38;
    m_keyHeight = isXp ? 29 : 28;
    AddKey(tr("Backspace"), isXp ? 54 : 56, top, isVista ? 61 : isXp ? 63 : 65, red, QStringLiteral("\b"), [this] { m_calculator.Backspace(); });
    AddKey(tr("CE"), isVista ? 122 : isXp ? 120 : 124, top, isVista ? 60 : isXp ? 62 : 56, red, {}, [this] { m_calculator.ClearEntry(); });
    AddKey(tr("C"), isVista ? 187 : isXp ? 185 : 183, top, isXp ? 62 : 60, red, QStringLiteral("\x1b\x7f"), [this] { m_calculator.Clear(); });

    struct Entry {
        QString text;
        Color color;
        QString keys;
        std::function<void()> pressed;
    };
    QList<QList<Entry>> const rows {
        { { QStringLiteral("MC"), red, {}, operation(O::MemClear) }, { QStringLiteral("7"), blue, QStringLiteral("7"), digit(7) },
            { QStringLiteral("8"), blue, QStringLiteral("8"), digit(8) }, { QStringLiteral("9"), blue, QStringLiteral("9"), digit(9) },
            { QStringLiteral("/"), red, QStringLiteral("/"), operation(O::Divide) }, { QStringLiteral("sqrt"), navy, QStringLiteral("s"), operation(O::Sqrt) } },
        { { QStringLiteral("MR"), red, {}, operation(O::MemRecall) }, { QStringLiteral("4"), blue, QStringLiteral("4"), digit(4) },
            { QStringLiteral("5"), blue, QStringLiteral("5"), digit(5) }, { QStringLiteral("6"), blue, QStringLiteral("6"), digit(6) },
            { QStringLiteral("*"), red, QStringLiteral("*"), operation(O::Multiply) }, { QStringLiteral("%"), navy, QStringLiteral("%"), operation(O::Percent) } },
        { { QStringLiteral("MS"), red, {}, operation(O::MemSave) }, { QStringLiteral("1"), blue, QStringLiteral("1"), digit(1) },
            { QStringLiteral("2"), blue, QStringLiteral("2"), digit(2) }, { QStringLiteral("3"), blue, QStringLiteral("3"), digit(3) },
            { QStringLiteral("-"), red, QStringLiteral("-"), operation(O::Subtract) }, { QStringLiteral("1/x"), navy, QStringLiteral("i"), operation(O::Inverse) } },
        { { QStringLiteral("M+"), red, {}, operation(O::MemAdd) }, { QStringLiteral("0"), blue, QStringLiteral("0"), digit(0) },
            { QStringLiteral("+/-"), blue, QStringLiteral("\\"), operation(O::ToggleSign) },
            { QStringLiteral("."), blue, QStringLiteral(".,"), [this] { m_calculator.DecimalPoint(); } },
            { QStringLiteral("+"), red, QStringLiteral("+"), operation(O::Add) },
            { QStringLiteral("="), red, QStringLiteral("=\r\n"), operation(O::Equals) } },
    };
    for (int y = 0; y < rows.size(); ++y) {
        for (int x = 0; x < rows[y].size(); ++x) {
            auto const& entry = rows[y][x];
            if (isVista)
                AddKey(entry.text, x == 0 ? 10 : 56 + (x - 1) * 39, 74 + y * 98 / 3, 34, entry.color, entry.keys, entry.pressed);
            else if (isXp)
                AddKey(entry.text, x == 0 ? 8 : 54 + (x - 1) * 39, 75 + (y * 98 + 1) / 3, 36, entry.color, entry.keys, entry.pressed);
            else
                AddKey(entry.text, x == 0 ? 11 : 56 + (x - 1) * 38, top + 34 + y * 34, 35, entry.color, entry.keys, entry.pressed);
        }
    }
    AddMenus();
    connect(&ThemeWatcher::Instance(), &ThemeWatcher::Changed, this, &CalculatorWindow::UpdateColors);
    UpdateColors();
    UpdateDisplay();
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    SetScientific(settings.GetBool("Calculator", "Scientific").value_or(false));
}

void CalculatorWindow::AddKey(QString const& text, int x, int y, int width, Color color, QString const& keys, std::function<void()> pressed)
{
    auto* button = new QPushButton(text, m_parent);
    button->setGeometry(x, y, width, m_keyHeight);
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
    if (XdgPaths::Edition() == "2000") {
        auto* file = menuBar()->addMenu(tr("&File"));
        file->addAction(tr("E&xit"), QKeySequence(Qt::ALT | Qt::Key_F4), this, &QWidget::close);
    }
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
    auto* view = menuBar()->addMenu(tr("&View"));
    auto* group = new QActionGroup(this);
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    bool const scientific = settings.GetBool("Calculator", "Scientific").value_or(false);
    for (bool const which : { false, true }) {
        auto* action = view->addAction(which ? tr("S&cientific") : tr("S&tandard"), this, [this, which] {
            SetScientific(which);
            auto file = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
            file.Set("Calculator", "Scientific", which ? "true" : "false");
            file.Save(XdgPaths::SettingsFile());
        });
        action->setCheckable(true);
        action->setChecked(which == scientific);
        group->addAction(action);
    }
    AddHelpMenu(*this, tr("Calculator"));
}

void CalculatorWindow::SetScientific(bool show)
{
    m_scientific->setVisible(show);
    setFixedSize((show ? m_scientific->width() : 0) + m_display->parentWidget()->width(), m_scientific->height() + menuBar()->sizeHint().height());
}

void CalculatorWindow::AddScientificKeys(QWidget& parent)
{
    static constexpr auto magenta = Color::FromRgb(0x800080);
    static constexpr auto pi = 3.14159265358979323846264L;
    m_parent = &parent;
    m_inverse = new QCheckBox(tr("&Inv"), &parent);
    m_inverse->move(12, 14);
    m_degrees = new QRadioButton(tr("&Degrees"), &parent);
    m_degrees->move(12, 40);
    m_degrees->setChecked(true);
    m_radians = new QRadioButton(tr("&Radians"), &parent);
    m_radians->move(88, 40);

    // Each key has two functions, and Inv chooses the second one once.
    using F = std::function<Number(Number)>;
    auto const functions = [this](F direct, F inverse) {
        return [this, direct = std::move(direct), inverse = std::move(inverse)] {
            m_calculator.Apply(m_inverse->isChecked() ? inverse : direct);
            m_inverse->setChecked(false);
        };
    };
    auto const angle = [this, functions](F direct, F inverse) {
        auto const unit = [this] { return m_degrees->isChecked() ? pi / 180 : Number(1); };
        // Rounded, so that the sine of 180 degrees is zero.
        auto const tidy = [](Number x) { return std::abs(x) < 1e-17L ? 0 : x; };
        return functions([direct, unit, tidy](Number x) { return tidy(direct(x * unit())); }, [inverse, unit](Number x) { return inverse(x) / unit(); });
    };
    auto const factorial = [](Number x) -> Number { return x < 0 || x != std::floor(x) ? std::nanl("") : std::roundl(std::tgammal(x + 1)); };
    auto const tangent = [](Number x) -> Number { return std::abs(std::cosl(x)) < 1e-17L ? std::nanl("") : std::tanl(x); };
    struct Entry {
        char const* text;
        char const* keys;
        std::function<void()> pressed;
    };
    Entry const entries[] = {
        { "sin", "", angle([](Number x) { return std::sinl(x); }, [](Number x) { return std::asinl(x); }) },
        { "cos", "o", angle([](Number x) { return std::cosl(x); }, [](Number x) { return std::acosl(x); }) },
        { "tan", "t", angle(tangent, [](Number x) { return std::atanl(x); }) },
        { "Int", ";", functions([](Number x) { return std::truncl(x); }, [](Number x) { return x - std::truncl(x); }) },
        { "ln", "n", functions([](Number x) { return std::logl(x); }, [](Number x) { return std::expl(x); }) },
        { "log", "l", functions([](Number x) { return std::log10l(x); }, [](Number x) { return std::powl(10, x); }) },
        { "n!", "!", functions(factorial, factorial) },
        { "x^y", "y", [this] { m_calculator.Perform(Calculator::Operation::Power); } },
        { "x^2", "@", functions([](Number x) { return x * x; }, [](Number x) { return std::sqrtl(x); }) },
        { "x^3", "#", functions([](Number x) { return x * x * x; }, [](Number x) { return std::cbrtl(x); }) },
        { "pi", "p", [this] { m_calculator.Enter(m_inverse->isChecked() ? 2 * pi : pi); m_inverse->setChecked(false); } },
        { "e", "e", [this] { m_calculator.Enter(2.71828182845904523536029L); } },
    };
    int number = 0;
    for (auto const& entry : entries) {
        AddKey(QLatin1String(entry.text), 11 + number % 3 * 50, 72 + number / 3 * 34, 45, magenta, QLatin1String(entry.keys), entry.pressed);
        ++number;
    }
}

void CalculatorWindow::UpdateDisplay()
{
    auto text = QString::fromStdString(m_calculator.Display());
    // Since Windows XP, whole numbers have a point, too.
    if (XdgPaths::Edition() != "2000" && !m_calculator.HasError() && !text.contains(QLatin1Char('.')) && !text.contains(QLatin1Char('e')))
        text += QLatin1Char('.');
    m_display->setText(text);
    m_error->setText(m_calculator.HasError() ? QStringLiteral("E") : QString());
}

void CalculatorWindow::UpdateColors()
{
    for (auto const& key : m_keys) {
        auto palette = QApplication::palette(key.button);
        palette.setColor(QPalette::ButtonText, ToQColor(key.color));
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
