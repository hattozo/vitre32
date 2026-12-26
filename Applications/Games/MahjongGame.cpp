// SPDX-License-Identifier: BSD-2-Clause
#include "MahjongGame.h"

#include <algorithm>
#include <cstdlib>

namespace Vitre {

// What a tile goes together with
static int Group(int kind) { return kind >= MahjongGame::FirstFlower ? MahjongGame::FirstFlower : kind >= MahjongGame::FirstSeason ? MahjongGame::FirstSeason : kind; }

MahjongGame::MahjongGame(std::vector<Place> places, unsigned seed)
    : m_places(std::move(places))
    , m_kinds(m_places.size(), 0)
    , m_isThere(m_places.size(), true)
{
    std::mt19937 random(seed);
    // Now and then, the last ones lie on each other, and it has to begin anew.
    for (int i = 0; i < 1000; ++i) {
        if (Deal(random))
            return;
    }
}

bool MahjongGame::Deal(std::mt19937& random)
{
    // Pairs that go together: two of each kind, and two of the seasons and the flowers
    std::vector<std::pair<int, int>> pairs;
    for (int kind = 0; kind < FirstSeason; ++kind) {
        pairs.push_back({ kind, kind });
        pairs.push_back({ kind, kind });
    }
    for (int const first : { FirstSeason, FirstFlower }) {
        pairs.push_back({ first, first + 1 });
        pairs.push_back({ first + 2, first + 3 });
    }
    std::shuffle(pairs.begin(), pairs.end(), random);
    std::vector<bool> there(m_places.size(), true);
    for (std::size_t i = 0; i < m_places.size() / 2; ++i) {
        std::vector<int> free;
        for (int tile = 0; tile < int(m_places.size()); ++tile) {
            if (there[std::size_t(tile)] && IsFree(tile, there))
                free.push_back(tile);
        }
        if (free.size() < 2)
            return false;
        std::shuffle(free.begin(), free.end(), random);
        auto const& pair = pairs[i % pairs.size()];
        for (auto const& [tile, kind] : { std::pair { free[0], pair.first }, { free[1], pair.second } }) {
            m_kinds[std::size_t(tile)] = kind;
            there[std::size_t(tile)] = false;
        }
    }
    return true;
}

bool MahjongGame::IsFree(int tile, std::vector<bool> const& there) const
{
    if (!there[std::size_t(tile)])
        return false;
    auto const& own = m_places[std::size_t(tile)];
    bool hasLeft = false;
    bool hasRight = false;
    for (std::size_t i = 0; i < m_places.size(); ++i) {
        auto const& other = m_places[i];
        if (!there[i] || int(i) == tile || std::abs(other.y - own.y) >= Height)
            continue;
        if (other.layer == own.layer + 1 && std::abs(other.x - own.x) < Width)
            return false;
        if (other.layer != own.layer)
            continue;
        hasLeft = hasLeft || (other.x < own.x && own.x - other.x <= Width);
        hasRight = hasRight || (other.x > own.x && other.x - own.x <= Width);
    }
    return !hasLeft || !hasRight;
}

bool MahjongGame::AreAlike(int a, int b) const { return a != b && Group(KindAt(a)) == Group(KindAt(b)); }

bool MahjongGame::Take(int a, int b)
{
    if (!AreAlike(a, b) || !IsFree(a) || !IsFree(b))
        return false;
    m_isThere[std::size_t(a)] = false;
    m_isThere[std::size_t(b)] = false;
    m_taken.push_back({ a, b });
    return true;
}

void MahjongGame::Undo()
{
    if (m_taken.empty())
        return;
    auto const [a, b] = m_taken.back();
    m_taken.pop_back();
    m_isThere[std::size_t(a)] = true;
    m_isThere[std::size_t(b)] = true;
}

std::vector<std::pair<int, int>> MahjongGame::Matches() const
{
    std::vector<int> free;
    for (int tile = 0; tile < int(m_places.size()); ++tile) {
        if (IsFree(tile))
            free.push_back(tile);
    }
    std::vector<std::pair<int, int>> matches;
    for (std::size_t i = 0; i < free.size(); ++i) {
        for (std::size_t j = i + 1; j < free.size(); ++j) {
            if (AreAlike(free[i], free[j]))
                matches.push_back({ free[i], free[j] });
        }
    }
    return matches;
}

int MahjongGame::Left() const { return int(std::count(m_isThere.begin(), m_isThere.end(), true)); }

int MahjongGame::Score() const
{
    int score = 0;
    int row = 0;
    auto const suit = [](int kind) { return kind < 27 ? kind / 9 : kind < 31 ? 3 : kind < FirstSeason ? 4 : kind < FirstFlower ? 5 : 6; };
    for (std::size_t i = 0; i < m_taken.size(); ++i) {
        int const now = suit(KindAt(m_taken[i].first));
        row = i > 0 && suit(KindAt(m_taken[i - 1].first)) == now ? row + 1 : 0;
        score += (now < 3 ? 2 : now < 5 ? 4 : 8) * (1 + row);
    }
    return score;
}

}
