// SPDX-License-Identifier: BSD-2-Clause
#include "FileOperation.h"

#include "UndoHistory.h"
#include "VistaBars.h"
#include "VistaDialogs.h"

#include <QFileInfo>
#include <QJsonArray>
#include <QMessageBox>
#include <QProgressDialog>
#include <QPushButton>
#include <QThread>
#include <QTimer>

#include <algorithm>

namespace Vitre {

void FileOperation::Start(FileTransfer::Kind kind, QStringList sources, QString directory, Undoable undoable)
{
    if (!sources.isEmpty())
        new FileOperation(kind, std::move(sources), std::move(directory), undoable);
}

bool FileOperation::NeedsRoot(FileTransfer::Kind kind, QStringList const& sources, QString const& directory)
{
    using Kind = FileTransfer::Kind;
    return (kind != Kind::Delete && RootFiles::IsNeededIn(directory))
        || std::any_of(sources.begin(), sources.end(), [kind](auto const& source) { return kind == Kind::Copy ? RootFiles::IsNeededToRead(source) : RootFiles::IsNeededFor(source); });
}

FileOperation::FileOperation(FileTransfer::Kind kind, QStringList sources, QString directory, Undoable undoable)
    : m_kind(kind)
    , m_undoable(undoable)
    , m_transfer(kind, sources, directory,
          {
              .resolve = [this](QString const& source, QString const& target, bool directories) {
                  auto answer = FileTransfer::Answer::Cancel;
                  QMetaObject::invokeMethod(this, [&] { answer = Ask(source, target, directories); }, Qt::BlockingQueuedConnection);
                  return answer;
              },
              .progress = [this](QString const& file, qint64 done, qint64 total) {
                  // Often enough, without flooding the event loop.
                  if (m_sinceUpdate.isValid() && m_sinceUpdate.elapsed() < 50)
                      return;
                  m_sinceUpdate.start();
                  QMetaObject::invokeMethod(this, [this, file, done, total] { Progress(file, done, total); }, Qt::QueuedConnection);
              },
              .cancelled = [this] { return m_cancelled.load(); },
              .items = [this](qint64 done, qint64 total) {
                  m_items = done;
                  m_allItems = total;
              },
          })
{
    if (HasVistaExplorer()) {
        m_vista = new TransferDialog(kind, sources, directory);
        connect(m_vista, &TransferDialog::Canceled, this, &FileOperation::Canceled);
    } else {
        m_dialog = new QProgressDialog;
        m_dialog->setWindowTitle(kind == FileTransfer::Kind::Copy ? tr("Copying")
                : kind == FileTransfer::Kind::Move                ? tr("Moving")
                                                                  : tr("Deleting"));
        m_dialog->setRange(0, 1000);
        m_dialog->setMinimumWidth(340);
        // Most operations are over before a window would be of use.
        m_dialog->setMinimumDuration(700);
        m_dialog->setAutoClose(false);
        m_dialog->setAutoReset(false);
        m_dialog->setValue(0);
        connect(m_dialog, &QProgressDialog::canceled, this, &FileOperation::Canceled);
    }
    if (NeedsRoot(kind, sources, directory)) {
        // Not before the menu or the drag that began this is over
        QTimer::singleShot(0, this, [this, sources, directory] { RunAsRoot(sources, directory); });
        return;
    }
    if (m_vista)
        m_vista->Begin();
    m_thread = QThread::create([this] {
        m_transfer.Run();
        m_errors = m_transfer.Errors();
        m_results = m_transfer.Results();
    });
    connect(m_thread, &QThread::finished, this, &FileOperation::Finished);
    m_thread->start();
}

void FileOperation::Canceled()
{
    m_cancelled = true;
    if (m_root)
        m_root->Send({ { QStringLiteral("cancel"), true } });
}

void FileOperation::Progress(QString const& file, qint64 done, qint64 total)
{
    if (m_vista) {
        m_vista->SetProgress(file, done, total, m_items, m_allItems);
        return;
    }
    m_dialog->setLabelText(m_dialog->fontMetrics().elidedText(QFileInfo(file).fileName(), Qt::ElideMiddle, 300));
    m_dialog->setValue(total > 0 ? int(std::min<qint64>(999, done * 1000 / total)) : 0);
}

void FileOperation::RunAsRoot(QStringList const& sources, QString const& directory)
{
    using Kind = FileTransfer::Kind;
    auto const place = m_kind == Kind::Delete ? QFileInfo(sources.first()).absolutePath() : directory;
    auto const purpose = m_kind == Kind::Copy ? tr("copy files to \"%1\"") : m_kind == Kind::Move ? tr("move files to \"%1\"") : tr("delete files in \"%1\"");
    m_root = std::make_unique<RootFiles>(nullptr, purpose.arg(place));
    if (m_dialog)
        m_dialog->reset(); // it would appear while the password is typed
    if (!m_root->Start()) {
        deleteLater();
        return;
    }
    m_vista ? m_vista->Begin() : m_dialog->setValue(0);
    auto const answer = m_root->Run({ { QStringLiteral("do"), QStringLiteral("transfer") }, { QStringLiteral("kind"), int(m_kind) }, { QStringLiteral("sources"), QJsonArray::fromStringList(sources) }, { QStringLiteral("directory"), directory } },
        [this](QJsonObject const& message) {
            if (message.contains(QStringLiteral("ask"))) {
                m_root->Send({ { QStringLiteral("answer"), int(Ask(message.value(QStringLiteral("from")).toString(), message.value(QStringLiteral("ask")).toString(), message.value(QStringLiteral("directories")).toBool())) } });
            } else {
                m_items = qint64(message.value(QStringLiteral("items")).toDouble());
                m_allItems = qint64(message.value(QStringLiteral("allItems")).toDouble());
                Progress(message.value(QStringLiteral("file")).toString(), qint64(message.value(QStringLiteral("done")).toDouble()), qint64(message.value(QStringLiteral("total")).toDouble()));
            }
        });
    if (auto const error = answer.value(QStringLiteral("error")).toString(); !error.isEmpty())
        m_errors << error;
    for (auto const& error : answer.value(QStringLiteral("errors")).toArray())
        m_errors << error.toString();
    for (auto const& result : answer.value(QStringLiteral("results")).toArray())
        m_results.append({ result.toArray().at(0).toString(), result.toArray().at(1).toString() });
    m_root.reset();
    Finished();
}

FileOperation::~FileOperation()
{
    delete m_dialog;
    delete m_vista;
    delete m_thread;
}

FileTransfer::Answer FileOperation::Ask(QString const& source, QString const& target, bool directories)
{
    using Answer = FileTransfer::Answer;
    if (m_cancelled)
        return Answer::Cancel;
    if (m_vista) {
        // Folders and files are different questions.
        if (directories ? m_mergeAll : m_replaceAll)
            return Answer::Replace;
        if (directories ? m_skipFolders : m_skipAll)
            return Answer::Skip;
        if (!directories && m_keepAll)
            return Answer::KeepBoth;
        ConflictDialog dialog(m_kind, source, target, directories, m_vista->isVisible() ? m_vista : nullptr);
        m_vista->Pause(true);
        dialog.exec();
        m_vista->Pause(false);
        auto const answer = dialog.Answer();
        if (dialog.ForAll()) {
            (directories ? m_mergeAll : m_replaceAll) = answer == Answer::Replace;
            (directories ? m_skipFolders : m_skipAll) = answer == Answer::Skip;
            m_keepAll = m_keepAll || answer == Answer::KeepBoth;
        }
        return answer;
    }
    if (m_replaceAll)
        return Answer::Replace;
    if (m_skipAll)
        return Answer::Skip;
    QMessageBox box(QMessageBox::Question, directories ? tr("Merge Directories") : tr("Replace File"),
        directories ? tr("The directory \"%1\" already exists. Do you want to merge the two?").arg(target)
                    : tr("The file \"%1\" already exists. Do you want to replace it?").arg(target));
    auto* replace = box.addButton(directories ? tr("&Merge") : tr("&Replace"), QMessageBox::AcceptRole);
    auto* skip = box.addButton(tr("&Skip"), QMessageBox::NoRole);
    auto* skipAll = box.addButton(tr("S&kip All"), QMessageBox::NoRole);
    auto* replaceAll = box.addButton(tr("Replace &All"), QMessageBox::YesRole);
    box.addButton(QMessageBox::Cancel);
    box.setDefaultButton(skip);
    box.exec();
    if (box.clickedButton() == skipAll)
        m_skipAll = true;
    if (box.clickedButton() == replaceAll)
        m_replaceAll = true;
    if (box.clickedButton() == replace || m_replaceAll)
        return Answer::Replace;
    if (box.clickedButton() == skip || m_skipAll)
        return Answer::Skip;
    return Answer::Cancel;
}

void FileOperation::Finished()
{
    if (m_thread)
        m_thread->wait();
    m_vista ? m_vista->hide() : m_dialog->hide();
    if (m_undoable == Undoable::Yes) {
        using Change = UndoHistory::Change;
        bool const isCopy = m_kind == FileTransfer::Kind::Copy;
        QList<Change> changes;
        for (auto const& [source, target] : m_results)
            changes.append(isCopy ? Change { Change::Kind::Appeared, target } : Change { Change::Kind::Moved, source, target });
        UndoHistory::Instance().Record(isCopy ? tr("Copy") : tr("Move"), std::move(changes));
    }
    if (auto errors = m_errors; !errors.isEmpty()) {
        auto const count = errors.size();
        errors = errors.mid(0, 10);
        if (count > errors.size())
            errors << tr("... and %1 more").arg(count - errors.size());
        QMessageBox::warning(nullptr, m_kind == FileTransfer::Kind::Copy ? tr("Copying") : m_kind == FileTransfer::Kind::Move ? tr("Moving") : tr("Deleting"), tr("Not everything worked:\n\n%1").arg(errors.join(QLatin1Char('\n'))));
    }
    deleteLater();
}

}
