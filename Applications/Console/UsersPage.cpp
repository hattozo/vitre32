// SPDX-License-Identifier: BSD-2-Clause
// "Local Users and Groups". What it changes goes through the programs that the system has
// for that, as root.
#include "Console.h"

#include <LibVitreShell/RootDialog.h>

#include <QCheckBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <grp.h>
#include <pwd.h>
#include <unistd.h>

namespace Vitre {

namespace {

QString Tr(char const* text) { return QCoreApplication::translate("Vitre::Users", text); }

struct User {
    QString name;
    QString fullName;
    uid_t id;
    gid_t group;
    bool IsPerson() const { return id >= 1000 && id < 60000; }
};
struct Group {
    QString name;
    gid_t id;
    QStringList members;
};

QList<User> Users()
{
    QList<User> users;
    ::setpwent();
    while (auto const* entry = ::getpwent())
        users << User { QString::fromLocal8Bit(entry->pw_name), QString::fromLocal8Bit(entry->pw_gecos).section(QLatin1Char(','), 0, 0), entry->pw_uid, entry->pw_gid };
    ::endpwent();
    return users;
}

QList<Group> Groups()
{
    QList<Group> groups;
    ::setgrent();
    while (auto const* entry = ::getgrent()) {
        Group group { QString::fromLocal8Bit(entry->gr_name), entry->gr_gid, {} };
        for (auto* member = entry->gr_mem; member && *member; ++member)
            group.members << QString::fromLocal8Bit(*member);
        groups << group;
    }
    ::endgrent();
    return groups;
}

class UsersPage final : public ConsolePage {
public:
    explicit UsersPage(bool isGroups)
        : ConsolePage(false)
        , m_isGroups(isGroups)
    {
        m_list = new QTreeWidget;
        m_list->setHeaderLabels(isGroups ? QStringList { Tr("Name"), Tr("Members") } : QStringList { Tr("Name"), Tr("Full Name"), Tr("Description") });
        m_list->setRootIsDecorated(false);
        m_list->setSortingEnabled(true);
        m_list->sortByColumn(0, Qt::AscendingOrder);
        m_list->setColumnWidth(0, 150);
        m_list->setColumnWidth(1, 170);
        m_list->setAccessibleName(isGroups ? Tr("Groups") : Tr("Users"));
        SetRowHeights(*m_list);
        SetContent(m_list);
        Add(isGroups ? Tr("&New Group...") : Tr("&New User..."), "contact-new", [this] { m_isGroups ? NewGroup() : NewUser(); });
        m_all = Add(isGroups ? Tr("Show Groups of the &System") : Tr("Show Users of the &System"), "", [this] { Refresh(); });
        m_all->setCheckable(true);
        m_properties = Add(Tr("P&roperties"), "document-properties", [this] { ShowProperties(); }, OfItem);
        m_delete = Add(Tr("&Delete"), "edit-delete", [this] { Delete(); }, OfItem);
        connect(m_list, &QTreeWidget::itemActivated, this, [this] { ShowProperties(); });
        connect(m_list, &QTreeWidget::itemSelectionChanged, this, [this] { Update(); });
        GiveMenu(*m_list, [this](QPoint at) { return m_list->itemAt(at) != nullptr; });
        Update();
    }

    bool HasRefresh() const override { return true; }
    void Refresh() override
    {
        m_list->setSortingEnabled(false);
        m_list->clear();
        auto const users = Users();
        if (m_isGroups) {
            for (auto const& group : Groups()) {
                auto members = group.members;
                for (auto const& user : users) {
                    if (user.group == group.id && !members.contains(user.name))
                        members << user.name;
                }
                if (!m_all->isChecked() && group.members.isEmpty() && (group.id < 1000 || group.id >= 60000))
                    continue;
                auto* item = new QTreeWidgetItem(m_list, { group.name, members.join(QStringLiteral(", ")) });
                item->setIcon(0, QIcon::fromTheme(QStringLiteral("user-accounts"), QIcon::fromTheme(QStringLiteral("system-users"))));
                item->setData(0, Qt::UserRole, group.members);
                item->setData(1, Qt::UserRole, group.id >= 1000 && group.id < 60000);
            }
        } else {
            for (auto const& user : users) {
                if (!m_all->isChecked() && !user.IsPerson() && user.id != 0)
                    continue;
                auto* item = new QTreeWidgetItem(m_list, { user.name, user.fullName, user.id == 0 ? Tr("Built-in account for administering the computer") : user.IsPerson() ? QString() : Tr("Used by a service") });
                item->setIcon(0, QIcon::fromTheme(QStringLiteral("avatar-default"), QIcon::fromTheme(QStringLiteral("system-users"))));
                item->setData(1, Qt::UserRole, user.IsPerson());
                item->setData(2, Qt::UserRole, uint(user.id));
            }
        }
        m_list->setSortingEnabled(true);
        Update();
    }

    QString ItemName() const override { return Chosen() ? Chosen()->text(0) : QString(); }

private:
    QTreeWidgetItem* Chosen() const { return m_list->selectedItems().value(0); }

    void Update()
    {
        auto const* item = Chosen();
        m_properties->setEnabled(item);
        // Neither what the system needs, nor whoever is asking
        m_delete->setEnabled(item && item->data(1, Qt::UserRole).toBool() && (m_isGroups || item->data(2, Qt::UserRole).toUInt() != ::getuid()));
        Q_EMIT Changed();
    }

