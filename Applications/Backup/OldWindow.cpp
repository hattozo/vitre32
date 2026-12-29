// SPDX-License-Identifier: BSD-2-Clause
#include "Places.h"
#include "Windows.h"
#include "WizardFrame.h"

#include <LibVitreBackup/Progress.h>
#include <LibVitreBackup/Store.h>
#include <LibVitreCore/XdgPaths.h>

#include <QApplication>
#include <QCoreApplication>
#include <QFile>
#include <QIcon>
#include <QLabel>
#include <QMainWindow>
#include <QMenuBar>
#include <QMessageBox>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QTabWidget>
#include <QTimer>

namespace Vitre {

static auto const Tr = BackupText;

namespace {

bool IsOf2000() { return !XdgPaths::IsSince("XP"); }

void RunOwn(char const* what) { QProcess::startDetached(QCoreApplication::applicationFilePath(), { QString::fromLatin1(what) }); }

// The first page of the backup program that Windows had until XP, with its three wizards
class OldWindow final : public QMainWindow {
public:
    OldWindow()
    {
        setWindowTitle(IsOf2000() ? Tr("Backup") : Tr("Backup Utility"));
        setWindowIcon(QIcon::fromTheme(QStringLiteral("vitre32-backup-restore"), QIcon::fromTheme(QStringLiteral("drive-harddisk"))));
        setFixedSize(600, 430);
        auto* tabs = new QTabWidget;
        setCentralWidget(tabs);
        auto* welcome = new QWidget;
        tabs->addTab(welcome, Tr("Welcome"));
        auto* title = WizardFrame::Text(welcome, IsOf2000() ? Tr("Welcome to the Windows 2000 Backup and Recovery Tools") : Tr("Welcome to the Backup Utility Advanced Mode"), 24, 18, 540);
        QFont large(QStringLiteral("Verdana"));
        large.setPixelSize(16);
        large.setBold(true);
        title->setFont(large);
        title->setFixedHeight(24);
        int y = 62;
        auto const add = [&](char const* icon, QString const& name, QString const& about, char const* what) {
            auto* button = new QPushButton(QIcon::fromTheme(QLatin1String(icon), QIcon::fromTheme(QStringLiteral("drive-harddisk"))), QString(), welcome);
            button->setIconSize({ 32, 32 });
            button->setGeometry(24, y, 50, 46);
            button->setAccessibleName(QString(name).remove(QLatin1Char('&')));
            connect(button, &QPushButton::clicked, this, [what] { RunOwn(what); });
            auto* label = WizardFrame::Text(welcome, name, 90, y, 460);
            auto bold = label->font();
            bold.setBold(true);
            label->setFont(bold);
            label->setTextFormat(Qt::AutoText);
            label->setBuddy(button);
            WizardFrame::Text(welcome, about, 90, y + 16, 470);
            y += 74;
        };
        add("vitre32-backup", Tr("&Backup Wizard"), Tr("The Backup wizard helps you create a backup of your programs and files so you can prevent data loss and damage caused by disk failures, power outages, virus infections, and other potentially damaging events."), "setup");
        add("vitre32-restore-files", Tr("&Restore Wizard"), Tr("The Restore wizard helps you restore your previously backed-up data in the event of a hardware failure, accidental erasure, or other data loss or damage."), "restore");
        add("vitre32-system-image", Tr("&Automated System Recovery Wizard"), Tr("The ASR Preparation wizard helps you create a system image, with which System Recovery Options can restore this computer after a major failure."), "image");

        // What the scheduler of the original showed on a page of its own
        m_state = WizardFrame::Text(welcome, {}, 24, 296, 540);
        m_state->setFixedHeight(44);
        m_bar = new QProgressBar(welcome);
        m_bar->setGeometry(24, 342, 430, 16);
        m_now = WizardFrame::Button(welcome, Tr("Back up &now"), 464, 338, 100);
        connect(m_now, &QPushButton::clicked, this, [this] {
            if (Backup::Progress::Load())
                Backup::Progress::Stop();
            else
                RunOwn("now");
        });

        auto* job = menuBar()->addMenu(Tr("&Job"));
        job->addAction(Tr("S&tart"), this, [] { RunOwn("now"); });
        job->addSeparator();
        job->addAction(Tr("E&xit"), this, &QWidget::close);
        auto* tools = menuBar()->addMenu(Tr("&Tools"));
        tools->addAction(Tr("&Backup Wizard"), this, [] { RunOwn("setup"); });
        tools->addAction(Tr("&Restore Wizard"), this, [] { RunOwn("restore"); });
        tools->addAction(Tr("&ASR Wizard"), this, [] { RunOwn("image"); });
        tools->addSeparator();
        tools->addAction(Tr("Create a system repair &disc..."), this, [] { RunOwn("repair-disc"); });
        tools->addAction(Tr("&Manage space..."), this, [] { RunOwn("space"); });
        connect(&m_timer, &QTimer::timeout, this, &OldWindow::Look);
        m_timer.start(1000);
        Look();
    }

private:
    void Look()
    {
        auto const plan = Backup::Plan::Load();
        auto const now = Backup::Progress::Load();
        auto const last = Backup::Outcome::Load();
        QString state;
        if (!plan.IsSet())
            state = Tr("Windows Backup has not been set up.");
        else if (now)
            state = Tr("Backup in progress...");
        else
            state = Tr("Last backup: %1").arg(last.result == Backup::Outcome::Result::None ? Tr("Never") : last.result == Backup::Outcome::Result::Failed ? Tr("The last backup did not complete successfully.") + QLatin1Char(' ') + Said(last.error) : DateText(last.time)) + QLatin1Char('\n') + Tr("Schedule:") + QLatin1Char(' ') + ScheduleText(plan.schedule);
        m_state->setText(state);
        m_bar->setVisible(now.has_value());
        m_bar->setValue(now ? now->percent : 0);
        m_now->setVisible(plan.IsSet());
        m_now->setText(now ? Tr("&Stop backup") : Tr("Back up &now"));
    }

    QLabel* m_state;
    QProgressBar* m_bar;
    QPushButton* m_now;
    QTimer m_timer;
};

}

void ShowOldBackup()
{
    OldWindow window;
    window.show();
    QApplication::exec();
}

}
