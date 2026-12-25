// SPDX-License-Identifier: BSD-2-Clause
#include "ShutDownWindow.h"
#include "TurnOffWindow.h"

#include <LibVitreCore/Sound.h>
#include <LibVitreShell/Banner.h>
#include <LibVitreShell/Power.h>
#include <LibVitreShell/SwitchUser.h>
#include <LibVitreWayland/ShellClient.h>

#include <QApplication>
#include <QComboBox>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QTimer>
#include <QWhatsThis>

namespace Vitre {

enum Choice { LogOff, ShutDown, Restart, StandBy };
static constexpr char const* s_descriptions[] = {
    QT_TRANSLATE_NOOP("Vitre::ShutDownWindow", "Ends your session, leaving the computer running on full power."),
    QT_TRANSLATE_NOOP("Vitre::ShutDownWindow", "Ends your session and shuts down the computer so that you can safely turn off power."),
    QT_TRANSLATE_NOOP("Vitre::ShutDownWindow", "Ends your session, shuts down the computer, and starts it again."),
    QT_TRANSLATE_NOOP("Vitre::ShutDownWindow", "Maintains your session, keeping the computer running on low power with data still in memory."),
};

void ShutDownWindow::Open(ShellClient& shell, bool onlyLogOff)
{
    if (TurnOffWindow::IsAvailable()) {
        if (auto* screen = CoverScreen::Open(CoverScreen::Background::Fade, QStringLiteral("shut-down")))
            screen->Push(new TurnOffWindow(shell, onlyLogOff ? TurnOffWindow::Question::LogOff : TurnOffWindow::Question::TurnOff));
        return;
    }
    if (auto* screen = CoverScreen::Open(CoverScreen::Background::Dots, QStringLiteral("shut-down")))
        screen->Push(new ShutDownWindow(shell));
}

ShutDownWindow::ShutDownWindow(ShellClient& shell)
    : CoverWindow(tr("Shut Down Windows"), { 413, 244 }, true)
    , m_shell(shell)
    , m_choice(new QComboBox(Content()))
{
    // The positions are those of Windows 2000.
    (new Banner("ShutDownBanner"))->setParent(Content());
    auto* icon = new QLabel(Content());
    icon->setPixmap(QIcon::fromTheme(QStringLiteral("computer-shutdown"), QIcon::fromTheme(QStringLiteral("computer"))).pixmap(32, 32));
    icon->move(20, 86);
    auto* question = new QLabel(tr("What do you want the computer to do?"), Content());
    question->move(66, 88);
    m_choice->setGeometry(66, 111, 259, 21);
    m_choice->setAccessibleName(question->text());
    m_choice->addItem(tr("Log off"), LogOff);
    m_choice->addItem(tr("Shut down"), ShutDown);
    m_choice->addItem(tr("Restart"), Restart);
    if (!Power::CommandFor(Power::Action::StandBy).isEmpty())
        m_choice->addItem(tr("Stand by"), StandBy);
    auto* description = new QLabel(Content());
    description->setWordWrap(true);
    description->setAlignment(Qt::AlignTop);
    description->setGeometry(66, 142, 259, 42);
    connect(m_choice, &QComboBox::currentIndexChanged, description, [this, description] { description->setText(tr(s_descriptions[m_choice->currentData().toInt()])); });
    m_choice->setCurrentIndex(1);

    auto const button = [this](QString const& text, int x) {
        auto* result = new QPushButton(text, Content());
        result->setGeometry(x, 210, 75, 23);
        return result;
    };
    auto* ok = button(tr("OK"), 164);
    auto* cancel = button(tr("Cancel"), 245);
    auto* help = button(tr("&Help"), 326);
    ok->setDefault(true);
    ok->setAutoDefault(true);
    connect(ok, &QPushButton::clicked, this, &ShutDownWindow::Accept);
    connect(cancel, &QPushButton::clicked, this, &ShutDownWindow::Leave);
    connect(help, &QPushButton::clicked, this, [this, help] {
        QStringList lines;
        for (int i = 0; i < m_choice->count(); ++i)
            lines << QStringLiteral("<b>%1</b><br>%2").arg(m_choice->itemText(i), tr(s_descriptions[m_choice->itemData(i).toInt()]));
        QWhatsThis::showText(help->mapToGlobal(QPoint(0, 0)), lines.join(QStringLiteral("<br><br>")), help);
    });
    m_choice->setFocus();
}

void ShutDownWindow::Accept()
{
    int const chosen = m_choice->currentData().toInt();
    if (chosen == LogOff) {
        m_shell.LogOut();
        return;
    }
    auto const action = chosen == Restart ? Power::Action::Restart : chosen == StandBy ? Power::Action::StandBy : Power::Action::ShutDown;
    Do(action);
    Screen().close();
}

void ShutDownWindow::Do(Power::Action action)
{
    // Once this screen is gone
    QTimer::singleShot(0, qApp, [action] {
        if (action != Power::Action::StandBy && SwitchUser::AreOthersLoggedOn()
            && QMessageBox::warning(nullptr, tr("Shut Down Windows"), tr("Other people are logged on to this computer. Shutting down Windows might cause them to lose data.\n\nDo you want to continue shutting down?"), QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
            return;
        // The whole sound, as nothing plays any more once the system goes down.
        auto const wait = action == Power::Action::StandBy ? std::chrono::milliseconds(0) : Sound::PlayAtEnd("SystemExit");
        QTimer::singleShot(wait, qApp, [action] { Power::Do(action); });
    });
}

}
