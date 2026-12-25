// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Cards.h"

#include <optional>
#include <string>

namespace Vitre {

// The rules of Spider
class SpiderGame {
public:
    static constexpr int ColumnCount = 10;

    // With one, two or four suits
    explicit SpiderGame(int suits, unsigned seed = std::random_device {}());

    int Suits() const { return m_suits; }
    Pile const& Column(int number) const { return m_now.columns[number]; }
    int RowsLeft() const { return int(m_now.stock.size()) / ColumnCount; }
    std::vector<Suit> const& Done() const { return m_now.done; } // complete runs
    int Score() const { return m_now.score; }
    int Moves() const { return m_now.moves; }
    bool IsWon() const { return m_now.done.size() == 8; }

    int Run(int column) const; // cards at its end that move together
    bool MayMove(int from, int count, int to) const;
    bool Move(int from, int count, int to);
    bool HasEmptyColumn() const;
    bool Deal(); // one card on each column, but not while one is empty
    // Takes a complete run away. Returns whether there was one.
    bool TakeRun();
    bool CanUndo() const { return !m_before.empty(); }
    void Undo();
    struct Hint {
        int from, count, to;
    };
    std::vector<Hint> Hints() const; // the best first

    std::string Save() const;
    static std::optional<SpiderGame> Load(std::string const&);

private:
    struct State {
        Pile columns[ColumnCount];
        Pile stock;
        std::vector<Suit> done;
        int score { 500 };
        int moves { 0 };
    };

    int m_suits;
    State m_now;
    std::vector<State> m_before;
};

}
