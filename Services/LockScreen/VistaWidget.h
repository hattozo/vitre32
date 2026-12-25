// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Authenticator.h"

#include <LibVitreShell/LogonView.h>

namespace Vitre {

// A locked screen as Windows Vista shows it
class VistaWidget final : public LogonView {
    Q_OBJECT
public:
    explicit VistaWidget(Authenticator&);

Q_SIGNALS:
    void SwitchWanted(); // to the login screen

private:
    void Ask();

    Authenticator& m_authenticator;
    User m_user;
};

}
