// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QStringList>

#include <atomic>
#include <memory>

namespace Vitre {

// Finds the user's files by their names, for the search field of the start menu.
// It only knows the usual folders, such as Documents and Music, and looks through
// them in the background each time the menu opens.
class FileSearch final : public QObject {
    Q_OBJECT
public:
    explicit FileSearch(QObject* parent);
    ~FileSearch() override;

    void Refresh();
    // Names that contain all of the words. Those that begin with the text come first.
    QStringList Find(QString const& text, int most) const;

    static QStringList Look(QStringList const& folders, std::atomic<bool> const& isCancelled);

Q_SIGNALS:
    void Ready();

private:
    QStringList m_files;
    std::shared_ptr<std::atomic<bool>> m_isCancelled;
    QElapsedTimer m_age;
    bool m_isBusy { false };
};

}
