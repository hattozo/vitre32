// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "SevenEngine.h"

#include <QVariantAnimation>
#include <QMainWindow>

class QActionGroup;
class QMenu;

namespace Vitre {

class CalcKey;
class CalcDisplay;
class CalcPanel;

// The Calculator of Windows 7, with four modes, a history and panes for units, dates
// and worksheets. Its pictures come from the ISO.
class SevenWindow final : public QMainWindow {
    Q_OBJECT
public:
    static bool IsPossible(); // whether the pictures are there

    enum class Mode { Standard, Scientific, Programmer, Statistics };
    enum class Pane { None, Units, Dates, Mortgage, Lease, FuelMiles, FuelLiters };

    SevenWindow();

protected:
    void keyPressEvent(QKeyEvent*) override;

private:
    struct Step {
        QString expression;
        QString result;
    };
    void AddMenus();
    void SetMode(Mode);
    void SetPane(Pane);
    void Build();
    void Grow(QSize);
    CalcKey* AddKey(QString const& id, QString const& text, int column, int row, std::function<void()> act, QString const& shortcuts = {}, int wide = 1, int high = 1);
    void Remember(char const* key, std::string const& value);

    void Digit(QChar);
    void Point();
    void Backspace();
    void ClearEntry();
    void ClearAll();
    void Operate(Binary, QString const& sign);
    void Equals();
    void Open();
    void Close();
    void Negate();
    void Apply(QString const& name, std::function<std::optional<Number>(Number)>);
    void ApplyWhole(QString const& name, std::function<std::int64_t(std::int64_t)>);
    void Percent();
    void Memory(QChar);
    void AddToList();
    void StatisticsKey(std::optional<Number>);
    void Fail(QString const&);
    void Show(Number);
    void ShowWhole(std::int64_t);
    void Paste();
    void ToggleBit(int);

    Number Value() const;
    std::int64_t Whole() const;
    QString ShownText() const;
    QString Format(Number) const;
    QString Grouped(QString) const;
    // The first operand of what is waiting, as text
    QString Operand();
    void Update();
    bool IsProgrammer() const { return m_mode == Mode::Programmer; }

    Mode m_mode { Mode::Standard };
    Pane m_pane { Pane::None };
    bool m_hasHistory { false };
    bool m_isGrouped { false };
    bool m_isExponential { false }; // F-E
    bool m_isInverse { false };
    int m_angle { 0 }; // degrees, radians, grads
    int m_base { 10 };
    int m_bits { 64 };

    QString m_typed; // empty while a result is shown
    bool m_isNew { true }; // the next digit begins a number
    bool m_hasOperand { false }; // that was typed or calculated since the last operator
    Number m_value { 0 };
    std::int64_t m_whole { 0 };
    QString m_error;
    QString m_expression;
    QString m_operand; // such as sqrt(9)
    Chain<Number> m_real;
    Chain<std::int64_t> m_integers;
    std::optional<std::pair<Binary, QString>> m_repeated; // by pressing = again
    Number m_repeatedValue { 0 };
    std::int64_t m_repeatedWhole { 0 };
    std::optional<Number> m_memory;
    std::vector<Number> m_list;
    std::vector<Step> m_history;

    QVariantAnimation m_growth;
    bool m_isOtherMode { false }; // while it is built anew
    QWidget* m_center { nullptr };
    CalcDisplay* m_display { nullptr };
    CalcPanel* m_panel { nullptr };
    QList<CalcKey*> m_keys;
    QActionGroup* m_modes { nullptr };
    QActionGroup* m_panes { nullptr };
    QMenu* m_historyMenu { nullptr };
};

}
