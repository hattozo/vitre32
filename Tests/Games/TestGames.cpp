// SPDX-License-Identifier: BSD-2-Clause
// The rules of the games
#include <FreeCellGame.h>
#include <HeartsGame.h>
#include <MahjongGame.h>
#include <MineField.h>
#include <SolitaireGame.h>
#include <SpiderGame.h>

#include "../TestHarness.h"

#include <algorithm>
#include <set>

using namespace Vitre;

TEST(MinesweeperStartsSafely)
{
    for (unsigned seed = 0; seed < 200; ++seed) {
        MineField field(9, 9, 10, seed);
        CHECK(field.Left() == 10);
        field.Open(int(seed % 9), int(seed / 9 % 9));
        CHECK(field.GetState() != MineField::State::Lost);
        int mines = 0;
        for (int y = 0; y < 9; ++y) {
            for (int x = 0; x < 9; ++x) {
                mines += field.At(x, y).isMine;
                int around = 0;
                for (int i = 0; i < 9; ++i)
                    around += i != 4 && field.Has(x + i % 3 - 1, y + i / 3 - 1) && field.At(x + i % 3 - 1, y + i / 3 - 1).isMine;
                CHECK(field.At(x, y).around == around);
            }
        }
        CHECK(mines == 10);
    }
}

TEST(MahjongCanBeWon)
{
    // Three rows on each other, and one on top between two others
    std::vector<MahjongGame::Place> places;
    for (int layer = 0; layer < 3; ++layer) {
        for (int y = 0; y < 5; ++y) {
            for (int x = layer; x < 10 - layer; ++x)
                places.push_back({ x * MahjongGame::Width, y * MahjongGame::Height, layer });
        }
    }
    places.push_back({ 4 * MahjongGame::Width + 20, 2 * MahjongGame::Height, 3 });
    places.push_back({ 4 * MahjongGame::Width + 20, 2 * MahjongGame::Height, 4 });
    MahjongGame const first(places, 1);
    CHECK(first.Left() == int(places.size()) && !first.CanUndo());
    // The first of a row is free, the second is not, nor what is below others.
    CHECK(first.IsFree(0) && !first.IsFree(1) && !first.IsFree(4) && first.IsFree(int(places.size()) - 1) && !first.IsFree(int(places.size()) - 2));
    // Whoever takes any pair can get stuck, but not every time.
    int won = 0;
    for (unsigned seed = 0; seed < 60; ++seed) {
        MahjongGame game(places, seed);
        std::mt19937 random(seed);
        for (auto matches = game.Matches(); !matches.empty(); matches = game.Matches()) {
            auto const [a, b] = matches[random() % matches.size()];
            int const left = game.Left();
            CHECK(!game.Take(a, a) && game.Take(a, b) && game.Left() == left - 2 && !game.Take(a, b));
        }
        won += game.IsWon();
        int const score = game.Score();
        CHECK(score > 0);
        while (game.CanUndo())
            game.Undo();
        CHECK(game.Left() == int(places.size()) && game.Score() == 0);
    }
    CHECK(won > 0);
}

TEST(MinesweeperEnds)
{
    MineField field(9, 9, 10, 5);
    field.Open(0, 0);
    // Every square without a mine wins it.
    for (int y = 0; y < 9; ++y) {
        for (int x = 0; x < 9; ++x) {
            if (!field.At(x, y).isMine)
                field.Open(x, y);
        }
    }
    CHECK(field.GetState() == MineField::State::Won);
    CHECK(field.Left() == 0);

    MineField other(9, 9, 10, 6);
    other.Open(4, 4);
    for (int i = 0; i < 81 && !other.IsOver(); ++i) {
        if (!other.At(i % 9, i / 9).isMine)
            continue;
        other.ToggleMark(i % 9, i / 9, true);
        other.Open(i % 9, i / 9); // a flag protects it
        CHECK(!other.IsOver());
        other.ToggleMark(i % 9, i / 9, true);
        CHECK(other.At(i % 9, i / 9).mark == MineField::Mark::Question);
        other.Open(i % 9, i / 9);
        CHECK(other.GetState() == MineField::State::Lost);
    }
}

