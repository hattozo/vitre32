// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QByteArray>

class QTextDocument;

namespace Vitre::RichText {

// Rich Text Format, as far as WordPad has use for it: letters, colors, paragraphs, bullets
// and tabs. What it doesn't know is left out, and so are pictures and objects, whose
// number is returned with the text. A file may be broken in any way.
struct Loaded {
    bool isGood { false };
    int leftOut { 0 };
};
Loaded Read(QByteArray const&, QTextDocument&);
QByteArray Write(QTextDocument const&);

}
