// SPDX-License-Identifier: BSD-2-Clause
#include "ChangeDialog.h"

#include <LibVitreCore/Sound.h>
#include <LibVitreShell/TaskProgress.h>
#include <LibVitreShell/HumanSize.h>
#include <LibVitreShell/Launcher.h>

#include <QCheckBox>
#include <QCloseEvent>
#include <QCoreApplication>
#include <QFontDatabase>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <unistd.h>

namespace Vitre {

using Action = PackageBackend::Action;
using Kind = PackageChange::Kind;

static bool Installs(Action action) { return action == Action::Install || action == Action::InstallFiles; }
static bool Removes(Action action) { return action == Action::Remove || action == Action::RemoveOnly; }

ChangeDialog::ChangeDialog(QList<PackageStep> steps, QHash<QString, QHash<QString, QString>> installed, QWidget* parent)
    : QDialog(parent)
    , m_steps(std::move(steps))
    , m_installed(std::move(installed))
    , m_text(new QLabel)
    , m_list(new QTreeWidget)
    , m_keep(new QCheckBox(tr("&Keep dependencies: remove nothing but the package itself")))
    , m_warning(new QLabel)
    , m_space(new QWidget)
    , m_passwordRow(new QWidget)
    , m_password(new QLineEdit)
    , m_progress(new QProgressBar)
    , m_log(new QPlainTextEdit)
    , m_showFiles(new QPushButton(tr("View Build &Files...")))
    , m_details(new QPushButton(tr("&Details >>")))
    , m_ok(new QPushButton)
    , m_cancel(new QPushButton(tr("Cancel")))
{
    auto const action = m_steps.first().action;
    setWindowTitle(Installs(action) ? tr("Install Packages") : Removes(action) ? tr("Remove Packages") : action == Action::UpdateAll ? tr("Update Everything") : tr("Check for Updates"));
    m_ok->setText(Installs(action) ? tr("&Install") : Removes(action) ? tr("&Remove") : action == Action::UpdateAll ? tr("&Update") : tr("&Check"));

    m_text->setWordWrap(true);
    m_text->setTextFormat(Qt::PlainText);
    m_list->setHeaderLabels({ tr("Change"), tr("Package"), tr("Version"), tr("Size") });
    m_list->headerItem()->setTextAlignment(3, Qt::AlignRight | Qt::AlignVCenter);
    m_list->setRootIsDecorated(false);
    m_list->setUniformRowHeights(true);
    m_list->setSelectionMode(QAbstractItemView::NoSelection);
    m_list->header()->setStretchLastSection(false);
    m_list->header()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_list->setColumnWidth(0, 76);
    m_list->setColumnWidth(2, 130);
    m_list->setColumnWidth(3, 64);
    m_warning->setWordWrap(true);
    m_warning->setTextFormat(Qt::PlainText);
    auto* passwordRow = new QHBoxLayout(m_passwordRow);
    passwordRow->setContentsMargins(0, 0, 0, 0);
    auto* label = new QLabel(tr("Your &password:"));
    label->setBuddy(m_password);
    m_password->setEchoMode(QLineEdit::Password);
    m_password->setContextMenuPolicy(Qt::NoContextMenu);
    passwordRow->addWidget(label);
    passwordRow->addWidget(m_password, 1);
    m_progress->setTextVisible(false);
    TaskProgress::Follow(*m_progress);
    m_progress->setFixedHeight(18);
    m_log->setReadOnly(true);
    m_log->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_log->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));

    auto* buttons = new QHBoxLayout;
    buttons->setSpacing(6);
    buttons->addWidget(m_showFiles);
    buttons->addWidget(m_details);
    buttons->addStretch(1);
    for (auto* button : { m_showFiles, m_details, m_ok, m_cancel }) {
        button->setFixedHeight(23);
        button->setMinimumWidth(75);
        button->setAutoDefault(false);
    }
    buttons->addWidget(m_ok);
    buttons->addWidget(m_cancel);
    m_ok->setDefault(true);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(11, 11, 11, 11);
    layout->setSpacing(8);
    layout->addWidget(m_text);
    layout->addWidget(m_progress);
    layout->addWidget(m_list, 1);
    layout->addWidget(m_log, 1);
    layout->addWidget(m_space, 1);
    layout->addWidget(m_keep);
    layout->addWidget(m_warning);
    layout->addWidget(m_passwordRow);
    layout->addLayout(buttons);
    resize(460, 330); // on a small screen, too

    connect(m_ok, &QPushButton::clicked, this, &ChangeDialog::Go);
    connect(m_cancel, &QPushButton::clicked, this, &ChangeDialog::reject);
    connect(m_keep, &QCheckBox::toggled, this, [this](bool keep) {
        for (auto& step : m_steps)
            step.action = keep ? Action::RemoveOnly : Action::Remove;
        LookAt(0); // the list shows what that changes
    });
    connect(m_showFiles, &QPushButton::clicked, this, [this] {
        for (auto const& file : m_files.mid(0, 12))
            Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/Notepad"), file });
    });
    connect(m_details, &QPushButton::clicked, this, [this] {
        bool const show = m_log->isHidden();
        m_log->setVisible(show);
        m_list->setVisible(!show && m_list->topLevelItemCount() > 0);
        m_space->setVisible(m_list->isHidden() && !show);
        m_details->setText(show ? tr("&Details <<") : tr("&Details >>"));
    });
    connect(&m_command, &RootCommand::Wrote, this, [this](QString const& line) {
        m_log->appendPlainText(line);
        if (auto const text = line.trimmed(); m_stage == Stage::Working && !text.isEmpty())
            m_text->setText(fontMetrics().elidedText(text, Qt::ElideRight, width() - 30));
    });
    connect(&m_command, &RootCommand::WrongPassword, this, [this] {
        m_password->clear();
        SetStage(m_stage == Stage::Looking ? Stage::Password : Stage::Preview);
        m_warning->setText(tr("The password is wrong, or you may not administer this computer."));
        m_warning->show();
        m_password->setFocus();
    });
    connect(&m_command, &RootCommand::Finished, this, [this](int code) {
        if (m_stage == Stage::Looking) {
            Looked(m_step, m_command.Output(), code);
            return;
        }
        if (code != 0) {
            Fail(tr("This did not work. The last messages are below."));
            return;
        }
        m_hasChanged = true;
        Work(m_step + 1);
    });

    bool const asksFirst = NeedsRoot() && RootCommand::NeedsPassword() && std::any_of(m_steps.begin(), m_steps.end(), [](auto const& step) { return step.backend->SimulationNeedsRoot(); });
    if (asksFirst)
        SetStage(Stage::Password);
    else
        LookAt(0);
}

