// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreShell/FileIndex.h>

#include <QDateTime>
#include <QTreeWidget>

#include <atomic>
#include <memory>

namespace Vitre {

// What the Search Companion of Windows XP can ask for
struct SearchCriteria {
    QStringList directories {};
    QString name {};       // with * and ?, or a part of it
    QString text {};       // that the file contains
    QStringList endings {}; // ".jpg"; all if there are none
    qint64 atLeast { -1 };
    qint64 atMost { -1 };
    QDateTime from {};
    QDateTime to {};
    enum class Date { Modified, Created, Accessed } date { Date::Modified };
    bool withHidden { false };
    bool withFoldersBelow { true };
    bool isCaseSensitive { false };
};

// What the search field of Explorer finds below a folder, as one types. The service with the
// index of all files knows it at once; what that doesn't know is looked through.
class SearchResults final : public QTreeWidget {
    Q_OBJECT
public:
    SearchResults();
    ~SearchResults() override;

    void Start(QStringList const& directories, QString const& name);
    void Start(SearchCriteria const&); // looks through the folders
    void Stop();
    QStringList Selection() const;
    bool IsRunning() const { return m_stopped && !*m_stopped; }

Q_SIGNALS:
    void Changed(); // the files or which are selected
    void Wanted(QString const& path);
    void LookingIn(QString const& directory);

protected:
    void drawRow(QPainter*, QStyleOptionViewItem const&, QModelIndex const&) const override;
    QMimeData* mimeData(QList<QTreeWidgetItem*> const&) const override;
    QStringList mimeTypes() const override;

private:
    void Found(QStringList const& paths);
    void AskNext();
    void Heard(FileIndex::Result const&);
    void Take(QList<Index::Row> const&);
    void ShowSome();
    void LookThrough(QStringList const& directories);

    FileIndex* m_index { nullptr };
    QStringList m_directories; // that are still to be asked about
    QString m_name;
    QStringList m_rest; // found, but not in the list yet
    quint32 m_wanted { 0 };
    quint32 m_taken { 0 };
    bool m_showsMore { false };
    std::shared_ptr<std::atomic<bool>> m_stopped;
};

}
