// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <random>
#include <utility>
#include <vector>

namespace Vitre {

// The rules of Mahjong Titans: 144 tiles lie on each other, and two that are alike go
// away together, if both are free. A tile is free if nothing lies on it and there is
// none beside it, at the left or at the right.
class MahjongGame {
public:
    // Neighbors are one width or height apart, or half of it.
    static constexpr int Width = 40;
    static constexpr int Height = 56;
    struct Place {
        int x;
        int y;
        int layer;
        bool operator==(Place const&) const = default;
    };
    // From 0 to 41: 9 characters, 9 bamboos, 9 circles, 4 winds, 3 dragons, 4 seasons
    // and 4 flowers
    static constexpr int FirstSeason = 34;
    static constexpr int FirstFlower = 38;
    static constexpr int Kinds = 42;

    MahjongGame() = default;
    // It can always be won: the tiles are dealt in the order in which they could go.
    MahjongGame(std::vector<Place> places, unsigned seed);

    std::vector<Place> const& Places() const { return m_places; }
    int KindAt(int tile) const { return m_kinds[std::size_t(tile)]; }
    bool IsThere(int tile) const { return m_isThere[std::size_t(tile)]; }
    bool IsFree(int tile) const { return IsFree(tile, m_isThere); }
    // All seasons go together, and all flowers.
    bool AreAlike(int a, int b) const;
    // Returns false if this is not allowed.
    bool Take(int a, int b);
    bool CanUndo() const { return !m_taken.empty(); }
    void Undo();

    std::vector<std::pair<int, int>> Matches() const;
    int Left() const;
    bool IsWon() const { return !m_places.empty() && Left() == 0; }
    // For pairs, and more for several of the same kind in a row
    int Score() const;

private:
    bool IsFree(int tile, std::vector<bool> const& there) const;
    bool Deal(std::mt19937&);

    std::vector<Place> m_places;
    std::vector<int> m_kinds;
    std::vector<bool> m_isThere;
    std::vector<std::pair<int, int>> m_taken;
};

}