bool ChangeDialog::NeedsRoot() const
{
    return std::any_of(m_steps.begin(), m_steps.end(), [](auto const& step) { return step.backend->NeedsRoot(step.action, step.packages); });
}

void ChangeDialog::SetStage(Stage stage)
{
    m_stage = stage;
    bool const isPreview = stage == Stage::Preview;
    m_progress->setVisible(stage == Stage::Looking || stage == Stage::Working);
    m_progress->setRange(0, 0);
    m_list->setVisible(isPreview && m_count > 0);
    m_keep->setVisible(isPreview && Removes(m_steps.first().action) && std::any_of(m_steps.begin(), m_steps.end(), [](auto const& step) { return step.backend->CanKeepDependencies(); }));
    m_log->setVisible(m_hasFailed);
    m_space->setVisible(m_list->isHidden() && m_log->isHidden());
    m_details->setVisible(stage == Stage::Working || stage == Stage::Done);
    m_details->setText(m_log->isHidden() ? tr("&Details >>") : tr("&Details <<"));
    m_warning->setVisible(isPreview && !m_warning->text().isEmpty());
    m_showFiles->setVisible(isPreview && !m_files.isEmpty());
    m_passwordRow->setVisible((isPreview || stage == Stage::Password) && NeedsRoot() && RootCommand::NeedsPassword());
    m_ok->setVisible(isPreview || stage == Stage::Password);
    m_ok->setEnabled(true);
    m_cancel->setText(stage == Stage::Done ? tr("Close") : tr("Cancel"));
    m_cancel->setEnabled(stage != Stage::Working);
    if (stage == Stage::Done) {
        m_cancel->setDefault(true);
        m_cancel->setFocus();
    } else if (!m_passwordRow->isHidden()) {
        m_password->setFocus();
    }
    if (stage == Stage::Password)
        m_text->setText(tr("%1 can only tell an administrator what this would change. Type your password to see that. Nothing is changed yet.").arg(m_steps.first().backend->Name()));
    else if (stage == Stage::Looking)
        m_text->setText(tr("Finding out what this would change..."));
}

