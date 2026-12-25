// SPDX-License-Identifier: BSD-2-Clause
#include "HeartsGame.h"

#include <algorithm>

namespace Vitre {

static void Sort(Pile& hand)
{
    std::sort(hand.begin(), hand.end(), [](Card const& a, Card const& b) {
        // Clubs, diamonds, spades and hearts: black and red in turn
        static constexpr int s_order[] = { 0, 1, 3, 2 };
        auto const key = [](Card const& card) { return s_order[int(card.suit)] * 20 + (card.rank == 1 ? 14 : card.rank); };
        return key(a) < key(b);
    });
}

HeartsGame::HeartsGame(unsigned seed)
    : m_random(seed)
{
    Deal();
}

void HeartsGame::Deal()
{
    auto cards = Deck();
    Shuffle(cards, m_random);
    for (int i = 0; i < Players; ++i) {
        m_hands[std::size_t(i)].assign(cards.begin() + 13 * i, cards.begin() + 13 * (i + 1));
        Sort(m_hands[std::size_t(i)]);
    }
    m_taken = {};
    m_tricks = 0;
    m_played = 0;
    m_isBroken = m_queenIsOut = false;
    m_isPassing = Direction() != Passing::None;
    for (auto& card : m_trick)
        card.rank = 0;
    if (!m_isPassing)
        Begin();
}

void HeartsGame::Begin()
{
    m_isPassing = false;
    for (int i = 0; i < Players; ++i) {
        for (auto const& card : Hand(i)) {
            if (card.rank == 2 && card.suit == Suit::Clubs)
                m_turn = m_leader = i;
        }
    }
}

Pile HeartsGame::ChooseToPass(int player) const
{
    auto const& all = Hand(player);
    auto hand = all;
    int const spades = int(std::count_if(hand.begin(), hand.end(), [](auto const& card) { return card.suit == Suit::Spades; }));
    auto const danger = [&](Card const& card) {
        if (card.suit == Suit::Spades && Value(card) >= 12)
            return spades >= 5 ? 0 : 100 + (card.rank == 12 ? 50 : 0);
        int const inSuit = int(std::count_if(all.begin(), all.end(), [&](auto const& other) { return other.suit == card.suit; }));
        // High hearts, and what empties a suit
        return Value(card) * 2 + (card.suit == Suit::Hearts ? 8 : 0) + (card.suit != Suit::Spades && inSuit <= 3 ? 10 : 0) - (card.suit == Suit::Spades ? 20 : 0);
    };
    std::stable_sort(hand.begin(), hand.end(), [&](auto const& a, auto const& b) { return danger(a) > danger(b); });
    hand.resize(3);
    return hand;
}

Pile HeartsGame::Pass(Pile const& own)
{
    if (!m_isPassing || own.size() != 3)
        return {};
    std::array<Pile, Players> given;
    given[0] = own;
    for (int i = 1; i < Players; ++i)
        given[std::size_t(i)] = ChooseToPass(i);
    int const step = Direction() == Passing::Left ? 1 : Direction() == Passing::Right ? 3 : 2;
    for (int i = 0; i < Players; ++i) {
        auto& hand = m_hands[std::size_t(i)];
        for (auto const& card : given[std::size_t(i)])
            std::erase(hand, card);
    }
    for (int i = 0; i < Players; ++i) {
        auto& hand = m_hands[std::size_t((i + step) % Players)];
        hand.insert(hand.end(), given[std::size_t(i)].begin(), given[std::size_t(i)].end());
    }
    for (auto& hand : m_hands)
        Sort(hand);
    Begin();
    return given[std::size_t((Players - step) % Players)];
}

HeartsGame::Refusal HeartsGame::Check(int player, Card const& card) const
{
    auto const& hand = Hand(player);
    auto const has = [&](auto const& test) { return std::any_of(hand.begin(), hand.end(), test); };
    if (m_played == 0) {
        if (m_tricks == 0)
            return card.rank == 2 && card.suit == Suit::Clubs ? Refusal::None : Refusal::NotTwoOfClubs;
        if (card.suit == Suit::Hearts && !m_isBroken && has([](auto const& other) { return other.suit != Suit::Hearts; }))
            return Refusal::NotBroken;
        return Refusal::None;
    }
    auto const suit = m_trick[std::size_t(m_leader)].suit;
    if (card.suit != suit && has([&](auto const& other) { return other.suit == suit; }))
        return Refusal::FollowSuit;
    if (m_tricks == 0 && PointsOf(card) && has([](auto const& other) { return PointsOf(other) == 0; }))
        return Refusal::NoPoints;
    return Refusal::None;
}

void HeartsGame::Play(Card const& card)
{
    std::erase(m_hands[std::size_t(m_turn)], card);
    m_trick[std::size_t(m_turn)] = card;
    ++m_played;
    m_isBroken = m_isBroken || card.suit == Suit::Hearts;
    m_queenIsOut = m_queenIsOut || PointsOf(card) == 13;
    m_turn = (m_turn + 1) % Players;
}

Card HeartsGame::Choose() const
{
    Pile allowed;
    for (auto const& card : Hand(m_turn)) {
        if (Check(m_turn, card) == Refusal::None)
            allowed.push_back(card);
    }
    if (allowed.empty())
        return Hand(m_turn).empty() ? Card { 0 } : Hand(m_turn).front();
    auto const lowest = [&](auto const& rate) { return *std::min_element(allowed.begin(), allowed.end(), [&](auto const& a, auto const& b) { return rate(a) < rate(b); }); };
    auto const& hand = Hand(m_turn);
    bool const hasQueen = std::any_of(hand.begin(), hand.end(), [](auto const& card) { return PointsOf(card) == 13; });
    if (m_played == 0) {
        // Low ones, and spades below the queen to find her
        return lowest([&](Card const& card) {
            if (card.suit == Suit::Spades && !m_queenIsOut)
                return Value(card) >= 12 ? 100 : hasQueen ? 40 + Value(card) : Value(card) - 5;
            return Value(card) + (card.suit == Suit::Hearts ? 3 : 0);
        });
    }
    auto const suit = m_trick[std::size_t(m_leader)].suit;
    int highest = 0;
    int points = 0;
    for (auto const& card : m_trick) {
        if (card.rank && card.suit == suit)
            highest = std::max(highest, Value(card));
        points += card.rank ? PointsOf(card) : 0;
    }
    if (allowed.front().suit != suit) {
        // The most dangerous one goes to the others.
        return lowest([&](Card const& card) {
            return PointsOf(card) == 13 ? -1000 : card.suit == Suit::Spades && Value(card) > 12 && !m_queenIsOut ? -500 : -(Value(card) + (card.suit == Suit::Hearts ? 20 : 0));
        });
    }
    bool const isLast = m_played == Players - 1;
    return lowest([&](Card const& card) {
        int const value = Value(card);
        if (value < highest) // the highest that doesn't take it, first of all the queen
            return PointsOf(card) == 13 ? -1000 : -value;
        if (PointsOf(card) == 13)
            return 1000;
        // It takes the trick: high if that is for nothing, otherwise as low as possible
        if ((isLast && points == 0) || m_tricks == 0)
            return 100 - value;
        return 200 + value + (suit == Suit::Spades && value > 12 && !m_queenIsOut ? 300 : 0);
    });
}

int HeartsGame::TakeTrick()
{
    int winner = m_leader;
    int points = 0;
    for (int i = 0; i < Players; ++i) {
        auto const& card = m_trick[std::size_t(i)];
        points += PointsOf(card);
        if (card.suit == m_trick[std::size_t(m_leader)].suit && Value(card) > Value(m_trick[std::size_t(winner)]))
            winner = i;
    }
    m_taken[std::size_t(winner)] += points;
    for (auto& card : m_trick)
        card.rank = 0;
    m_played = 0;
    ++m_tricks;
    m_turn = m_leader = winner;
    return winner;
}

std::array<int, HeartsGame::Players> HeartsGame::RoundPoints() const
{
    auto points = m_taken;
    for (int i = 0; i < Players; ++i) {
        if (m_taken[std::size_t(i)] == 26) {
            points.fill(26);
            points[std::size_t(i)] = 0;
        }
    }
    return points;
}

void HeartsGame::NextRound()
{
    auto const points = RoundPoints();
    for (std::size_t i = 0; i < Players; ++i)
        m_points[i] += points[i];
    m_rounds.push_back(m_points);
    ++m_round;
    if (!IsOver())
        Deal();
}

bool HeartsGame::IsOver() const
{
    return std::any_of(m_points.begin(), m_points.end(), [](int points) { return points >= End; });
}

}
