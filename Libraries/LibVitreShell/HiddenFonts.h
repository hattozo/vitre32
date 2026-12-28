// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QString>
#include <QStringList>

class QFontComboBox;

namespace Vitre {

// Fonts that the lists of our programs leave out, as "Fonts" of Windows 7 has it. They can
// be used all the same, as in documents that name them.
//   [Fonts] Hidden, Shown      by the user, families separated by commas (%2C and %25)
//   [Fonts] HideByLanguage     those without letters of the user's language, unless false
class HiddenFonts {
public:
    HiddenFonts();
    bool Contains(QString const& family) const;
    bool IsByLanguage() const { return m_isByLanguage; }

    static void Set(QStringList const& families, bool isHidden);
    static void SetByLanguage(bool);
    static void Restore(); // as if nobody had chosen anything
    static void LeaveOut(QFontComboBox&); // of its list

private:
    QStringList m_hidden;
    QStringList m_shown;
    bool m_isByLanguage { true };
};

}
