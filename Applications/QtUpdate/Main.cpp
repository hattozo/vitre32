// SPDX-License-Identifier: BSD-2-Clause
// SessionManager starts this if Qt is newer than the two parts of Vitre32 that depend on its
// version (LibVitreQtParts). There can be no taskbar and no lock without them, so nothing else
// is running yet. Returns 0 once they fit.
#include <LibVitreShell/RootDialog.h>

#include <QApplication>
#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileInfo>
#include <QLabel>
#include <QMessageBox>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QStyle>
#include <QVBoxLayout>

using namespace Vitre;

namespace {

class Window final : public QDialog {
    Q_OBJECT
public:
    explicit Window(QString command)
        : m_command(std::move(command))
    {
        setWindowTitle(tr("Vitre32 Setup"));
        auto* text = new QLabel(tr("Qt was updated to version %1, but this version of Vitre32 was built for another one. "
                                   "The desktop can't start like this.\n\n"
                                   "Vitre32 can build the two parts that depend on Qt again. That takes about ten seconds, and needs a C++ compiler. "
                                   "A newer package of Vitre32 does the same.")
                .arg(QLatin1String(qVersion())));
        text->setWordWrap(true);
        auto* icon = new QLabel;
        icon->setPixmap(style()->standardIcon(QStyle::SP_MessageBoxInformation).pixmap(32, 32));
        m_forAll = new QCheckBox(tr("For the &login screen and all users, too (asks for the password)"));
        m_forAll->setChecked(true);
        m_forAll->setVisible(!qEnvironmentVariableIsSet("VITRE_TEST_QT_PARTS") && QFileInfo::exists(QStringLiteral("/etc/systemd/system/display-manager.service"))
            && QFileInfo(QStringLiteral("/etc/systemd/system/display-manager.service")).symLinkTarget().contains(QLatin1String("vitre32")));
        m_progress = new QProgressBar;
        m_progress->setRange(0, 0);
        m_progress->setTextVisible(false);
        m_state = new QLabel;
        m_state->setWordWrap(true);
        m_state->setTextInteractionFlags(Qt::TextSelectableByMouse);
        auto* buttons = new QDialogButtonBox;
        m_build = buttons->addButton(tr("&Build Now"), QDialogButtonBox::ActionRole);
        m_build->setDefault(true);
        m_close = buttons->addButton(tr("&Log Off"), QDialogButtonBox::RejectRole);
        connect(m_build, &QPushButton::clicked, this, &Window::Build);
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

        auto* top = new QHBoxLayout;
        top->addWidget(icon, 0, Qt::AlignTop);
        top->addSpacing(8);
        top->addWidget(text, 1);
        auto* all = new QVBoxLayout(this);
        all->setContentsMargins(12, 12, 12, 12);
        all->addLayout(top);
        all->addSpacing(8);
        all->addWidget(m_forAll);
        all->addWidget(m_progress);
        all->addWidget(m_state);
        all->addStretch();
        all->addWidget(buttons);
        auto policy = m_progress->sizePolicy();
        policy.setRetainSizeWhenHidden(true);
        m_progress->setSizePolicy(policy);
        m_progress->hide();
        setFixedWidth(s_width);
        text->setMinimumHeight(text->heightForWidth(s_width - 2 * 12 - 32 - 8 - 2 * all->spacing()));
    }

private:
    static constexpr int s_width = 460;

    void Build()
    {
        m_build->setEnabled(false);
        m_close->setEnabled(false);
        m_progress->show();
        m_state->setText(tr("Building..."));
        auto* process = new QProcess(this);
        process->setProcessChannelMode(QProcess::MergedChannels);
        connect(process, &QProcess::errorOccurred, this, [this, process](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart)
                Ended(process, false);
        });
        connect(process, &QProcess::finished, this, [this, process](int code, QProcess::ExitStatus status) { Ended(process, status == QProcess::NormalExit && code == 0); });
        process->start(m_command, {});
    }

    void Ended(QProcess* process, bool isGood)
    {
        auto const said = QString::fromLocal8Bit(process->readAll()).trimmed();
        process->deleteLater();
        m_progress->hide();
        m_build->setEnabled(true);
        m_close->setEnabled(true);
        if (!isGood) {
            m_build->setText(tr("&Try Again"));
            m_state->setText(tr("It didn't work:") + QLatin1Char('\n') + (said.isEmpty() ? tr("the program for it is missing") : said.right(600)));
            adjustSize();
            return;
        }
        // The login screen can't read what belongs to one user, and must not trust it.
        if (!m_forAll->isHidden() && m_forAll->isChecked())
            RootDialog::Run(this, windowTitle(), tr("build these parts for the login screen"), { m_command, QStringLiteral("--force") });
        accept();
    }

    QString const m_command;
    QCheckBox* m_forAll;
    QProgressBar* m_progress;
    QLabel* m_state;
    QPushButton* m_build;
    QPushButton* m_close;
};

}

int main(int argc, char** argv)
{
    QApplication app(argc, argv);
    auto const own = QCoreApplication::applicationDirPath() + QStringLiteral("/RebuildQtParts");
    Window window(qEnvironmentVariable("VITRE_TEST_REBUILD", own));
    return window.exec() == QDialog::Accepted ? 0 : 1;
}

#include "Main.moc"
