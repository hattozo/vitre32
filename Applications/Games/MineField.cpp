// SPDX-License-Identifier: BSD-2-Clause
#include "MineField.h"

#include <algorithm>

namespace Vitre {

MineField::MineField(int width, int height, int mines, unsigned seed)
    : m_width(width)
    , m_height(height)
    , m_mines(std::clamp(mines, 0, width * height - 1))
    , m_squares(std::size_t(width * height))
{
    for (int i = 0; i < m_mines; ++i)
        m_squares[std::size_t(i)].isMine = true;
    std::mt19937 random(seed);
    std::shuffle(m_squares.begin(), m_squares.end(), random);
    Count();
}

template<typename Function>
void MineField::Around(int x, int y, Function const& function) const
{
    for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
            if ((dx || dy) && Has(x + dx, y + dy))
                function(x + dx, y + dy);
        }
    }
}

void MineField::Count()
{
    for (int y = 0; y < m_height; ++y) {
        for (int x = 0; x < m_width; ++x) {
            int count = 0;
            Around(x, y, [&](int i, int j) { count += At(i, j).isMine; });
            Get(x, y).around = count;
        }
    }
}

int MineField::Left() const
{
    return m_mines - int(std::count_if(m_squares.begin(), m_squares.end(), [](auto const& square) { return square.mark == Mark::Flag; }));
}

void MineField::Flood(int startX, int startY)
{
    std::vector<std::pair<int, int>> next { { startX, startY } };
    while (!next.empty()) {
        auto const [x, y] = next.back();
        next.pop_back();
        auto& square = Get(x, y);
        if (square.isOpen || square.isMine || square.mark == Mark::Flag)
            continue;
        square.isOpen = true;
        if (square.around == 0)
            Around(x, y, [&](int i, int j) { next.emplace_back(i, j); });
    }
}

void MineField::Check()
{
    if (std::any_of(m_squares.begin(), m_squares.end(), [](auto const& square) { return !square.isMine && !square.isOpen; }))
        return;
    m_state = State::Won;
    for (auto& square : m_squares) {
        if (square.isMine)
            square.mark = Mark::Flag;
    }
}

void MineField::Lose(int x, int y)
{
    m_state = State::Lost;
    m_explodedX = x;
    m_explodedY = y;
}

void MineField::Open(int x, int y)
{
    if (!Has(x, y) || IsOver() || At(x, y).isOpen || At(x, y).mark == Mark::Flag)
        return;
    if (m_state == State::Ready) {
        m_state = State::Playing;
        if (At(x, y).isMine) {
            // As there: it moves to the first square that has none.
            Get(x, y).isMine = false;
            for (int i = 0; i < m_width * m_height; ++i) {
                if (auto& other = m_squares[std::size_t(i)]; !other.isMine && i != y * m_width + x) {
                    other.isMine = true;
                    break;
                }
            }
            Count();
        }
    }
    if (At(x, y).isMine) {
        Lose(x, y);
        return;
    }
    Flood(x, y);
    Check();
}

void MineField::OpenAround(int x, int y)
{
    if (!Has(x, y) || IsOver() || !At(x, y).isOpen)
        return;
    int flags = 0;
    Around(x, y, [&](int i, int j) { flags += At(i, j).mark == Mark::Flag; });
    if (flags != At(x, y).around)
        return;
    std::pair<int, int> mine { -1, -1 };
    Around(x, y, [&](int i, int j) {
        if (At(i, j).isMine && At(i, j).mark != Mark::Flag)
            mine = { i, j };
        else
            Flood(i, j);
    });
    if (mine.first >= 0)
        Lose(mine.first, mine.second);
    else
        Check();
}

void MineField::ToggleMark(int x, int y, bool withQuestions)
{
    if (!Has(x, y) || IsOver() || At(x, y).isOpen)
        return;
    auto& mark = Get(x, y).mark;
    mark = mark == Mark::None ? Mark::Flag : mark == Mark::Flag && withQuestions ? Mark::Question : Mark::None;
}

}
