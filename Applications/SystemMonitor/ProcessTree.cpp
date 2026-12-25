// SPDX-License-Identifier: BSD-2-Clause
#include "ProcessTree.h"

#include <algorithm>

namespace Vitre {

ProcessTree::ProcessTree(ProcessModel& model, QObject* parent)
    : QAbstractItemModel(parent)
    , m_model(model)
{
}

ProcessTree::Node const* ProcessTree::NodeAt(QModelIndex const& index) const { return index.isValid() ? static_cast<Node const*>(index.internalPointer()) : &m_root; }

int ProcessTree::RowOf(Node const& node)
{
    auto const& siblings = node.parent->children;
    return int(std::find(siblings.begin(), siblings.end(), &node) - siblings.begin());
}

QModelIndex ProcessTree::IndexOf(Node const* node) const { return node == &m_root ? QModelIndex() : createIndex(RowOf(*node), 0, node); }

QModelIndex ProcessTree::index(int row, int column, QModelIndex const& parent) const
{
    auto const* node = NodeAt(parent);
    if (row < 0 || row >= int(node->children.size()) || column < 0 || column >= columnCount() || parent.column() > 0)
        return {};
    return createIndex(row, column, static_cast<Node const*>(node->children[std::size_t(row)]));
}

QModelIndex ProcessTree::parent(QModelIndex const& index) const { return index.isValid() ? IndexOf(NodeAt(index)->parent) : QModelIndex(); }
int ProcessTree::rowCount(QModelIndex const& parent) const { return parent.column() > 0 ? 0 : int(NodeAt(parent)->children.size()); }
pid_t ProcessTree::PidAt(QModelIndex const& index) const { return NodeAt(index)->pid; }

QVariant ProcessTree::data(QModelIndex const& index, int role) const
{
    auto const row = index.isValid() ? m_rows.find(PidAt(index)) : m_rows.end();
    return row == m_rows.end() ? QVariant() : m_model.index(row->second, index.column()).data(role);
}

// Its parent has to be there first. The depth guards against circles, which
// could appear when numbers are used again while the list is read.
ProcessTree::Node* ProcessTree::Add(pid_t pid, std::unordered_map<pid_t, pid_t> const& parents, int depth)
{
    if (auto const it = m_nodes.find(pid); it != m_nodes.end())
        return it->second.get();
    auto const parentPid = parents.at(pid);
    auto* parent = parentPid && depth < 1000 ? Add(parentPid, parents, depth + 1) : &m_root;
    if (auto const it = m_nodes.find(pid); it != m_nodes.end())
        return it->second.get();
    auto node = std::make_unique<Node>();
    node->pid = pid;
    node->parent = parent;
    auto* result = node.get();
    int const row = int(parent->children.size());
    beginInsertRows(IndexOf(parent), row, row);
    parent->children.push_back(result);
    m_nodes.emplace(pid, std::move(node));
    endInsertRows();
    return result;
}

void ProcessTree::Update()
{
    std::unordered_map<pid_t, pid_t> parents; // 0 for none
    m_rows.clear();
    for (int row = 0; row < m_model.rowCount(); ++row)
        m_rows.emplace(m_model.At(row).pid, row);
    for (auto const& [pid, row] : m_rows) {
        auto const parent = m_model.At(row).parent;
        parents.emplace(pid, parent != pid && m_rows.contains(parent) ? parent : 0);
    }
    // In the order of the model, which is that of their numbers at first.
    for (int row = 0; row < m_model.rowCount(); ++row)
        Add(m_model.At(row).pid, parents, 0);
    // Whose parent has ended belongs to another.
    for (auto const& [pid, parentPid] : parents) {
        auto& node = *m_nodes.at(pid);
        auto* wanted = parentPid ? m_nodes.at(parentPid).get() : &m_root;
        if (node.parent == wanted)
            continue;
        for (auto const* above = wanted; above; above = above->parent) {
            if (above == &node)
                wanted = &m_root;
        }
        if (node.parent == wanted)
            continue;
        int const from = RowOf(node);
        if (!beginMoveRows(IndexOf(node.parent), from, from, IndexOf(wanted), int(wanted->children.size())))
            continue;
        node.parent->children.erase(node.parent->children.begin() + from);
        wanted->children.push_back(&node);
        node.parent = wanted;
        endMoveRows();
    }
    // Nothing is left below those that are gone, but for others of them.
    std::vector<Node*> gone;
    for (auto const& [pid, node] : m_nodes) {
        if (!m_rows.contains(pid))
            gone.push_back(node.get());
    }
    while (!gone.empty()) {
        auto const leaf = std::find_if(gone.begin(), gone.end(), [](auto const* node) { return node->children.empty(); });
        if (leaf == gone.end())
            break;
        auto* node = *leaf;
        gone.erase(leaf);
        int const row = RowOf(*node);
        beginRemoveRows(IndexOf(node->parent), row, row);
        node->parent->children.erase(node->parent->children.begin() + row);
        m_nodes.erase(node->pid);
        endRemoveRows();
    }
    auto const changed = [this](Node const& node) {
        if (node.children.empty())
            return;
        auto const parent = IndexOf(&node);
        Q_EMIT dataChanged(index(0, 0, parent), index(int(node.children.size()) - 1, columnCount() - 1, parent));
    };
    changed(m_root);
    for (auto const& [pid, node] : m_nodes)
        changed(*node);
}

}
