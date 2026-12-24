// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QMenu>

#include <functional>

namespace Vitre32 {

// Another program's menu, which it offers over D-Bus (com.canonical.dbusmenu).
// Deletes itself when closed.
class RemoteMenu final : public QMenu {
    Q_OBJECT
public:
    // Shows the menu as soon as the program has sent it, with its bottom right
    // corner near `corner`.
    static void Popup(QString const& service, QString const& path, QPoint corner, QWidget* parent);

private:
    struct Node {
        int id { 0 };
        QVariantMap properties;
        QList<Node> children;
    };
    RemoteMenu(QString service, QString path, QWidget* parent);

    static Node ReadNode(QVariant const&, int depth);
    void Load(int id, std::function<void(Node const&)>);
    void Fill(QMenu&, Node const&);
    void SendEvent(int id, char const* type);
    // Submenus may be filled only when they are about to be shown.
    void PrepareSubmenu(QMenu&, int id);

    QString m_service;
    QString m_path;
};

}
