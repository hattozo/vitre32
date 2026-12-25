// SPDX-License-Identifier: BSD-2-Clause
#include "VistaWidget.h"

#include <LibVitreShell/Account.h>
#include <LibVitreShell/SwitchUser.h>

namespace Vitre {

VistaWidget::VistaWidget(Authenticator& authenticator)
    : m_authenticator(authenticator)
    , m_user { UserName(), UserPicture({}, 126), tr("Locked") }
{
    setWindowTitle(tr("Unlock Computer"));
    Ask();
    connect(this, &LogonView::PasswordEntered, this, [this] {
        if (m_authenticator.IsBusy() || Password().isEmpty())
            return;
        auto const password = Password();
        ShowStatus(tr("Please wait...")); // PAM takes a moment after a wrong password
        m_authenticator.Check(password);
    });
    connect(&authenticator, &Authenticator::Checked, this, [this](Authenticator::Answer answer) {
        if (answer == Authenticator::Answer::Right)
            ShowStatus(tr("Welcome"));
        else
            ShowMessage(answer == Authenticator::Answer::Wrong ? tr("The user name or password is incorrect.") : tr("The password could not be checked."), true);
    });
    connect(this, &LogonView::MessageClosed, this, &VistaWidget::Ask);
    // The button below, but Escape only empties the field.
    connect(this, &LogonView::Canceled, this, [this](bool isButton) {
        if (isButton)
            Q_EMIT SwitchWanted();
        else
            Ask();
    });
}

void VistaWidget::Ask() { ShowPassword(m_user, SwitchUser::IsAvailable() ? tr("S&witch User") : QString()); }

}
