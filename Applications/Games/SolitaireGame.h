// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Cards.h"

#include <optional>

namespace Vitre {

// The rules of Solitaire and its ways to count
class SolitaireGame {
public:
    enum class Scoring { Standard, Vegas, None };
    struct Options {
        int draw { 3 }; // cards at once, 1 or 3
        Scoring scoring { Scoring::Standard };
        bool isTimed { true };
    };
    // The piles by number: the stock, the open cards beside it, the four at the
    // top where each suit goes, and the seven columns.
    static constexpr int Stock = 0;
    static constexpr int Waste = 1;
    static constexpr int Suits = 2;
    static constexpr int Columns = 6;
    static constexpr int PileCount = 13;

    explicit SolitaireGame(Options, unsigned seed = std::random_device {}(), int money = 0);

    Pile const& At(int pile) const { return m_now.piles[std::size_t(pile)]; }
    int Score() const { return m_now.score; }
    int Shown() const { return m_now.shown; } // of the open cards, side by side
    Options const& GetOptions() const { return m_options; }
    bool IsWon() const;
    // Whether the stock can be turned over once more, for Las Vegas.
    bool MayTurnOver() const;

    void Draw(); // or turns the open cards over
    // The last `count` cards of a pile
    bool MayMove(int from, int count, int to) const;
    bool Move(int from, int count, int to);
    // The last card of a pile goes to its suit, if it can.
    bool MoveUp(int from);
    bool TurnUp(int column); // the last card of it
    bool CanUndo() const { return m_before.has_value(); }
    void Undo();
    // Called every ten seconds in a timed game
    void Penalize();
    int Bonus(int seconds) const { return m_options.scoring == Scoring::Standard && m_options.isTimed && seconds >= 30 ? 700000 / seconds : 0; }

    // For tests
    void SetPile(int pile, Pile cards) { m_now.piles[std::size_t(pile)] = std::move(cards); }

private:
    struct State {
        Pile piles[PileCount];
        int score { 0 };
        int shown { 0 };
        int passes { 0 }; // through the stock
    };
    void Remember() { m_before = m_now; }
    void Add(int standard, int vegas = 0);

    Options m_options;
    State m_now;
    std::optional<State> m_before; // only one, as there
};

}
