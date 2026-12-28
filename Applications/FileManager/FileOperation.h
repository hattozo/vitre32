// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "FileTransfer.h"

#include <LibVitreShell/RootFiles.h>

#include <QElapsedTimer>
#include <QEventLoopLocker>
#include <QJsonObject>
#include <QObject>

#include <atomic>

class QProgressDialog;

namespace Vitre {

class TransferDialog;

// Runs a FileTransfer in the background, with a progress window and questions
// for the user. Keeps the program running, and deletes itself when done.
class FileOperation final : public QObject {
    Q_OBJECT
public:
    enum class Undoable { No, Yes };
    static void Start(FileTransfer::Kind, QStringList sources, QString directory = {}, Undoable = Undoable::Yes);

private:
    FileOperation(FileTransfer::Kind, QStringList sources, QString directory, Undoable);
    ~FileOperation() override;
    FileTransfer::Answer Ask(QString const& source, QString const& target, bool directories);
    FileTransfer::Answer AskSinceVista(QString const& source, QString const& target, bool directories);
    void Canceled();
    static bool NeedsRoot(FileTransfer::Kind, QStringList const& sources, QString const& directory);
    void RunAsRoot(QStringList const& sources, QString const& directory);
    void Progress(QString const& file, qint64 done, qint64 total, FileTransfer::Items const&);
    void Finished();

    QEventLoopLocker m_keepRunning;
    FileTransfer::Kind m_kind;
    Undoable m_undoable;
    int const m_sources; // how many
    FileTransfer m_transfer;
    QThread* m_thread { nullptr };
    std::unique_ptr<RootFiles> m_root; // instead of the thread
    QStringList m_errors;
    QList<std::pair<QString, QString>> m_results;
    QProgressDialog* m_dialog { nullptr };
    TransferDialog* m_vista { nullptr }; // instead of it in Windows Vista
    FileTransfer::Items m_items;
    qint64 m_conflicts { 0 }; // of files, and how many of them were seen
    qint64 m_answered { 0 };
    QElapsedTimer m_sinceUpdate; // used by the thread
    std::atomic<bool> m_cancelled { false };
    bool m_replaceAll { false };
    bool m_skipAll { false };
    bool m_keepAll { false };
    bool m_mergeAll { false };
    QStringList m_merged; // folders for which it is clear
    bool m_skipFolders { false };
};

}
