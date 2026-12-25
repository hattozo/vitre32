// SPDX-License-Identifier: BSD-2-Clause
#include "SpiderGame.h"

#include <algorithm>
#include <sstream>

namespace Vitre {

SpiderGame::SpiderGame(int suits, unsigned seed)
    : m_suits(suits == 1 || suits == 2 ? suits : 4)
{
    auto cards = Deck(2);
    for (auto& card : cards)
        card.suit = m_suits == 1 ? Suit::Spades : m_suits == 2 ? (card.IsRed() ? Suit::Hearts : Suit::Spades) : card.suit;
    std::mt19937 random(seed);
    Shuffle(cards, random);
    for (int i = 0; i < 54; ++i) {
        auto card = cards.back();
        cards.pop_back();
        card.isUp = i >= 44;
        m_now.columns[i % ColumnCount].push_back(card);
    }
    m_now.stock = std::move(cards);
}

int SpiderGame::Run(int column) const
{
    auto const& pile = m_now.columns[column];
    std::size_t count = pile.empty() ? 0 : 1;
    while (count > 0 && count < pile.size()) {
        auto const& above = pile[pile.size() - count - 1];
        auto const& below = pile[pile.size() - count];
        if (!above.isUp || above.suit != below.suit || above.rank != below.rank + 1)
            break;
        ++count;
    }
    return int(count);
}

bool SpiderGame::MayMove(int from, int count, int to) const
{
    if (from == to || count < 1 || count > Run(from))
        return false;
    auto const& source = m_now.columns[from];
    auto const& target = m_now.columns[to];
    return target.empty() || target.back().rank == source[source.size() - std::size_t(count)].rank + 1;
}

bool SpiderGame::Move(int from, int count, int to)
{
    if (!MayMove(from, count, to))
        return false;
    m_before.push_back(m_now);
    auto& source = m_now.columns[from];
    auto& target = m_now.columns[to];
    target.insert(target.end(), source.end() - count, source.end());
    source.resize(source.size() - std::size_t(count));
    if (!source.empty())
        source.back().isUp = true;
    m_now.score = std::max(0, m_now.score - 1);
    ++m_now.moves;
    return true;
}

bool SpiderGame::HasEmptyColumn() const
{
    return std::any_of(std::begin(m_now.columns), std::end(m_now.columns), [](auto const& pile) { return pile.empty(); });
}

bool SpiderGame::Deal()
{
    if (m_now.stock.empty() || HasEmptyColumn())
        return false;
    m_before.clear(); // as there, what is dealt stays
    for (auto& column : m_now.columns) {
        auto card = m_now.stock.back();
        m_now.stock.pop_back();
        card.isUp = true;
        column.push_back(card);
    }
    return true;
}

bool SpiderGame::TakeRun()
{
    for (int i = 0; i < ColumnCount; ++i) {
        auto& column = m_now.columns[i];
        if (Run(i) < 13)
            continue;
        m_now.done.push_back(column.back().suit);
        column.resize(column.size() - 13);
        if (!column.empty())
            column.back().isUp = true;
        m_now.score += 100;
        return true;
    }
    return false;
}

void SpiderGame::Undo()
{
    if (m_before.empty())
        return;
    int const moves = m_now.moves;
    int const score = m_now.score;
    bool const tookRun = m_now.done.size() > m_before.back().done.size();
    m_now = std::move(m_before.back());
    m_before.pop_back();
    // It counts as one more.
    m_now.moves = moves + 1;
    m_now.score = std::max(0, tookRun ? m_now.score - 2 : score - 1);
}

std::vector<SpiderGame::Hint> SpiderGame::Hints() const
{
    struct Rated {
        Hint hint;
        int value;
    };
    std::vector<Rated> found;
    for (int from = 0; from < ColumnCount; ++from) {
        int const run = Run(from);
        auto const& source = m_now.columns[from];
        for (int to = 0; to < ColumnCount && run; ++to) {
            if (!MayMove(from, run, to))
                continue;
            auto const& target = m_now.columns[to];
            bool const all = std::size_t(run) == source.size();
            if (target.empty()) {
                if (!all)
                    found.push_back({ { from, run, to }, 0 });
                continue;
            }
            bool const same = target.back().suit == source.back().suit;
            // Moving it from one that is just as good changes nothing.
            if (!all) {
                auto const& above = source[source.size() - std::size_t(run) - 1];
                if (above.isUp && above.rank == target.back().rank && !same)
                    continue;
            }
            found.push_back({ { from, run, to }, (same ? 100 : 10) + run });
        }
    }
    std::stable_sort(found.begin(), found.end(), [](auto const& a, auto const& b) { return a.value > b.value; });
    std::vector<Hint> hints;
    for (auto const& each : found)
        hints.push_back(each.hint);
    return hints;
}

static void Write(std::ostream& out, Pile const& pile)
{
    out << pile.size();
    for (auto const& card : pile)
        out << ' ' << (card.rank * 8 + int(card.suit) * 2 + card.isUp);
    out << ' ';
}

static bool Read(std::istream& in, Pile& pile)
{
    std::size_t count = 0;
    if (!(in >> count) || count > 104)
        return false;
    pile.clear();
    for (std::size_t i = 0; i < count; ++i) {
        int number = 0;
        if (!(in >> number) || number < 8 || number / 8 > 13)
            return false;
        pile.push_back({ number / 8, Suit(number / 2 % 4), number % 2 == 1 });
    }
    return true;
}

std::string SpiderGame::Save() const
{
    std::ostringstream out;
    out << m_suits << ' ' << m_now.score << ' ' << m_now.moves << ' ';
    for (auto const& column : m_now.columns)
        Write(out, column);
    Write(out, m_now.stock);
    out << m_now.done.size();
    for (auto const suit : m_now.done)
        out << ' ' << int(suit);
    return out.str();
}

std::optional<SpiderGame> SpiderGame::Load(std::string const& text)
{
    std::istringstream in(text);
    int suits = 0;
    if (!(in >> suits))
        return {};
    SpiderGame game(suits, 0);
    State state;
    if (!(in >> state.score >> state.moves))
        return {};
    std::size_t count = 0;
    for (auto& column : state.columns) {
        if (!Read(in, column))
            return {};
        count += column.size();
    }
    std::size_t done = 0;
    if (!Read(in, state.stock) || !(in >> done) || done > 8 || state.stock.size() % ColumnCount != 0)
        return {};
    for (std::size_t i = 0; i < done; ++i) {
        int suit = 0;
        if (!(in >> suit) || suit < 0 || suit > 3)
            return {};
        state.done.push_back(Suit(suit));
    }
    if (count + state.stock.size() + 13 * done != 104)
        return {};
    game.m_now = std::move(state);
    return game;
}

}
