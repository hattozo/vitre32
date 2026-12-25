// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QEventLoopLocker>
#include <QFileInfo>
#include <QObject>
#include <QProcess>
#include <QTemporaryDir>

#include <memory>

class QProgressDialog;

namespace Vitre {

// Unpacks an archive or makes one, with 7-Zip or tar, and a progress window.
// Nothing is ever replaced: what has a name that exists gets another one. Keeps
// the program running, and deletes itself when done.
class ArchiveOperation final : public QObject {
    Q_OBJECT
public:
    // By its name, as documents of LibreOffice and others are archives, too.
    static bool IsArchive(QFileInfo const&);
    // "photos.tar.gz" without its endings
    static QString BaseName(QFileInfo const&);

    enum class Then { Keep, MoveToTrash }; // the archive
    // All that is in it goes to `directory`, or into a new directory called
    // `folder` there.
    static void Extract(QString const& archive, QString const& directory, QString const& folder = {}, Then = Then::Keep);
    // The kind is "zip" or "7z". All files are in the same directory.
    static void Compress(QStringList const& files, QString const& kind);

private:
    ArchiveOperation(QString title, QString directory);
    ~ArchiveOperation() override;
    void Run(QStringList command, QString const& workingDirectory);
    void Read();
    void Ended(int code);
    void Fail(QString const& message);
    void Finish();

    QEventLoopLocker m_keepRunning;
    QString m_title;
    QString m_directory;
    QString m_archive; // that is unpacked; empty when making one
    QString m_folder;
    Then m_then { Then::Keep };
    // Beside the target, so that everything appears at once and complete
    std::unique_ptr<QTemporaryDir> m_temporary;
    QStringList m_command;
    QString m_workingDirectory;
    QProcess* m_process { nullptr };
    QByteArray m_output;
    QProgressDialog* m_dialog;
    bool m_isCancelled { false };
    bool m_wantsPassword { false };
    QString m_password;
};

}
