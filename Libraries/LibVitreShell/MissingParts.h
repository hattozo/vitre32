// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QDialog>
#include <QStringList>

class QCheckBox;

namespace Vitre {

// Other software that parts of the desktop need, and that may not be installed.
struct OptionalPart {
    char const* id; // such as "wine"
    char const* name;
    char const* purpose; // a sentence, for the user
    bool atStart;        // nothing else would tell that it is missing
};

class MissingParts {
public:
    static OptionalPart const* Find(QString const& id);
    static bool IsInstalled(QString const& id);
    // All that are missing and that nothing else asks for.
    static QStringList AtStart();
    // The command that installs them here. Empty if that is not known.
    static QStringList InstallCommand(QStringList const& ids);

    // The instruments for MIDI files: those of Windows from the user's ISO, or a
    // sound font of the system. Empty if there are none.
    static QString MidiInstruments();
    static QString NtfsFix(); // where the program of that name is

    // True if it is there. Otherwise this offers to install it, and returns
    // false: that takes a while, and the user has to try again afterwards.
    static bool Require(QString const& id, QWidget* parent = nullptr);
};

// Names what is missing and installs it in a terminal, where the package
// manager shows what it will do and asks for the password.
class MissingPartsDialog final : public QDialog {
    Q_OBJECT
public:
    explicit MissingPartsDialog(QStringList const& ids, QWidget* parent = nullptr);
    // For the one at the start of the session
    void OfferToForget();
    bool IsForgotten() const;

private:
    QCheckBox* m_forget;
};

}
