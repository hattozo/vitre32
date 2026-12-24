// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "FileTransfer.h"

#include <QElapsedTimer>
#include <QEventLoopLocker>
#include <QObject>

#include <atomic>

class QProgressDialog;

namespace Vitre32 {

// Runs a FileTransfer in the background, with a progress window and questions
// for the user. Keeps the program running, and deletes itself when done.
class FileOperation final : public QObject {
    Q_OBJECT
public:
    static void Start(FileTransfer::Kind, QStringList sources, QString directory = {});

private:
    FileOperation(FileTransfer::Kind, QStringList sources, QString directory);
    ~FileOperation() override;
    FileTransfer::Answer Ask(QString const& target, bool directories);
    void Finished();

    QEventLoopLocker m_keepRunning;
    FileTransfer m_transfer;
    QThread* m_thread;
    QProgressDialog* m_dialog;
    QElapsedTimer m_sinceUpdate; // used by the thread
    std::atomic<bool> m_cancelled { false };
    bool m_replaceAll { false };
    bool m_skipAll { false };
};

}