TEST(MinesweeperOpensAroundNumbers)
{
    for (unsigned seed = 0; seed < 50; ++seed) {
        MineField field(9, 9, 10, seed);
        field.Open(4, 4);
        for (int i = 0; i < 81 && !field.IsOver(); ++i) {
            int const x = i % 9;
            int const y = i / 9;
            if (!field.At(x, y).isOpen || !field.At(x, y).around)
                continue;
            for (int k = 0; k < 9; ++k) {
                int const a = x + k % 3 - 1;
                int const b = y + k / 3 - 1;
                if (field.Has(a, b) && field.At(a, b).isMine && field.At(a, b).mark == MineField::Mark::None)
                    field.ToggleMark(a, b, false);
            }
            field.OpenAround(x, y);
            CHECK(field.GetState() != MineField::State::Lost); // all flags are right
        }
    }
}

TEST(SolitaireFollowsTheRules)
{
    using Game = SolitaireGame;
    Game game({ .draw = 3, .scoring = Game::Scoring::Standard, .isTimed = false }, 1);
    CHECK(game.At(Game::Stock).size() == 24);
    std::set<int> all;
    for (int pile = 0; pile < Game::PileCount; ++pile) {
        for (auto const& card : game.At(pile))
            all.insert(card.rank * 4 + int(card.suit));
    }
    CHECK(all.size() == 52);
    for (int i = 0; i < 7; ++i)
        CHECK(int(game.At(Game::Columns + i).size()) == i + 1 && game.At(Game::Columns + i).back().isUp);

    game.Draw();
    CHECK(game.At(Game::Waste).size() == 3 && game.Shown() == 3);
    game.Undo();
    CHECK(game.At(Game::Waste).empty());

    game.SetPile(Game::Columns, { { 13, Suit::Spades, false }, { 6, Suit::Hearts }, { 5, Suit::Clubs } });
    game.SetPile(Game::Columns + 1, { { 7, Suit::Spades } });
    game.SetPile(Game::Columns + 2, {});
    game.SetPile(Game::Columns + 3, { { 1, Suit::Hearts } });
    CHECK(!game.MayMove(Game::Columns, 2, Game::Columns + 2)); // only a king
    CHECK(!game.MayMove(Game::Columns, 3, Game::Columns + 1)); // the first one is closed
    CHECK(game.Move(Game::Columns, 2, Game::Columns + 1));
    CHECK(game.At(Game::Columns + 1).size() == 3);
    CHECK(game.TurnUp(Game::Columns));
    CHECK(game.Score() == 5);
    CHECK(!game.CanUndo()); // that would be cheating
    CHECK(game.Move(Game::Columns, 1, Game::Columns + 2));
    CHECK(game.MoveUp(Game::Columns + 3));
    CHECK(game.Score() == 15);
}

TEST(SolitaireInLasVegas)
{
    using Game = SolitaireGame;
    Game game({ .draw = 1, .scoring = Game::Scoring::Vegas, .isTimed = false }, 1, 100);
    CHECK(game.Score() == 48);
    for (int i = 0; i < 24; ++i)
        game.Draw();
    CHECK(game.At(Game::Stock).empty());
    CHECK(!game.MayTurnOver());
    game.Draw();
    CHECK(game.At(Game::Stock).empty());
}

TEST(FreeCellHasTheSameNumbers)
{
    // The first game, as it is known from Windows
    FreeCellGame game(1);
    Card const first[] = { { 11, Suit::Diamonds }, { 2, Suit::Diamonds }, { 9, Suit::Hearts }, { 11, Suit::Clubs }, { 5, Suit::Diamonds }, { 7, Suit::Hearts }, { 7, Suit::Clubs }, { 5, Suit::Hearts } };
    for (int i = 0; i < 8; ++i)
        CHECK(game.At(FreeCellGame::Columns + i).front() == first[i]);
    CHECK(game.At(FreeCellGame::Columns).size() == 7 && game.At(FreeCellGame::Columns + 7).size() == 6);
    // And the one from the virtual machine
    FreeCellGame other(6662);
    CHECK(other.At(FreeCellGame::Columns).front() == (Card { 2, Suit::Diamonds }));
    CHECK(other.At(FreeCellGame::Columns + 7).back() == (Card { 7, Suit::Spades }));
}