    bool Run(QString const& purpose, char const* program, QStringList const& arguments)
    {
        auto const path = QStandardPaths::findExecutable(QLatin1String(program), { QStringLiteral("/usr/sbin"), QStringLiteral("/usr/bin"), QStringLiteral("/sbin"), QStringLiteral("/bin") });
        if (path.isEmpty()) {
            QMessageBox::warning(this, Tr("Local Users and Groups"), Tr("This computer has no \"%1\".").arg(QLatin1String(program)));
            return false;
        }
        bool const isDone = RootDialog::Run(window(), Tr("Local Users and Groups"), purpose, QStringList { path } + arguments);
        Refresh();
        return isDone;
    }

    static bool IsGoodName(QString const& name)
    {
        static QRegularExpression const s_good(QStringLiteral("^[a-z_][a-z0-9_-]{0,31}$"));
        return s_good.match(name).hasMatch();
    }

    void NewUser()
    {
        QDialog dialog(window());
        dialog.setWindowTitle(Tr("New User"));
        auto* form = new QFormLayout(&dialog);
        auto* name = new QLineEdit;
        auto* full = new QLineEdit;
        form->addRow(Tr("&User name:"), name);
        form->addRow(Tr("&Full name:"), full);
        auto* hint = new QLabel(Tr("The account has no password yet, and nobody can log on with it. Set one in User Accounts."));
        hint->setWordWrap(true);
        form->addRow(hint);
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        form->addRow(buttons);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        if (dialog.exec() != QDialog::Accepted)
            return;
        if (!IsGoodName(name->text())) {
            QMessageBox::warning(this, Tr("New User"), Tr("A user name has small letters, digits, - and _, and begins with a letter."));
            return;
        }
        Run(Tr("create the user \"%1\"").arg(name->text()), "useradd", { QStringLiteral("--create-home"), QStringLiteral("--comment"), full->text().remove(QRegularExpression(QStringLiteral("[:,\\x00-\\x1f]"))), QStringLiteral("--"), name->text() });
    }

    void NewGroup()
    {
        QDialog dialog(window());
        dialog.setWindowTitle(Tr("New Group"));
        auto* form = new QFormLayout(&dialog);
        auto* name = new QLineEdit;
        form->addRow(Tr("&Group name:"), name);
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        form->addRow(buttons);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        if (dialog.exec() != QDialog::Accepted)
            return;
        if (!IsGoodName(name->text())) {
            QMessageBox::warning(this, Tr("New Group"), Tr("A group name has small letters, digits, - and _, and begins with a letter."));
            return;
        }
        Run(Tr("create the group \"%1\"").arg(name->text()), "groupadd", { QStringLiteral("--"), name->text() });
    }

    void Delete()
    {
        auto const* item = Chosen();
        if (!item)
            return;
        auto const name = item->text(0);
        auto const text = m_isGroups ? Tr("Do you want to delete the group \"%1\"? What only it may use becomes unusable.").arg(name)
                                     : Tr("Do you want to delete the user \"%1\"? The files in the home folder stay.").arg(name);
        if (QMessageBox::warning(this, Tr("Local Users and Groups"), text, QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
            return;
        Run((m_isGroups ? Tr("delete the group \"%1\"") : Tr("delete the user \"%1\"")).arg(name), m_isGroups ? "groupdel" : "userdel", { QStringLiteral("--"), name });
    }

    // Who is in a group, or which groups a user is in
    void ShowProperties()
    {
        auto const* item = Chosen();
        if (!item)
            return;
        auto const name = item->text(0);
        QDialog dialog(window());
        dialog.setWindowTitle(Tr("%1 Properties").arg(name));
        auto* column = new QVBoxLayout(&dialog);
        column->addWidget(new QLabel(m_isGroups ? Tr("Members:") : Tr("Member of:")));
        auto* list = new QListWidget;
        column->addWidget(list);
        QStringList before;
        if (m_isGroups) {
            before = item->data(0, Qt::UserRole).toStringList();
            for (auto const& user : Users()) {
                if (user.IsPerson() || before.contains(user.name))
                    (new QListWidgetItem(user.name, list))->setCheckState(before.contains(user.name) ? Qt::Checked : Qt::Unchecked);
            }
        } else {
            for (auto const& group : Groups()) {
                bool const isIn = group.members.contains(name);
                if (isIn)
                    before << group.name;
                (new QListWidgetItem(group.name, list))->setCheckState(isIn ? Qt::Checked : Qt::Unchecked);
            }
            list->sortItems();
        }
        auto* hint = new QLabel(Tr("Changes take effect when the user logs on again."));
        hint->setWordWrap(true);
        column->addWidget(hint);
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        column->addWidget(buttons);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        dialog.resize(320, 380);
        if (dialog.exec() != QDialog::Accepted)
            return;
        QStringList now;
        for (int row = 0; row < list->count(); ++row) {
            if (list->item(row)->checkState() == Qt::Checked)
                now << list->item(row)->text();
        }
        before.sort();
        now.sort();
        if (now == before)
            return;
        // Only the groups that are not its first one
        if (m_isGroups)
            Run(Tr("change the group \"%1\"").arg(name), "gpasswd", { QStringLiteral("--members"), now.join(QLatin1Char(',')), QStringLiteral("--"), name });
        else
            Run(Tr("change the groups of \"%1\"").arg(name), "usermod", { QStringLiteral("--groups"), now.join(QLatin1Char(',')), QStringLiteral("--"), name });
    }

    bool const m_isGroups;
    QTreeWidget* m_list;
    QAction* m_all;
    QAction* m_properties;
    QAction* m_delete;
};

}

ConsolePage* MakeUsersPage(bool groups) { return new UsersPage(groups); }

}
