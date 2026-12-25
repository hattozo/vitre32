// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Cards.h"

#include <array>
#include <vector>

namespace Vitre {

// The rules of Hearts, and how the computer plays it. The players sit clockwise;
// the user is the first.
class HeartsGame {
public:
    static constexpr int Players = 4;
    static constexpr int End = 100; // points that end the game
    enum class Passing { Left, Right, Across, None };
    enum class Refusal { None, NotTwoOfClubs, FollowSuit, NotBroken, NoPoints };

    explicit HeartsGame(unsigned seed = std::random_device {}());

    Pile const& Hand(int player) const { return m_hands[std::size_t(player)]; }
    Passing Direction() const { return Passing(m_round % 4); }
    bool IsPassing() const { return m_isPassing; }
    // Three cards of the user; the others choose their own. Returns the ones that
    // the user gets.
    Pile Pass(Pile const&);

    int Turn() const { return m_turn; }
    // On the table, by player. Rank 0 for none
    std::array<Card, Players> const& Trick() const { return m_trick; }
    int Played() const { return m_played; }
    Refusal Check(int player, Card const&) const;
    void Play(Card const&); // for whose turn it is
    Card Choose() const;    // what the computer would play
    // Once all four have played: who takes it
    int TakeTrick();
    bool IsRoundOver() const { return m_tricks == 13; }
    // Points of this round. Whoever took all gives them to the others.
    std::array<int, Players> RoundPoints() const;
    std::array<int, Players> const& Points() const { return m_points; }
    std::vector<std::array<int, Players>> const& Rounds() const { return m_rounds; } // totals after each
    void NextRound(); // counts the last one
    bool IsOver() const;

    void SetHand(int player, Pile hand) { m_hands[std::size_t(player)] = std::move(hand); } // for tests
    void Begin(); // after passing, or without

private:
    void Deal();
    Pile ChooseToPass(int player) const;
    static int PointsOf(Card const& card) { return card.suit == Suit::Hearts ? 1 : card.suit == Suit::Spades && card.rank == 12 ? 13 : 0; }
    static int Value(Card const& card) { return card.rank == 1 ? 14 : card.rank; } // the ace is the highest

    std::mt19937 m_random;
    std::array<Pile, Players> m_hands;
    std::array<Card, Players> m_trick {};
    std::array<int, Players> m_taken {};
    std::array<int, Players> m_points {};
    std::vector<std::array<int, Players>> m_rounds;
    int m_round { 0 };
    int m_turn { 0 };
    int m_leader { 0 };
    int m_played { 0 };
    int m_tricks { 0 };
    bool m_isPassing { false };
    bool m_isBroken { false };
    bool m_queenIsOut { false };
};

}
