// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QList>
#include <QPointer>
#include <QWidget>

class QDialog;

namespace Vitre {

// As User Account Control does it in Windows Vista: the screens turn dim, and nothing
// but the dialog can be used until it is answered.
class SecureScreen final {
public:
    // Shows the dialog there and waits for the answer. Without a compositor that can do
    // it, and before Windows Vista, it is an ordinary window.
    static int Exec(QDialog&);

private:
    class Cover;
};

}
