// SPDX-License-Identifier: BSD-2-Clause
#include "FreeCellGame.h"

#include <algorithm>
#include <cstdint>

namespace Vitre {

FreeCellGame::FreeCellGame(int number)
    : m_number(number)
{
    // The random numbers of Microsoft's C library
    auto seed = std::uint32_t(number);
    auto const random = [&] {
        seed = seed * 214013 + 2531011;
        return int(seed >> 16 & 0x7fff);
    };
    int deck[52];
    for (int i = 0; i < 52; ++i)
        deck[i] = i;
    int left = 52;
    for (int i = 0; i < 52; ++i) {
        int const chosen = random() % left;
        m_piles[Columns + i % 8].push_back({ deck[chosen] / 4 + 1, Suit(deck[chosen] % 4), true });
        deck[chosen] = deck[--left];
    }
}

int FreeCellGame::Left() const
{
    int home = 0;
    for (int i = Homes; i < Columns; ++i)
        home += int(m_piles[i].size());
    return 52 - home;
}

static bool Fits(Card const& upper, Card const& lower) { return upper.IsRed() != lower.IsRed() && upper.rank == lower.rank + 1; }

int FreeCellGame::Run(int column) const
{
    auto const& pile = m_piles[column];
    int count = pile.empty() ? 0 : 1;
    while (count > 0 && count < int(pile.size()) && Fits(pile[pile.size() - std::size_t(count) - 1], pile[pile.size() - std::size_t(count)]))
        ++count;
    return count;
}

int FreeCellGame::Space(int to) const
{
    int cells = 0;
    for (int i = Cells; i < Homes; ++i)
        cells += m_piles[i].empty();
    int columns = 0;
    for (int i = Columns; i < PileCount; ++i)
        columns += m_piles[i].empty() && i != to;
    return (cells + 1) << columns;
}

int FreeCellGame::Movable(int from, int to, int* wanted) const
{
    if (wanted)
        *wanted = 0;
    auto const& source = m_piles[from];
    auto const& target = m_piles[to];
    if (from == to || source.empty() || (from >= Homes && from < Columns))
        return 0;
    auto const& last = source.back();
    if (to < Homes)
        return target.empty();
    if (to < Columns)
        return target.empty() ? last.rank == 1 : target.back().suit == last.suit && target.back().rank + 1 == last.rank;
    int const run = from >= Columns ? Run(from) : 1;
    if (target.empty())
        return std::min(run, Space(to));
    for (int count = 1; count <= run; ++count) {
        if (!Fits(target.back(), source[source.size() - std::size_t(count)]))
            continue;
        if (count <= Space(to))
            return count;
        if (wanted)
            *wanted = count;
        return 0;
    }
    return 0;
}

void FreeCellGame::Remember() { m_before.emplace_back(std::begin(m_piles), std::end(m_piles)); }

bool FreeCellGame::Move(int from, int to, int most)
{
    int const count = std::min(Movable(from, to), most);
    if (count == 0)
        return false;
    Remember();
    auto& source = m_piles[from];
    m_piles[to].insert(m_piles[to].end(), source.end() - count, source.end());
    source.resize(source.size() - std::size_t(count));
    return true;
}

int FreeCellGame::HomeRank(Suit suit) const
{
    for (int i = Homes; i < Columns; ++i) {
        if (!m_piles[i].empty() && m_piles[i].back().suit == suit)
            return m_piles[i].back().rank;
    }
    return 0;
}

bool FreeCellGame::MoveHome()
{
    for (int from = 0; from < PileCount; ++from) {
        if (m_piles[from].empty() || (from >= Homes && from < Columns))
            continue;
        auto const card = m_piles[from].back();
        // Not if a lower card of the other color could still go on it
        int const others = card.IsRed() ? std::min(HomeRank(Suit::Clubs), HomeRank(Suit::Spades)) : std::min(HomeRank(Suit::Diamonds), HomeRank(Suit::Hearts));
        if (card.rank > 2 && others < card.rank - 1)
            continue;
        for (int to = Homes; to < Columns; ++to) {
            if (!Movable(from, to))
                continue;
            m_piles[to].push_back(card);
            m_piles[from].pop_back();
            return true;
        }
    }
    return false;
}

void FreeCellGame::Undo()
{
    if (m_before.empty())
        return;
    std::copy(m_before.back().begin(), m_before.back().end(), m_piles);
    m_before.pop_back();
}

bool FreeCellGame::IsLost() const
{
    if (IsWon())
        return false;
    for (int from = 0; from < PileCount; ++from) {
        for (int to = 0; to < PileCount; ++to) {
            if (Movable(from, to))
                return false;
        }
    }
    return true;
}

}
