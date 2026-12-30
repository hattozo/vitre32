// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QPixmap>
#include <QString>

namespace Vitre {

// The full name of the user or of somebody else, or the short one
QString UserName(QString const& login = {});
// What lies over a picture since Windows Vista: a frame with its shine, 64 pixels wide
QPixmap PictureFrame();
// Puts one's own picture where the login screen finds it, which may not look into the
// directories of the users. For whoever has none any more, it takes that one away.
void ShareUserPicture();
// 48 pixels wide and high: the user's own, or the one from the ISO
QPixmap UserPicture(QString const& login = {}, int size = 48);

}
