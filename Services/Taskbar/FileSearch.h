// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QStringList>

#include <atomic>
#include <memory>

namespace Vitre {

class FileIndex;

// Finds the user's files by their names, for the search field of the start menu. The
// service with the index of all files knows them. Without it, this only knows the usual
// folders, such as Documents and Music, and looks through them in the background each
// time the menu opens.
class FileSearch final : public QObject {
    Q_OBJECT
public:
    explicit FileSearch(QObject* parent);
    ~FileSearch() override;

    void Refresh();
    void Close(); // once the menu does
    // Names that contain all of the words. Those that begin with the text come first.
    // With the index, they come a moment later, and Ready() tells so.
    QStringList Find(QString const& text, int most);
    // How many there are, also beyond those
    qsizetype Count() const { return m_count; }

    static QStringList Look(QStringList const& folders, std::atomic<bool> const& isCancelled);

Q_SIGNALS:
    void Ready();

private:
    void UseFolders();
    QStringList FindInFolders(QString const& text, int most) const;

    FileIndex* m_index { nullptr };
    QString m_asked;
    QStringList m_answer; // to that, or to what was asked before
    qsizetype m_count { 0 };
    QStringList m_files;
    std::shared_ptr<std::atomic<bool>> m_isCancelled;
    QElapsedTimer m_age;
    bool m_isBusy { false };
};

}
