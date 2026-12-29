// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QFont>
#include <QRect>
#include <QString>

class QPainter;

namespace Vitre {

// Translates the texts of our programs (see LibVitreCore/Language.h), and only our own
// windows in those of others. The platform theme calls it.
void InstallLanguage();

// How the clock of the taskbar shows the time, unless the user has chosen something
QString UsualClockFormat();

// Windows has dialogs of other sizes in other languages, and ours have the same. So a text
// that is larger than its place gets narrower letters, but never in English.
QFont FittedFont(QFont const& font, QRect const& place, int flags, QString const& text);
void DrawFitted(QPainter& painter, QRect const& place, int flags, QString const& text);

// "Segoe UI" and the like, or what stands for it in the current language
QString FamilyForLanguage(char const* family);

}
