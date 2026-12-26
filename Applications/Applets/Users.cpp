// SPDX-License-Identifier: BSD-2-Clause
#include "Widgets.h"

#include <LibVitreCore/ForEdition.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/Launcher.h>
#include <LibVitreShell/RootDialog.h>

#include <QCheckBox>
#include <QCoreApplication>
#include <QFileInfo>
#include <QGroupBox>
#include <QHeaderView>
#include <QInputDialog>
#include <QMessageBox>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTemporaryFile>
#include <QTimer>
#include <QTreeWidget>

#include <grp.h>
#include <pwd.h>
#include <unistd.h>

#include <utility>

namespace Vitre {

namespace {

// Changes are made by the system's own commands in a terminal: they know all of
// its rules, and ask for the passwords themselves.
void RunAsRoot(QStringList command)
{
    auto const has = [](char const* name) { return !QStandardPaths::findExecutable(QLatin1String(name)).isEmpty(); };
    if (::geteuid() != 0) {
        if (has("sudo"))
            command.prepend(QStringLiteral("sudo"));
        else if (has("doas"))
            command.prepend(QStringLiteral("doas"));
        else
            command = { QStringLiteral("su"), QStringLiteral("-c"), command.join(QLatin1Char(' ')) };
    }
    Launcher::Run(QStringList { QCoreApplication::applicationDirPath() + QStringLiteral("/Terminal"), QStringLiteral("-k"), QStringLiteral("-e") } + command);
}

class UsersTab final : public SettingsTab {
    Q_OBJECT
public:
    UsersTab()
    {
        Picture(this, "system-users", 14, 12);
        Text(this, tr("Use the list below to see who has access to this computer, to change passwords and other settings."), 60, 14, 300, 30);
        Text(this, tr("Users for this computer:"), 14, 58, 300);
        m_list = new QTreeWidget(this);
        m_list->setGeometry(13, 76, 355, 170);
        m_list->setHeaderLabels({ tr("User Name"), tr("Full Name"), tr("Group") });
        m_list->setRootIsDecorated(false);
        m_list->setAccessibleName(tr("Users"));
        auto* add = Button(this, tr("A&dd..."), 131, 254);
        m_remove = Button(this, tr("&Remove"), 212, 254);
        auto* refresh = Button(this, tr("Re&fresh"), 293, 254);
        auto* box = new QGroupBox(tr("Password"), this);
        box->setGeometry(13, 288, 355, 70);
        Picture(this, "dialog-password", 24, 310);
        m_text = Text(this, {}, 68, 308, 180, 42);
        m_password = Button(this, tr("Set &Password..."), 253, 316, 104);

        connect(m_list, &QTreeWidget::itemSelectionChanged, this, &UsersTab::Update);
        connect(refresh, &QPushButton::clicked, this, &UsersTab::Fill);
        connect(add, &QPushButton::clicked, this, [this] {
            bool ok = false;
            auto const name = QInputDialog::getText(this, tr("Add New User"), tr("User name, in small letters:"), QLineEdit::Normal, {}, &ok).trimmed();
            if (!ok)
                return;
            // As all systems allow, and nothing that a shell could understand
            static QRegularExpression const valid(QStringLiteral("^[a-z_][a-z0-9_-]{0,30}$"));
            if (!valid.match(name).hasMatch()) {
                QMessageBox::warning(this, tr("Add New User"), tr("A user name has only small letters, digits, \"-\" and \"_\", and begins with a letter."));
                return;
            }
            if (QStandardPaths::findExecutable(QStringLiteral("useradd")).isEmpty())
                RunAsRoot({ QStringLiteral("adduser"), name });
            else
                RunAsRoot({ QStringLiteral("sh"), QStringLiteral("-c"), QStringLiteral("useradd -m %1 && passwd %1").arg(name) });
        });
        connect(m_remove, &QPushButton::clicked, this, [this] {
            auto const name = Selected();
            if (QMessageBox::warning(this, tr("Users and Passwords"), tr("Do you want to remove %1? The user's files stay in the home directory.").arg(name), QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
                return;
            RunAsRoot({ QStandardPaths::findExecutable(QStringLiteral("userdel")).isEmpty() ? QStringLiteral("rmuser") : QStringLiteral("userdel"), name });
        });
        connect(m_password, &QPushButton::clicked, this, [this] {
            if (Selected() == m_me)
                Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/Terminal"), QStringLiteral("-k"), QStringLiteral("-e"), QStringLiteral("passwd") });
            else
                RunAsRoot({ QStringLiteral("passwd"), Selected() });
        });
        Fill();
    }
    void Load(ConfigFile const&) override { }
    void Save(ConfigFile&) override { }

private:
    QString Selected() const { return m_list->selectedItems().isEmpty() ? QString() : m_list->selectedItems().first()->text(0); }

    void Fill()
    {
        m_list->clear();
        if (auto const* me = ::getpwuid(::getuid()))
            m_me = QString::fromLocal8Bit(me->pw_name);
        ::setpwent();
        while (auto const* user = ::getpwent()) {
            // The others are for services.
            bool const isPerson = user->pw_uid == 0 || (user->pw_uid >= 1000 && user->pw_uid < 60000);
            auto const shell = QString::fromLocal8Bit(user->pw_shell);
            if (!isPerson || shell.endsWith(QLatin1String("nologin")) || shell.endsWith(QLatin1String("/false")))
                continue;
            QStringList const row { QString::fromLocal8Bit(user->pw_name), QString::fromLocal8Bit(user->pw_gecos).section(QLatin1Char(','), 0, 0), {} };
            auto const id = user->pw_uid;
            auto const groupId = user->pw_gid;
            auto* item = new QTreeWidgetItem(m_list, row);
            item->setIcon(0, QIcon::fromTheme(QStringLiteral("system-users")));
            item->setText(2, id == 0 ? tr("Administrator") : IsAdministrator(row[0]) ? tr("Administrators") : NameOfGroup(groupId));
            item->setSelected(row[0] == m_me);
        }
        ::endpwent();
        for (int i = 0; i < 2; ++i)
            m_list->resizeColumnToContents(i);
        Update();
    }
    static QString NameOfGroup(gid_t id)
    {
        auto const* group = ::getgrgid(id);
        return group ? QString::fromLocal8Bit(group->gr_name) : QString::number(id);
    }
    static bool IsAdministrator(QString const& name)
    {
        for (auto const* groupName : { "wheel", "sudo" }) {
            auto const* group = ::getgrnam(groupName);
            for (char** member = group ? group->gr_mem : nullptr; member && *member; ++member) {
                if (name == QString::fromLocal8Bit(*member))
                    return true;
            }
        }
        return false;
    }
    void Update()
    {
        auto const name = Selected();
        m_remove->setEnabled(!name.isEmpty() && name != m_me && name != QLatin1String("root"));
        m_password->setEnabled(!name.isEmpty());
        m_text->setText(name.isEmpty() ? QString() : tr("To change the password for %1, click Set Password. A terminal asks for it.").arg(name));
    }
    QTreeWidget* m_list;
    QPushButton* m_remove;
    QPushButton* m_password;
    QLabel* m_text;
    QString m_me;
};

// How to log on, which only Windows XP lets one choose
class LogonTab final : public SettingsTab {
    Q_OBJECT
public:
    LogonTab()
    {
        Picture(this, "system-users", 14, 12);
        Text(this, tr("Select logon and logoff options."), 60, 20, 300);
        m_welcome = new QCheckBox(tr("&Use the Welcome screen"), this);
        m_welcome->setGeometry(14, 60, 340, 17);
        auto bold = m_welcome->font();
        bold.setBold(true);
        m_welcome->setFont(bold);
        Text(this, tr("By using the Welcome screen, you can simply click your account name to log on. If you turn off this feature, the classic logon prompt asks for your user name instead. This also decides how a locked screen looks."), 32, 80, 330, 70);
        connect(m_welcome, &QCheckBox::toggled, this, &LogonTab::Modified);
    }
    void Load(ConfigFile const& settings) override
    {
        QSignalBlocker const blocker(this);
        m_before = settings.GetBool("Shell", "WelcomeScreen").value_or(true);
        m_welcome->setChecked(m_before);
    }
    void Save(ConfigFile& settings) override
    {
        bool const now = m_welcome->isChecked();
        if (std::exchange(m_before, now) == now)
            return;
        settings.Set("Shell", "WelcomeScreen", now ? "true" : "false");
        // The login screen has settings of its own, which belong to root.
        if (!QFileInfo::exists(QStringLiteral("/usr/local/share/Vitre32/Login/Vitre32/Settings.ini")))
            return;
        QTemporaryFile copy;
        if (!copy.open() || !settings.Save(copy.fileName().toStdString()))
            return;
        RootDialog::Run(this, tr("User Accounts"), tr("change the login screen"), { QCoreApplication::applicationDirPath() + QStringLiteral("/ImportWindows"), QStringLiteral("--share-settings"), copy.fileName() });
    }

private:
    QCheckBox* m_welcome;
    bool m_before { true };
};

}

void ShowUsers()
{
    // Since Windows Vista, these are pages of the Control Panel.
    if (XdgPaths::IsSince("Vista")) {
        Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/FileManager"), QStringLiteral("control:/UserAccounts") });
        QTimer::singleShot(0, qApp, &QCoreApplication::quit);
        return;
    }
    auto* window = new SettingsWindow(ForEdition(UsersTab::tr("Users and Passwords"), UsersTab::tr("User Accounts"), UsersTab::tr("User Accounts")));
    window->setAttribute(Qt::WA_DeleteOnClose);
    window->SetSize(398, 443);
    window->AddTab(new UsersTab, UsersTab::tr("Users"), QStringLiteral("users"));
    if (XdgPaths::Edition() == "XP")
        window->AddTab(new LogonTab, LogonTab::tr("Logon"), QStringLiteral("logon"));
    window->show();
}

}

#include "Users.moc"