TEST(FreeCellCountsTheSpace)
{
    using Game = FreeCellGame;
    Game game(1);
    for (int i = 0; i < Game::PileCount; ++i)
        game.SetPile(i, { { 13, Suit::Clubs } });
    game.SetPile(Game::Columns, { { 9, Suit::Clubs }, { 8, Suit::Hearts }, { 7, Suit::Clubs }, { 6, Suit::Hearts } });
    game.SetPile(Game::Columns + 1, { { 10, Suit::Hearts } });
    int wanted = 0;
    CHECK(game.Movable(Game::Columns, Game::Columns + 1, &wanted) == 0);
    CHECK(wanted == 4);
    game.SetPile(Game::Cells, {});
    CHECK(game.Movable(Game::Columns, Game::Columns + 1) == 0);
    game.SetPile(Game::Columns + 2, {}); // twice as many
    CHECK(game.Movable(Game::Columns, Game::Columns + 1) == 4);
    CHECK(game.Movable(Game::Columns, Game::Columns + 2) == 2);
    CHECK(game.Move(Game::Columns, Game::Columns + 1));
    CHECK(game.At(Game::Columns + 1).size() == 5);
    game.Undo();
    CHECK(game.At(Game::Columns + 1).size() == 1);
}

TEST(SpiderTakesRuns)
{
    SpiderGame game(1, 3);
    CHECK(game.RowsLeft() == 5);
    CHECK(game.Column(0).size() == 6 && game.Column(9).size() == 5);
    CHECK(game.Score() == 500);
    CHECK(game.Deal());
    CHECK(game.RowsLeft() == 4);
    auto const saved = game.Save();
    auto const loaded = SpiderGame::Load(saved);
    CHECK(loaded && loaded->Save() == saved);
    CHECK(!SpiderGame::Load("4 500 0 1 2 3"));
    CHECK(!SpiderGame::Load(""));
    // One column has a queen to an ace, and the king is alone.
    std::string run = "12";
    for (int rank = 12; rank >= 1; --rank)
        run += " " + std::to_string(rank * 8 + 6 + 1);
    std::string text = "1 500 0 " + run + " 1 " + std::to_string(13 * 8 + 7);
    // The other 91 cards in the remaining columns, closed
    int left = 91;
    for (int i = 0; i < 8; ++i) {
        int const count = i < 7 ? 12 : left;
        left -= count;
        text += " " + std::to_string(count);
        for (int k = 0; k < count; ++k)
            text += " " + std::to_string(5 * 8 + 6);
    }
    text += " 0 0";
    auto made = SpiderGame::Load(text);
    CHECK(made.has_value());
    CHECK(made->Run(0) == 12);
    CHECK(!made->Hints().empty() && made->Hints().front().to == 1);
    CHECK(made->Move(0, 12, 1));
    CHECK(made->HasEmptyColumn());
    CHECK(made->TakeRun());
    CHECK(made->Done().size() == 1 && made->Score() == 599);
    made->Undo();
    CHECK(made->Done().empty() && made->Moves() == 2);
}

TEST(HeartsPlaysWholeGames)
{
    for (unsigned seed = 0; seed < 40; ++seed) {
        HeartsGame game(seed);
        int rounds = 0;
        while (!game.IsOver() && rounds++ < 100) {
            if (game.IsPassing()) {
                auto const& hand = game.Hand(0);
                auto const got = game.Pass({ hand[0], hand[5], hand[12] });
                CHECK(got.size() == 3);
                CHECK(std::find(game.Hand(0).begin(), game.Hand(0).end(), got[0]) != game.Hand(0).end());
            }
            while (!game.IsRoundOver()) {
                for (int i = 0; i < 4; ++i) {
                    auto const card = game.Choose();
                    CHECK(game.Check(game.Turn(), card) == HeartsGame::Refusal::None);
                    game.Play(card);
                }
                game.TakeTrick();
            }
            auto const points = game.RoundPoints();
            int const sum = points[0] + points[1] + points[2] + points[3];
            CHECK(sum == 26 || sum == 78);
            game.NextRound();
        }
        CHECK(game.IsOver());
    }
}
