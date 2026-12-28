// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreMedia/JumpSlider.h>

#include <QColor>
#include <QIcon>
#include <QPixmap>

namespace Vitre {

// The pictures of Media Player 9, by their numbers in Windows XP, and its colors
namespace NineSkin {
bool IsAvailable(); // Windows XP, with an import that has them, and the user wants it
void SetWanted(bool);
QPixmap const& Piece(int number); // without what is pink
QImage const& Map(int number);    // says with colors where the buttons are
QIcon Tool(int number);
QIcon Small(int number); // of the list of places
QRgb ColorAt(QImage const& map, QPoint);

inline constexpr QColor Header { 0x60, 0x71, 0xbf };
inline constexpr QColor Panel { 0x39, 0x44, 0x72 };
inline constexpr QColor Dark { 0x21, 0x27, 0x41 };
inline constexpr QColor Line { 0x71, 0x71, 0x7b };
inline constexpr QColor Bright { 0x89, 0xe1, 0x16 };
inline constexpr QColor Stripe { 0x77, 0x8c, 0xec };
}

class NineSlider final : public JumpSlider {
    Q_OBJECT
public:
    enum class Kind { Position, Volume };
    explicit NineSlider(Kind);

protected:
    void paintEvent(QPaintEvent*) override;
    void enterEvent(QEnterEvent*) override { update(); }
    void leaveEvent(QEvent*) override { update(); }

private:
    Kind m_kind;
};

}
