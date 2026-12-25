// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Backend.h"
#include "Repositories.h"

#include <QDialog>
#include <QHash>

class QLabel;
class QPushButton;
class QTreeWidget;
class QTreeWidgetItem;

namespace Vitre {

// Turns repositories on and off, adds and removes them. The user sees every
// change before the question for the password.
class RepositoryDialog final : public QDialog {
    Q_OBJECT
public:
    RepositoryDialog(std::vector<std::unique_ptr<PackageBackend>> const&, QWidget* parent);
    bool HasChanged() const { return m_hasChanged; }

private:
    void Load();
    void UpdateButtons();
    void Switched(QTreeWidgetItem*);
    void Add();
    void Remove();
    bool Perform(QString const& title, QString const& question, RepositoryChange const&, bool isRisky);
    Repository const* Selected() const;

    struct Source {
        QString id;
        QString name;
        std::unique_ptr<RepositoryList> list;
    };
    std::vector<Source> m_sources;
    QList<Repository> m_repositories;
    QTreeWidget* m_list;
    QLabel* m_note;
    QPushButton* m_remove;
    bool m_isLoading { false };
    bool m_hasChanged { false };
};

}
