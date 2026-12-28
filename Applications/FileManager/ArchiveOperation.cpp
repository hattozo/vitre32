// SPDX-License-Identifier: BSD-2-Clause
#include "ArchiveOperation.h"

#include "FileTransfer.h"
#include "UndoHistory.h"

#include <LibVitreShell/TaskProgress.h>
#include <LibVitreShell/MissingParts.h>
#include <LibVitreShell/RootFiles.h>

#include <QDir>
#include <QFile>
#include <QInputDialog>
#include <QMessageBox>
#include <QProgressBar>
#include <QProgressDialog>
#include <QRegularExpression>
#include <QStandardPaths>

#include <algorithm>
#include <cstdio>
#include <unistd.h>

namespace Vitre {

// tar keeps what 7-Zip loses, such as which files are programs.
static constexpr char const* s_tar[] = { ".tar", ".tar.gz", ".tar.bz2", ".tar.xz", ".tar.zst", ".tar.lz", ".tar.lzma", ".tar.z", ".tgz", ".tbz", ".tbz2", ".txz", ".tzst" };
static constexpr char const* s_others[] = { ".zip", ".7z", ".rar", ".gz", ".bz2", ".xz", ".zst", ".lzma", ".cab", ".iso", ".arj", ".lzh", ".cpio", ".deb", ".rpm", ".wim" };

template<typename List>
static QString EndingOf(QString const& name, List const& endings)
{
    QString found;
    for (auto const* ending : endings) {
        auto const text = QLatin1String(ending);
        if (name.endsWith(text, Qt::CaseInsensitive) && name.size() > text.size() && text.size() > found.size())
            found = text;
    }
    return found;
}

bool ArchiveOperation::IsArchive(QFileInfo const& file)
{
    return file.isFile() && !(EndingOf(file.fileName(), s_tar).isEmpty() && EndingOf(file.fileName(), s_others).isEmpty());
}

QString ArchiveOperation::BaseName(QFileInfo const& file)
{
    auto name = file.fileName();
    auto const tar = EndingOf(name, s_tar);
    name.chop(tar.isEmpty() ? EndingOf(name, s_others).size() : tar.size());
    return name;
}

static QString SevenZip()
{
    for (auto const* name : { "7z", "7zz", "7za" }) {
        if (auto const program = QStandardPaths::findExecutable(QLatin1String(name)); !program.isEmpty())
            return program;
    }
    return {};
}

ArchiveOperation::ArchiveOperation(QString title, QString directory)
    : m_title(std::move(title))
    , m_directory(std::move(directory))
    , m_dialog(new QProgressDialog)
{
    m_dialog->setWindowTitle(m_title);
    m_dialog->setMinimumWidth(340);
    m_dialog->setMinimumDuration(700);
    m_dialog->setAutoClose(false);
    m_dialog->setAutoReset(false);
    m_dialog->setRange(0, 100);
    m_dialog->setValue(0);
    if (auto* bar = m_dialog->findChild<QProgressBar*>())
        TaskProgress::Follow(*bar);
    connect(m_dialog, &QProgressDialog::canceled, this, [this] {
        m_isCancelled = true;
        if (m_process)
            m_process->kill();
    });
}

ArchiveOperation::~ArchiveOperation() { delete m_dialog; }

void ArchiveOperation::Extract(QString const& archive, QString const& directory, QString const& folder, Then then)
{
    QFileInfo const file(archive);
    bool const isTar = !EndingOf(file.fileName(), s_tar).isEmpty() && !QStandardPaths::findExecutable(QStringLiteral("tar")).isEmpty();
    if (!isTar && !MissingParts::Require(QStringLiteral("7zip")))
        return;
    auto* operation = new ArchiveOperation(tr("Extracting"), directory);
    operation->m_archive = file.absoluteFilePath();
    operation->m_folder = folder;
    operation->m_then = then;
    operation->m_dialog->setLabelText(operation->m_dialog->fontMetrics().elidedText(file.fileName(), Qt::ElideMiddle, 300));
    operation->m_temporary = std::make_unique<QTemporaryDir>(QDir(RootFiles::IsNeededIn(directory) ? QDir::tempPath() : directory).filePath(QStringLiteral(".extracting-XXXXXX")));
    if (!operation->m_temporary->isValid()) {
        operation->Fail(tr("You can't write into \"%1\".").arg(directory));
        return;
    }
    auto const to = operation->m_temporary->path();
    if (isTar) {
        operation->m_dialog->setRange(0, 0); // it doesn't tell
        operation->Run({ QStringLiteral("tar"), QStringLiteral("-xf"), operation->m_archive, QStringLiteral("-C"), to }, directory);
    } else {
        operation->Run({ SevenZip(), QStringLiteral("x"), QStringLiteral("-y"), QStringLiteral("-bsp1"), QStringLiteral("-o") + to, QStringLiteral("--"), operation->m_archive }, directory);
    }
}

void ArchiveOperation::Compress(QStringList const& files, QString const& kind)
{
    if (files.isEmpty() || !MissingParts::Require(QStringLiteral("7zip")))
        return;
    QFileInfo const first(files.first());
    auto const directory = first.absolutePath();
    auto* operation = new ArchiveOperation(tr("Compressing"), directory);
    // Several files get the name of their directory, as with 7-Zip.
    auto const base = files.size() == 1 ? (first.isDir() ? first.fileName() : first.completeBaseName()) : QFileInfo(directory).fileName();
    operation->m_folder = (base.isEmpty() ? tr("Archive") : base) + QLatin1Char('.') + kind;
    operation->m_dialog->setLabelText(operation->m_dialog->fontMetrics().elidedText(operation->m_folder, Qt::ElideMiddle, 300));
    operation->m_temporary = std::make_unique<QTemporaryDir>(QDir(RootFiles::IsNeededIn(directory) ? QDir::tempPath() : directory).filePath(QStringLiteral(".compressing-XXXXXX")));
    if (!operation->m_temporary->isValid()) {
        operation->Fail(tr("You can't write into \"%1\".").arg(directory));
        return;
    }
    QStringList command { SevenZip(), QStringLiteral("a"), QStringLiteral("-t") + kind, QStringLiteral("-y"), QStringLiteral("-bsp1"), QStringLiteral("-snl"), QStringLiteral("--"), operation->m_temporary->filePath(operation->m_folder) };
    for (auto const& file : files)
        command << QStringLiteral("./") + QFileInfo(file).fileName(); // it would take "@name" for a list
    operation->Run(command, directory);
}

void ArchiveOperation::Run(QStringList command, QString const& workingDirectory)
{
    m_command = command;
    m_workingDirectory = workingDirectory;
    m_output.clear();
    m_wantsPassword = false;
    m_process = new QProcess(this);
    auto environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("LC_MESSAGES"), QStringLiteral("C")); // its names keep their letters
    m_process->setProcessEnvironment(environment);
    m_process->setWorkingDirectory(workingDirectory);
    m_process->setProcessChannelMode(QProcess::MergedChannels);
    // Otherwise it asks for the password in the terminal that Explorer came from.
    m_process->setChildProcessModifier([] { ::setsid(); });
    connect(m_process, &QProcess::readyRead, this, &ArchiveOperation::Read);
    connect(m_process, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) { Ended(status == QProcess::NormalExit ? code : -1); });
    connect(m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            Fail(tr("\"%1\" could not be started.").arg(m_command.first()));
    });
    m_process->start(command.takeFirst(), command);
    // Not among the arguments, which everyone can see.
    if (!m_password.isEmpty())
        m_process->write(m_password.toUtf8() + '\n');
    m_process->closeWriteChannel();
}

