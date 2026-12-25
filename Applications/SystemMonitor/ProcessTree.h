// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "ProcessModel.h"

#include <memory>
#include <unordered_map>
#include <vector>

namespace Vitre {

// The processes of a ProcessModel, each below the one that started it.
class ProcessTree final : public QAbstractItemModel {
    Q_OBJECT
public:
    explicit ProcessTree(ProcessModel&, QObject* parent = nullptr);

    // After the model has changed.
    void Update();
    pid_t PidAt(QModelIndex const&) const;

    QModelIndex index(int row, int column, QModelIndex const& parent = {}) const override;
    QModelIndex parent(QModelIndex const&) const override;
    int rowCount(QModelIndex const& parent = {}) const override;
    int columnCount(QModelIndex const& = {}) const override { return ProcessModel::ColumnCount; }
    QVariant data(QModelIndex const&, int role) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override { return m_model.headerData(section, orientation, role); }

private:
    struct Node {
        pid_t pid { 0 };
        Node* parent { nullptr };
        std::vector<Node*> children;
    };
    Node const* NodeAt(QModelIndex const&) const;
    QModelIndex IndexOf(Node const*) const;
    static int RowOf(Node const&);
    Node* Add(pid_t, std::unordered_map<pid_t, pid_t> const& parents, int depth);

    ProcessModel& m_model;
    Node m_root;
    std::unordered_map<pid_t, std::unique_ptr<Node>> m_nodes;
    std::unordered_map<pid_t, int> m_rows; // in the model
};

}
