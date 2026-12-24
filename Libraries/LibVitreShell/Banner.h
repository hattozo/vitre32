// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QPixmap>
#include <QWidget>

namespace Vitre {

// The picture on top of some dialogs, with a line below it: one of Bitmaps/
// that came from the user's ISO, or a plain one with the name of the desktop.
class Banner final : public QWidget {
public:
    explicit Banner(char const* bitmap);

protected:
    void paintEvent(QPaintEvent*) override;

private:
    QPixmap m_picture;
    QPixmap m_line;
};

// A bitmap from the user's ISO. Null without one.
QPixmap ImportedBitmap(char const* name);

}