void ArchiveOperation::Read()
{
    auto const text = m_process->readAll();
    m_output += text;
    if (m_output.size() > 100000)
        m_output = m_output.right(50000);
    m_wantsPassword = m_wantsPassword || m_output.contains("Enter password");
    static QRegularExpression const s_percent(QStringLiteral("(\\d{1,3})%"));
    auto matches = s_percent.globalMatch(QString::fromUtf8(text));
    int percent = -1;
    while (matches.hasNext())
        percent = matches.next().captured(1).toInt();
    if (percent >= 0 && percent <= 100 && m_dialog->maximum() == 100)
        m_dialog->setValue(percent);
}

void ArchiveOperation::Ended(int code)
{
    Read();
    m_process->deleteLater();
    m_process = nullptr;
    if (m_isCancelled) {
        deleteLater(); // with everything so far
        return;
    }
    bool const isSevenZip = !m_command.first().endsWith(QLatin1String("tar"));
    bool const isWrong = m_output.contains("Wrong password");
    if (code != 0 && isSevenZip && (isWrong || m_wantsPassword)) {
        m_dialog->hide();
        bool ok = false;
        auto const question = isWrong && !m_password.isEmpty() ? tr("This password is wrong. Password for \"%1\":") : tr("Password for \"%1\":");
        m_password = QInputDialog::getText(nullptr, m_title, question.arg(QFileInfo(m_archive).fileName()), QLineEdit::Password, {}, &ok);
        if (!ok || m_password.isEmpty()) {
            deleteLater();
            return;
        }
        // Without what it left there
        for (auto const& entry : QDir(m_temporary->path()).entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System))
            entry.isDir() && !entry.isSymLink() ? void(QDir(entry.filePath()).removeRecursively()) : void(QFile::remove(entry.filePath()));
        auto const command = m_command;
        Run(command, m_workingDirectory);
        return;
    }
    // 1 is a warning of 7-Zip, for example about a file that is in use.
    if (code != 0 && !(isSevenZip && code == 1)) {
        QStringList lines;
        for (auto const& line : QString::fromUtf8(m_output).split(QRegularExpression(QStringLiteral("[\\r\\n\\x08]+")), Qt::SkipEmptyParts)) {
            if (line.contains(QLatin1String("ERROR"), Qt::CaseInsensitive) || line.contains(QLatin1String("tar:")))
                lines << line.trimmed();
        }
        Fail((m_archive.isEmpty() ? tr("The archive could not be made.") : tr("\"%1\" could not be extracted. It may be damaged, or not all of it is there.").arg(QFileInfo(m_archive).fileName()))
            + (lines.isEmpty() ? QString() : QStringLiteral("\n\n") + lines.mid(0, 5).join(QLatin1Char('\n'))));
        return;
    }
    Finish();
}

