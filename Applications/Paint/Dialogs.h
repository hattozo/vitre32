// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QSize>

#include <optional>

class QWidget;

namespace Vitre {

// Each returns what the user wants, or nothing.
struct FlipOrRotate {
    bool horizontal { false };
    bool vertical { false };
    int degrees { 0 };
};
std::optional<FlipOrRotate> AskForFlipOrRotate(QWidget*);

struct StretchAndSkew {
    int stretchHorizontal { 100 }; // percent
    int stretchVertical { 100 };
    int skewHorizontal { 0 }; // degrees
    int skewVertical { 0 };
};
std::optional<StretchAndSkew> AskForStretchAndSkew(QWidget*);

struct Attributes {
    QSize size;
    bool blackAndWhite { false };
};
std::optional<Attributes> AskForAttributes(QWidget*, QSize size, QString const& file);

}
