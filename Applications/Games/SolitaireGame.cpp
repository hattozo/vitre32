// SPDX-License-Identifier: BSD-2-Clause
#include "SolitaireGame.h"

#include <algorithm>

namespace Vitre {

SolitaireGame::SolitaireGame(Options options, unsigned seed, int money)
    : m_options(options)
{
    auto cards = Deck();
    std::mt19937 random(seed);
    Shuffle(cards, random);
    for (int column = 0; column < 7; ++column) {
        for (int i = 0; i <= column; ++i) {
            auto card = cards.back();
            cards.pop_back();
            card.isUp = i == column;
            m_now.piles[Columns + column].push_back(card);
        }
    }
    for (auto& card : cards)
        card.isUp = false;
    m_now.piles[Stock] = std::move(cards);
    if (options.scoring == Scoring::Vegas)
        m_now.score = money - 52;
}

void SolitaireGame::Add(int standard, int vegas)
{
    if (m_options.scoring == Scoring::Standard)
        m_now.score = std::max(0, m_now.score + standard);
    else if (m_options.scoring == Scoring::Vegas)
        m_now.score += vegas;
}

bool SolitaireGame::IsWon() const
{
    return std::all_of(m_now.piles + Suits, m_now.piles + Suits + 4, [](auto const& pile) { return pile.size() == 13; });
}

bool SolitaireGame::MayTurnOver() const { return m_options.scoring != Scoring::Vegas || m_now.passes + 1 < m_options.draw; }

void SolitaireGame::Draw()
{
    auto& stock = m_now.piles[Stock];
    auto& waste = m_now.piles[Waste];
    if (stock.empty()) {
        if (waste.empty() || !MayTurnOver())
            return;
        Remember();
        ++m_now.passes;
        std::reverse(waste.begin(), waste.end());
        for (auto& card : waste)
            card.isUp = false;
        stock = std::exchange(waste, {});
        m_now.shown = 0;
        if (m_options.draw == 1)
            Add(-100);
        else if (m_now.passes > 3)
            Add(-20);
        return;
    }
    Remember();
    m_now.shown = 0;
    for (int i = 0; i < m_options.draw && !stock.empty(); ++i) {
        auto card = stock.back();
        stock.pop_back();
        card.isUp = true;
        waste.push_back(card);
        ++m_now.shown;
    }
}

bool SolitaireGame::MayMove(int from, int count, int to) const
{
    if (from == to || count < 1 || from == Stock || to < Suits || to >= PileCount || std::size_t(count) > At(from).size())
        return false;
    if (count > 1 && from < Columns)
        return false;
    auto const& source = At(from);
    auto const& target = At(to);
    auto const& card = source[source.size() - std::size_t(count)];
    if (!card.isUp)
        return false;
    if (to < Columns)
        return count == 1 && (target.empty() ? card.rank == 1 : target.back().suit == card.suit && target.back().rank + 1 == card.rank);
    if (target.empty())
        return card.rank == 13;
    return target.back().isUp && target.back().IsRed() != card.IsRed() && target.back().rank == card.rank + 1;
}

bool SolitaireGame::Move(int from, int count, int to)
{
    if (!MayMove(from, count, to))
        return false;
    Remember();
    auto& source = m_now.piles[from];
    auto& target = m_now.piles[to];
    target.insert(target.end(), source.end() - count, source.end());
    source.resize(source.size() - std::size_t(count));
    if (from == Waste)
        m_now.shown = std::max(m_now.shown - 1, source.empty() ? 0 : 1);
    bool const isUp = to < Columns;
    if (isUp && from >= Suits && from < Columns)
        return true; // an ace to another place
    if (isUp)
        Add(10, 5);
    else if (from == Waste)
        Add(5);
    else if (from < Columns)
        Add(-15, -5);
    return true;
}

bool SolitaireGame::MoveUp(int from)
{
    for (int to = Suits; to < Columns; ++to) {
        if (Move(from, 1, to))
            return true;
    }
    return false;
}

bool SolitaireGame::TurnUp(int column)
{
    auto& pile = m_now.piles[column];
    if (column < Columns || pile.empty() || pile.back().isUp)
        return false;
    // Nobody can forget what they have seen.
    m_before.reset();
    pile.back().isUp = true;
    Add(5);
    return true;
}

void SolitaireGame::Undo()
{
    if (!m_before)
        return;
    std::swap(m_now, *m_before);
    if (m_options.scoring == Scoring::Standard)
        m_now.score = std::max(0, m_now.score - 2);
}

void SolitaireGame::Penalize()
{
    if (m_options.isTimed)
        Add(-2);
}

}