void ArchiveOperation::Fail(QString const& message)
{
    m_dialog->hide();
    QMessageBox::warning(nullptr, m_title, message);
    deleteLater();
}

void ArchiveOperation::Finish()
{
    m_dialog->hide();
    using Change = UndoHistory::Change;
    QDir const from(m_temporary->path());
    QDir const to(m_directory);
    QList<Change> changes;
    bool ok = true;
    // rename() would replace a file.
    // Into a protected folder, only the last step happens as root.
    bool const isProtected = RootFiles::IsNeededIn(m_directory);
    RootFiles root(nullptr, tr("put files into \"%1\"").arg(m_directory));
    auto const move = [&](QString const& source, QString const& name) {
        auto const target = to.filePath(UniqueName(m_directory, name));
        if (isProtected) {
            if (root.Move(source, target, true).isEmpty())
                changes.append({ Change::Kind::Appeared, target });
            else
                ok = false;
        } else if (std::rename(QFile::encodeName(source).constData(), QFile::encodeName(target).constData()) == 0)
            changes.append({ Change::Kind::Appeared, target });
        else
            ok = false;
    };
    if (!m_archive.isEmpty() && !m_folder.isEmpty()) {
        m_temporary->setAutoRemove(false); // it becomes the folder
        QFile::setPermissions(from.path(), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner | QFile::ReadGroup | QFile::ExeGroup | QFile::ReadOther | QFile::ExeOther);
        move(from.path(), m_folder);
        m_temporary->setAutoRemove(!ok);
    } else {
        for (auto const& name : from.entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System))
            move(from.filePath(name), name);
    }
    if (ok && m_then == Then::MoveToTrash) {
        if (QString inTrash; (RootFiles::IsNeededFor(m_archive) ? root.Trash(m_archive, inTrash).isEmpty() : QFile::moveToTrash(m_archive, &inTrash)) && !inTrash.isEmpty())
            changes.append({ Change::Kind::Trashed, m_archive, inTrash });
    }
    UndoHistory::Instance().Record(m_archive.isEmpty() ? tr("Compress") : tr("Extract"), std::move(changes));
    if (!ok && !(isProtected && changes.isEmpty()))
        QMessageBox::warning(nullptr, m_title, tr("Not everything could be moved to \"%1\".").arg(m_directory));
    deleteLater();
}

}