void ChangeDialog::Go()
{
    if (m_stage == Stage::Password) {
        LookAt(0);
        return;
    }
    if (m_stage != Stage::Preview)
        return;
    if (NeedsRoot() && ::geteuid() != 0 && !RootCommand::HasSudo()) {
        // Others, such as su and doas, only talk to a terminal.
        for (auto const& step : m_steps) {
            QStringList words;
            for (auto word : step.backend->Perform(step.action, step.packages))
                words << QLatin1Char('\'') + word.replace(QLatin1Char('\''), QLatin1String("'\\''")) + QLatin1Char('\'');
            if (!words.isEmpty())
                Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/Terminal"), QStringLiteral("-k"), QStringLiteral("-e"), QStringLiteral("su"), QStringLiteral("root"), QStringLiteral("-c"), words.join(QLatin1Char(' ')) });
        }
        accept();
        return;
    }
    m_warning->clear();
    Work(0);
}

// The preview

void ChangeDialog::LookAt(int number)
{
    SetStage(Stage::Looking);
    m_step = number;
    if (number == 0) {
        m_list->clear();
        m_removed.clear();
        m_changed.clear();
        m_total = 0;
        m_count = 0;
    }
    if (number >= m_steps.size()) {
        Warn();
        SetStage(Stage::Preview);
        if (m_steps.first().action == Action::Refresh)
            m_text->setText(tr("This looks for new versions of all packages. Nothing is installed yet."));
        else if (m_count == 0)
            m_text->setText(tr("There is nothing to change."));
        else
            m_text->setText((m_count == 1 ? tr("One package will be changed") : tr("These %1 packages will be changed").arg(m_count))
                + (m_total > 0 && !Removes(m_steps.first().action) ? QStringLiteral(" (%1):").arg(HumanSize(m_total)) : QStringLiteral(":")));
        bool const canGo = m_steps.first().action == Action::Refresh || m_count > 0;
        m_ok->setVisible(canGo);
        m_passwordRow->setVisible(canGo && !m_passwordRow->isHidden());
        return;
    }
    auto const& step = m_steps[number];
    auto command = step.backend->Simulate(step.action, step.packages);
    if (command.isEmpty()) {
        Add(*step.backend, AsAsked(step));
        QMetaObject::invokeMethod(this, [this, number] { LookAt(number + 1); }, Qt::QueuedConnection);
        return;
    }
    if (step.backend->SimulationNeedsRoot()) {
        m_command.Start(command, true, m_password->text());
        return;
    }
    auto* process = new QProcess(this);
    auto environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
    process->setProcessEnvironment(environment);
    connect(process, &QProcess::finished, this, [this, process, number](int code) {
        process->deleteLater();
        auto const output = process->readAllStandardOutput();
        Looked(number, output.trimmed().isEmpty() ? process->readAllStandardError() : output, code);
    });
    connect(process, &QProcess::errorOccurred, this, [this, process](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            Fail(process->errorString());
    });
    process->start(command.takeFirst(), command);
    process->closeWriteChannel();
}

// All that is known without the package manager's own answer
QList<PackageChange> ChangeDialog::AsAsked(PackageStep const& step) const
{
    QList<PackageChange> changes;
    for (auto const& package : step.packages)
        changes << PackageChange { Installs(step.action) ? Kind::Install : Removes(step.action) ? Kind::Remove : Kind::Upgrade, package.id, package.newVersion.isEmpty() ? package.version : package.newVersion, package.size };
    return changes;
}

void ChangeDialog::Looked(int number, QByteArray const& output, int code)
{
    auto const& step = m_steps[number];
    auto changes = step.backend->ParseSimulation(output);
    // It may only learn of the updates when it installs them.
    if (changes.isEmpty() && step.action == Action::UpdateAll)
        changes = AsAsked(step);
    // Some report that they were told not to do it as an error.
    if (changes.isEmpty() && code != 0) {
        m_log->setPlainText(QString::fromUtf8(output));
        Fail(Removes(step.action) ? tr("This can't be removed, as other packages need it:") : tr("This is not possible:"));
        return;
    }
    Add(*step.backend, changes);
    LookAt(number + 1);
}

