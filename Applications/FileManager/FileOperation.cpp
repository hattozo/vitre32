// SPDX-License-Identifier: BSD-2-Clause
#include "FileOperation.h"

#include "UndoHistory.h"

#include <QFileInfo>
#include <QMessageBox>
#include <QProgressDialog>
#include <QPushButton>
#include <QThread>

namespace Vitre {

void FileOperation::Start(FileTransfer::Kind kind, QStringList sources, QString directory, Undoable undoable)
{
    if (!sources.isEmpty())
        new FileOperation(kind, std::move(sources), std::move(directory), undoable);
}

FileOperation::FileOperation(FileTransfer::Kind kind, QStringList sources, QString directory, Undoable undoable)
    : m_kind(kind)
    , m_undoable(undoable)
    , m_transfer(kind, std::move(sources), std::move(directory),
          {
              .resolve = [this](QString const&, QString const& target, bool directories) {
                  auto answer = FileTransfer::Answer::Cancel;
                  QMetaObject::invokeMethod(this, [&] { answer = Ask(target, directories); }, Qt::BlockingQueuedConnection);
                  return answer;
              },
              .progress = [this](QString const& file, qint64 done, qint64 total) {
                  // Often enough, without flooding the event loop.
                  if (m_sinceUpdate.isValid() && m_sinceUpdate.elapsed() < 50)
                      return;
                  m_sinceUpdate.start();
                  QMetaObject::invokeMethod(this, [this, name = QFileInfo(file).fileName(), done, total] {
                      m_dialog->setLabelText(m_dialog->fontMetrics().elidedText(name, Qt::ElideMiddle, 300));
                      m_dialog->setValue(total > 0 ? int(std::min<qint64>(999, done * 1000 / total)) : 0);
                  }, Qt::QueuedConnection);
              },
              .cancelled = [this] { return m_cancelled.load(); },
          })
    , m_thread(QThread::create([this] { m_transfer.Run(); }))
    , m_dialog(new QProgressDialog)
{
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
    connect(m_dialog, &QProgressDialog::canceled, this, [this] { m_cancelled = true; });
    connect(m_thread, &QThread::finished, this, &FileOperation::Finished);
    m_thread->start();
}

FileOperation::~FileOperation()
{
    delete m_dialog;
    delete m_thread;
}

FileTransfer::Answer FileOperation::Ask(QString const& target, bool directories)
{
    using Answer = FileTransfer::Answer;
    if (m_cancelled)
        return Answer::Cancel;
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
    m_thread->wait();
    m_dialog->hide();
    if (m_undoable == Undoable::Yes) {
        using Change = UndoHistory::Change;
        bool const isCopy = m_kind == FileTransfer::Kind::Copy;
        QList<Change> changes;
        for (auto const& [source, target] : m_transfer.Results())
            changes.append(isCopy ? Change { Change::Kind::Appeared, target } : Change { Change::Kind::Moved, source, target });
        UndoHistory::Instance().Record(isCopy ? tr("Copy") : tr("Move"), std::move(changes));
    }
    if (auto errors = m_transfer.Errors(); !errors.isEmpty()) {
        auto const count = errors.size();
        errors = errors.mid(0, 10);
        if (count > errors.size())
            errors << tr("... and %1 more").arg(count - errors.size());
        QMessageBox::warning(nullptr, m_dialog->windowTitle(), tr("Not everything worked:\n\n%1").arg(errors.join(QLatin1Char('\n'))));
    }
    deleteLater();
}

}
