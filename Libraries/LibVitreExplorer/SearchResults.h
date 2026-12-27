// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QTreeWidget>

#include <atomic>
#include <memory>

namespace Vitre {

// What the search field of Explorer finds below a folder, as one types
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
    std::shared_ptr<std::atomic<bool>> m_stopped;
};

}