void ChangeDialog::Add(PackageBackend const& backend, QList<PackageChange> const& changes)
{
    auto const installed = m_installed.value(backend.Database());
    for (auto change : changes) {
        if (change.kind == Kind::Install && installed.contains(change.name))
            change.kind = Kind::Upgrade;
        auto* item = new QTreeWidgetItem(m_list);
        item->setText(0, change.kind == Kind::Install ? tr("Install") : change.kind == Kind::Remove ? tr("Remove") : tr("Update"));
        item->setIcon(0, QIcon::fromTheme(change.kind == Kind::Install ? QStringLiteral("list-add") : change.kind == Kind::Remove ? QStringLiteral("edit-delete") : QStringLiteral("view-refresh")));
        item->setText(1, change.name);
        item->setText(2, change.version);
        item->setToolTip(1, change.name);
        if (auto const before = installed.value(change.name); change.kind == Kind::Upgrade && !before.isEmpty())
            item->setToolTip(2, tr("%1 is installed now").arg(before));
        item->setTextAlignment(3, Qt::AlignRight | Qt::AlignVCenter);
        if (change.size >= 0) {
            item->setText(3, HumanSize(change.size));
            m_total += change.size;
        }
        (change.kind == Kind::Remove ? m_removed : m_changed) << change.name;
        ++m_count;
    }
}

void ChangeDialog::Warn()
{
    QStringList warnings;
    QStringList vital;
    for (auto const& step : m_steps) {
        for (auto const& name : step.backend->Vital()) {
            if (m_removed.contains(name))
                vital << name;
        }
        auto const all = m_installed.value(step.backend->Database());
        for (auto it = all.begin(); it != all.end(); ++it) {
            if (it.key().startsWith(QLatin1String("vitre32")) && m_removed.contains(it.key()))
                vital << it.key();
        }
    }
    vital.removeDuplicates();
    if (m_steps.first().action == Action::InstallFiles)
        warnings << tr("A package from a file can change anything on this computer. Only install it if you trust where it comes from.");
    m_files.clear();
    for (auto const& step : m_steps)
        m_files << step.backend->BuildFiles();
    if (!m_files.isEmpty())
        warnings << tr("Packages of the AUR come from other users, and nobody checks them. They can change anything on this computer. Look at the build files, and only go on if you trust them.");
    if (!vital.isEmpty())
        warnings << tr("Warning: without %1, this computer or this desktop may not start any more.").arg(vital.join(QLatin1String(", ")));
    // Vitre32 uses parts of Qt that change with every version.
    bool const changesQt = std::any_of(m_changed.begin(), m_changed.end(), [](auto const& name) { return name == QLatin1String("qt6-base") || name == QLatin1String("qt6-qtbase") || name.startsWith(QLatin1String("libqt6gui6")) || name == QLatin1String("libQt6Gui6"); });
    bool const changesUs = std::any_of(m_changed.begin(), m_changed.end(), [](auto const& name) { return name.startsWith(QLatin1String("vitre32")); });
    if (changesQt && !changesUs)
        warnings << tr("Warning: this has a new version of Qt. Vitre32 must be built again for it before you log on the next time, or it and its login screen may not start.");
    m_warning->setText(warnings.join(QLatin1Char('\n')));
}

// The change itself

void ChangeDialog::Work(int number)
{
    m_step = number;
    if (number >= m_steps.size()) {
        m_password->clear();
        SetStage(Stage::Done);
        m_text->setText(m_steps.first().action == Action::Refresh ? tr("The list of packages is up to date.") : tr("Everything was done."));
        Sound::Play("SystemAsterisk");
        if (m_steps.first().action == Action::Refresh)
            accept();
        return;
    }
    SetStage(Stage::Working);
    m_text->setText(tr("Starting..."));
    auto const& step = m_steps[number];
    auto const command = step.backend->Perform(step.action, step.packages);
    if (command.isEmpty())
        QMetaObject::invokeMethod(this, [this, number] { Work(number + 1); }, Qt::QueuedConnection);
    else
        m_command.Start(command, step.backend->NeedsRoot(step.action, step.packages), m_password->text());
}

void ChangeDialog::Fail(QString const& what)
{
    m_password->clear();
    m_hasFailed = true;
    if (m_stage == Stage::Working)
        m_hasChanged = true; // perhaps in part
    if (m_log->toPlainText().trimmed().isEmpty())
        m_log->setPlainText(QString::fromUtf8(m_command.Output()));
    SetStage(Stage::Done);
    m_text->setText(what);
    m_log->moveCursor(QTextCursor::End);
    Sound::Play("SystemHand");
}

void ChangeDialog::closeEvent(QCloseEvent* event)
{
    // Half of an update would be worse than none.
    if (m_stage == Stage::Working)
        event->ignore();
    else
        QDialog::closeEvent(event);
}

void ChangeDialog::reject()
{
    if (m_stage != Stage::Working && !m_command.IsRunning())
        QDialog::reject();
}

}
