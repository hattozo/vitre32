// SPDX-License-Identifier: BSD-2-Clause
// "Boot Screen", which no version of Windows has: what is to be seen while the computer
// starts. In 2000 and XP it is a property sheet like the others of that time.
#include "Widgets.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/BootSettings.h>
#include <LibVitreShell/Launcher.h>
#include <LibVitreShell/RootDialog.h>

#include <QComboBox>
#include <QCoreApplication>
#include <QFrame>
#include <QGroupBox>
#include <QTimer>

namespace Vitre {

namespace {

class BootTab final : public SettingsTab {
    Q_OBJECT
public:
    BootTab()
        : m_now(BootSettings::Read())
    {
        auto* frame = new QFrame(this);
        frame->setFrameStyle(int(QFrame::Panel) | int(QFrame::Sunken));
        frame->setLineWidth(2);
        frame->setGeometry(67, 14, 244, 139);
        m_preview = new BootPreview(BootSettings::EditionOf(m_now.version), frame);
        m_preview->setGeometry(2, 2, 240, 135);
        (new QGroupBox(tr("While the computer starts"), this))->setGeometry(13, 164, 353, 118);
        m_show = new QCheckBox(tr("&Show the boot screen"), this);
        m_show->setGeometry(25, 184, 330, 17);
        Text(this, tr("Version:"), 42, 210, 60);
        m_version = new QComboBox(this);
        m_version->setAccessibleName(tr("Version"));
        m_version->setGeometry(106, 205, 246, 21);
        m_now.Fill(*m_version);
        m_hide = new QCheckBox(tr("&Hide the messages of the kernel before it"), this);
        m_hide->setGeometry(25, 236, 330, 17);
        Text(this, tr("This adds the option \"quiet\" to the settings of the boot loader."), 42, 256, 316);
        auto const problem = m_now.Problem();
        Text(this, problem.isEmpty() ? tr("Changes need the password of an administrator, and can take a minute.") : problem, 13, 290, 353, 46);
        m_show->setEnabled(m_now.hasLogin);
        m_hide->setEnabled(m_now.canHide);
        connect(m_version, &QComboBox::activated, this, &BootTab::Change);
        connect(m_show, &QCheckBox::clicked, this, &BootTab::Change);
        connect(m_hide, &QCheckBox::clicked, this, &BootTab::Change);
    }
    void Load(ConfigFile const&) override
    {
        m_show->setChecked(m_now.isOn);
        m_hide->setChecked(m_now.isQuiet);
        m_version->setEnabled(m_now.isOn);
        m_preview->SetIsOn(m_now.isOn);
        // Then OK and Apply have something to do already.
        if (m_now.CanRenew())
            QTimer::singleShot(0, this, &BootTab::Modified);
    }
    // All of it belongs to the computer, so nothing is left for the settings of the user.
    bool Confirm() override
    {
        auto const command = m_now.CommandFor(m_show->isChecked(), m_hide->isChecked(), m_version->currentData().toString());
        if (command.isEmpty())
            return true;
        bool const worked = RootDialog::Run(this, tr("Boot Screen"), tr("change what is shown while the computer starts"), command);
        // Half of it may have been done.
        m_now = BootSettings::Read();
        return worked;
    }
    void Save(ConfigFile&) override { }

private:
    void Change()
    {
        m_version->setEnabled(m_show->isChecked());
        m_preview->SetEdition(BootSettings::EditionOf(m_version->currentData().toString()));
        m_preview->SetIsOn(m_show->isChecked());
        Q_EMIT Modified();
    }

    BootSettings m_now;
    BootPreview* m_preview;
    QComboBox* m_version;
    QCheckBox* m_show;
    QCheckBox* m_hide;
};

}

void ShowBoot()
{
    // Since Windows Vista, it is a page of the Control Panel.
    if (XdgPaths::IsSince("Vista")) {
        Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/FileManager"), QStringLiteral("control:/BootScreen") });
        QTimer::singleShot(0, qApp, &QCoreApplication::quit);
        return;
    }
    auto* window = new SettingsWindow(BootTab::tr("Boot Screen Properties"));
    window->setAttribute(Qt::WA_DeleteOnClose);
    window->SetSize(398, 423);
    window->AddTab(new BootTab, BootTab::tr("General"), QStringLiteral("general"));
    window->show();
}

}

#include "Boot.moc"
