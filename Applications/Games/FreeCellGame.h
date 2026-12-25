// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Cards.h"

namespace Vitre {

// The rules of FreeCell. The same number gives the same game as in Windows.
class FreeCellGame {
public:
    static constexpr int Cells = 0; // four, for one card each
    static constexpr int Homes = 4; // one for each suit, in any order
    static constexpr int Columns = 8;
    static constexpr int PileCount = 16;

    explicit FreeCellGame(int number);

    int Number() const { return m_number; }
    Pile const& At(int pile) const { return m_piles[pile]; }
    int Left() const; // cards that are not home
    bool IsWon() const { return Left() == 0; }
    bool IsLost() const; // nothing can be moved any more

    // How many cards would go there: 0 if that is not allowed. `wanted` is what
    // would fit, if there is not enough space for that many.
    int Movable(int from, int to, int* wanted = nullptr) const;
    // At most as many, or all
    bool Move(int from, int to, int most = 52);
    // Moves what nothing needs any more home. Returns whether there was any.
    bool MoveHome();
    bool CanUndo() const { return !m_before.empty(); }
    void Undo(); // the last move with all that followed by itself

    void SetPile(int pile, Pile cards) { m_piles[pile] = std::move(cards); } // for tests

private:
    int Run(int column) const; // cards at its end that fit on each other
    int Space(int to) const;
    int HomeRank(Suit) const;
    void Remember();

    int m_number;
    Pile m_piles[PileCount];
    std::vector<std::vector<Pile>> m_before;
};

}
