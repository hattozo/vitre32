// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreShell/FileIndex.h>

#include <QTreeWidget>

#include <atomic>
#include <memory>

namespace Vitre {

// What the search field of Explorer finds below a folder, as one types. The service with the
// index of all files knows it at once; what that doesn't know is looked through.
class SearchResults final : public QTreeWidget {
    Q_OBJECT
public:
    SearchResults();
    ~SearchResults() override;

    void Start(QStringList const& directories, QString const& name);
    void Stop();
    QStringList Selection() const;
    bool IsRunning() const { return m_stopped && !*m_stopped; }

Q_SIGNALS:
    void Changed(); // the files or which are selected
    void Wanted(QString const& path);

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
