// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <random>
#include <vector>

namespace Vitre {

// The rules of Minesweeper
class MineField {
public:
    enum class Mark { None, Flag, Question };
    struct Square {
        bool isMine { false };
        bool isOpen { false };
        Mark mark { Mark::None };
        int around { 0 }; // mines beside it
    };
    enum class State { Ready, Playing, Won, Lost };

    MineField(int width, int height, int mines, unsigned seed = std::random_device {}());

    int Width() const { return m_width; }
    int Height() const { return m_height; }
    int Mines() const { return m_mines; }
    int Left() const; // mines without a flag, may be negative
    State GetState() const { return m_state; }
    bool IsOver() const { return m_state == State::Won || m_state == State::Lost; }
    Square const& At(int x, int y) const { return m_squares[std::size_t(y * m_width + x)]; }
    bool Has(int x, int y) const { return x >= 0 && y >= 0 && x < m_width && y < m_height; }

    // The first one is never a mine.
    void Open(int x, int y);
    // Opens all around a number that has its flags. With wrong ones, that ends it.
    void OpenAround(int x, int y);
    void ToggleMark(int x, int y, bool withQuestions);
    std::pair<int, int> Exploded() const { return { m_explodedX, m_explodedY }; }

private:
    Square& Get(int x, int y) { return m_squares[std::size_t(y * m_width + x)]; }
    template<typename Function>
    void Around(int x, int y, Function const&) const;
    void Count();
    void Flood(int x, int y);
    void Check();
    void Lose(int x, int y);

    int m_width;
    int m_height;
    int m_mines;
    State m_state { State::Ready };
    int m_explodedX { -1 };
    int m_explodedY { -1 };
    std::vector<Square> m_squares;
};

}
