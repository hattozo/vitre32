// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QImage>
#include <QPixmap>
#include <QPoint>
#include <QString>

#include <random>
#include <vector>

class QPainter;
class QWidget;

namespace Vitre {

enum class Suit { Clubs, Diamonds, Hearts, Spades };

struct Card {
    int rank { 1 }; // from ace to king
    Suit suit { Suit::Clubs };
    bool isUp { true };

    bool IsRed() const { return suit == Suit::Diamonds || suit == Suit::Hearts; }
    bool IsSame(Card const& other) const { return rank == other.rank && suit == other.suit; }
    bool operator==(Card const&) const = default;
};
using Pile = std::vector<Card>;

// 52 of them, or as many as `decks` have
Pile Deck(int decks = 1);
template<typename Random>
void Shuffle(Pile& pile, Random& random)
{
    for (std::size_t i = pile.size(); i > 1; --i)
        std::swap(pile[i - 1], pile[std::uniform_int_distribution<std::size_t>(0, i - 1)(random)]);
}

// The pictures of cards.dll from the ISO, or some drawn here.
namespace CardPictures {
inline constexpr int Width = 71;
inline constexpr int Height = 96;

QPixmap const& Face(Card const&);
// Those that Windows has, from 54 to 65
QPixmap const& Back(int number);
inline constexpr int FirstBack = 54;
inline constexpr int LastBack = 65;
// By its name among the imported bitmaps, with the corners of a card.
QPixmap Special(char const* name);
// The cards of Windows Vista come from sheets, and there are several decks of them,
// each with one back. Those before have none.
bool HasDecks();
int DeckCount();
QString NameOfDeck(int);
void SetDeck(int);
// A row of cards in the look of each deck, for choosing one
QPixmap Sample(int deck);
void Draw(QPainter&, QPoint, Card const&, int back, bool isMarked = false); // marked: inverted
// An empty place of Solitaire
void DrawPlace(QPainter&, QPoint, bool isOpen = false); // open: without a lower edge, only since Windows Vista
// What the user chose for all of these games, and the window "Change Appearance",
// which exists since Windows Vista. Returns whether something is new.
void LoadAppearance();
bool ChooseAppearance(QWidget* parent);
// The table, in the color that the game had before Windows Vista
void DrawTable(QPainter&, QRect const&, QColor const&);
}

}
