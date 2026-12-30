// SPDX-License-Identifier: BSD-2-Clause
// "Users and Passwords" of Windows 2000, which later versions have as User Accounts behind
// "control userpasswords2". All places are those of the dialogs 105, 113, 116 and 118 in
// netplwiz.dll, and were compared with the real ones.
#include "Widgets.h"

#include <LibVitreCore/ForEdition.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/Accounts.h>
#include <LibVitreShell/AutoLogon.h>
#include <LibVitreShell/Launcher.h>
#include <LibVitreShell/RootCommand.h>
#include <LibVitreShell/RootDialog.h>
#include <LibVitreWayland/ShellClient.h>

#include <QCheckBox>
#include <QCoreApplication>
#include <QEventLoop>
#include <QGroupBox>
#include <QHeaderView>
#include <QInputDialog>
#include <QLineEdit>
#include <QMessageBox>
#include <QStandardPaths>
#include <QTimer>
#include <QTreeWidget>

#include <utility>

namespace Vitre {

namespace {

QString Tr(char const* text) { return QCoreApplication::translate("Vitre::UsersTab", text); }
QString Title() { return XdgPaths::Edition() == "2000" ? Tr("Users and Passwords") : Tr("User Accounts"); }

QIcon Icon(char const* name, char const* fallback) { return QIcon::fromTheme(QLatin1String(name), QIcon::fromTheme(QLatin1String(fallback))); }

QLabel* PictureOf(QWidget* parent, char const* name, char const* fallback, int x, int y)
{
    auto* label = new QLabel(parent);
    label->setPixmap(Icon(name, fallback).pixmap(32, 32));
    label->setGeometry(x, y, 32, 32);
    return label;
}

// A dialog in the units of Windows, whose letters are wider since Vista
class SmallDialog : public QDialog {
public:
    SmallDialog(QString const& title, int width, int height, QWidget* parent)
        : QDialog(parent)
        , m_isWide(XdgPaths::IsSince("Vista"))
    {
        setWindowTitle(title);
        MarkAsDialog(*this);
        setFixedSize(Place(0, 0, width, height).size());
    }

protected:
    QRect Place(int x, int y, int width, int height) const
    {
        int const down = m_isWide ? 15 : 13;
        auto const across = [&](int value) { return m_isWide ? value * 7 / 4 : value * 6 / 4; };
        return { across(x), y * down / 8, across(width), height * down / 8 };
    }
    QLabel* AddText(QString const& text, QRect const& area)
    {
        auto* label = new QLabel(text, this);
        label->setGeometry(area);
        label->setWordWrap(area.height() > 20);
        label->setAlignment(Qt::AlignLeft | Qt::AlignTop);
        return label;
    }
    QLineEdit* AddField(QString const& name, int textY, int fieldY, bool isPassword)
    {
        auto* field = new QLineEdit(this);
        field->setGeometry(Place(83, fieldY, 166, 14));
        AddText(name, Place(7, textY, 75, 9))->setBuddy(field);
        if (isPassword)
            field->setEchoMode(QLineEdit::Password);
        return field;
    }
    void AddButtons(int y)
    {
        auto* ok = new QPushButton(Tr("OK"), this);
        ok->setGeometry(Place(143, y, 50, 14));
        ok->setDefault(true);
        connect(ok, &QPushButton::clicked, this, [this] { Done(); });
        auto* cancel = new QPushButton(Tr("Cancel"), this);
        cancel->setGeometry(Place(199, y, 50, 14));
        connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    }
    // Both fields, as nobody sees what is typed
    bool AreSame(QLineEdit& one, QLineEdit& other)
    {
        if (one.text() == other.text())
            return true;
        QMessageBox::warning(this, windowTitle(), Tr("The password and the confirmation you typed do not match. Please retype this information."));
        one.clear();
        other.clear();
        one.setFocus();
        return false;
    }
    virtual void Done() = 0;

private:
    bool const m_isWide;
};

class AutoLogonDialog final : public SmallDialog {
public:
    AutoLogonDialog(QString const& user, QWidget* parent)
        : SmallDialog(Tr("Automatically Log On"), 256, 116, parent)
    {
        PictureOf(this, "vitre32-logon-keys", "dialog-password", Place(7, 7, 0, 0).x(), Place(7, 7, 0, 0).y());
        AddText(Tr("You can set up your computer so that users do not have to type a user name and password to log on. To do this, specify a user that will be automatically logged on below:"), Place(35, 7, 214, 26));
        m_user = AddField(Tr("&User name:"), 40, 38, false);
        m_password = AddField(Tr("&Password:"), 58, 56, true);
        m_again = AddField(Tr("&Confirm Password:"), 76, 74, true);
        AddButtons(95);
        connect(m_user, &QLineEdit::textChanged, this, &AutoLogonDialog::Update);
        m_user->setText(user);
        Update();
        (user.isEmpty() ? m_user : m_password)->setFocus();
    }

protected:
    void Done() override
    {
        auto const name = m_user->text().trimmed();
        if (name.isEmpty()) {
            QMessageBox::warning(this, windowTitle(), Tr("You must enter a user name to continue."));
            m_user->setFocus();
            return;
        }
        auto const all = UserEntry::All();
        auto const found = std::ranges::find_if(all, [&](auto const& entry) { return entry.login == name || entry.name.compare(name, Qt::CaseInsensitive) == 0; });
        if (found == all.end()) {
            QMessageBox::warning(this, windowTitle(), Tr("There is no user \"%1\" on this computer.").arg(name));
            m_user->setFocus();
            return;
        }
        if (IsMine() && !AreSame(*m_password, *m_again))
            return;
        // Whoever may change that anyway has already typed the password that it takes.
        bool const isDone = IsMine() ? Apply(found->login) : RootDialog::Run(this, windowTitle(), Tr("log on %1 automatically").arg(found->name), AutoLogon::CommandFor(found->login));
        if (isDone)
            accept();
    }

private:
    bool IsMine() const
    {
        auto const me = UserEntry::Find({});
        auto const name = m_user->text().trimmed();
        return me.isAdministrator && RootCommand::HasSudo() && (name == me.login || name.compare(me.name, Qt::CaseInsensitive) == 0);
    }
    // That of somebody else is no matter of this user, and is not needed: an administrator
    // is asked instead.
    void Update()
    {
        for (auto* field : { m_password, m_again }) {
            field->setEnabled(IsMine());
            field->setPlaceholderText({});
        }
    }
    bool Apply(QString const& login)
    {
        RootCommand command;
        QEventLoop loop;
        bool isGood = false;
        bool isWrong = false;
        connect(&command, &RootCommand::Finished, &loop, [&](int code) {
            isGood = code == 0;
            loop.quit();
        });
        connect(&command, &RootCommand::WrongPassword, &loop, [&] {
            isWrong = true;
            loop.quit();
        });
        setEnabled(false);
        command.Start(AutoLogon::CommandFor(login), true, m_password->text());
        loop.exec(QEventLoop::ExcludeUserInputEvents);
        setEnabled(true);
        if (isGood)
            return true;
        QMessageBox::warning(this, windowTitle(), isWrong ? Tr("The user name or password is incorrect.") : QString::fromLocal8Bit(command.Output()).trimmed());
        m_password->clear();
        m_again->clear();
        m_password->setFocus();
        return false;
    }

    QLineEdit* m_user;
    QLineEdit* m_password;
    QLineEdit* m_again;
};

class ResetPasswordDialog final : public SmallDialog {
public:
    ResetPasswordDialog(UserEntry const& user, QWidget* parent)
        : SmallDialog(XdgPaths::Edition() == "2000" ? Tr("Set Password") : Tr("Reset Password"), 256, 64, parent)
        , m_entry(user)
        , m_password(AddField(Tr("New &password:"), 9, 7, true))
        , m_again(AddField(Tr("&Confirm new password:"), 27, 25, true))
    {
        AddButtons(43);
        m_password->setFocus();
    }

protected:
    void Done() override
    {
        if (m_password->text().isEmpty() || !AreSame(*m_password, *m_again))
            return;
        QString why;
        if (m_entry.SetPassword(this, m_password->text(), why))
            accept();
        else if (!why.isEmpty())
            QMessageBox::warning(this, windowTitle(), why);
    }

private:
    UserEntry const m_entry;
    QLineEdit* m_password;
    QLineEdit* m_again;
};

class UsersTab final : public SettingsTab {
    Q_OBJECT
public:
    UsersTab()
    {
        PictureOf(this, "vitre32-users-access", "system-users", 10, 11);
        Text(this, tr("Use the list below to grant or deny users access to your computer, and to change passwords and other settings."), 52, 11, 315, 30);
        m_must = new QCheckBox(tr("Users must &enter a user name and password to use this computer."), this);
        m_must->setGeometry(10, 55, 357, 17);
        auto* title = Text(this, tr("&Users for this computer:"), 10, 79, 200);
        m_list = new QTreeWidget(this);
        m_list->setGeometry(10, 97, 357, 117);
        m_list->setHeaderLabels({ tr("User Name"), tr("Group") });
        m_list->setRootIsDecorated(false);
        m_list->setAccessibleName(tr("Users for this computer:"));
        m_list->header()->resizeSection(0, 168);
        title->setBuddy(m_list);
        m_add = Button(this, tr("A&dd..."), 130, 223);
        m_remove = Button(this, tr("&Remove"), 211, 223);
        m_properties = Button(this, tr("Pr&operties"), 292, 223);
        m_box = new QGroupBox(this);
        m_box->setGeometry(10, 255, 357, 88);
        PictureOf(this, "vitre32-user-local", "dialog-password", 24, 278);
        m_text = Text(this, {}, 63, 278, 290, 28);
        bool const isOld = XdgPaths::Edition() == "2000";
        m_password = Button(this, isOld ? tr("Set &Password...") : tr("Reset &Password..."), isOld ? 244 : 229, 307, isOld ? 111 : 126);

        connect(m_list, &QTreeWidget::itemSelectionChanged, this, &UsersTab::Update);
        connect(m_must, &QCheckBox::clicked, this, [this] {
            if (!m_must->isChecked() && !m_isPossible) {
                m_must->setChecked(true);
                if (QMessageBox::question(this, Title(), tr("This needs the login screen of Vitre32, which this computer doesn't use yet. Do you want to turn it on?")) == QMessageBox::Yes)
                    Launcher::Run(XdgPaths::IsSince("Vista") ? QStringList { QCoreApplication::applicationDirPath() + QStringLiteral("/FileManager"), QStringLiteral("control:/LoginScreen") } : QStringList { QCoreApplication::applicationDirPath() + QStringLiteral("/Setup") });
                return;
            }
            Update();
            Q_EMIT Modified();
        });
        connect(m_add, &QPushButton::clicked, this, &UsersTab::Add);
        connect(m_remove, &QPushButton::clicked, this, [this] {
            auto const user = Chosen();
            if (QMessageBox::warning(this, Title(), tr("Do you want to remove %1? The user's files stay in the home directory.").arg(user.name), QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes && user.Delete(this, false))
                Fill();
        });
        connect(m_properties, &QPushButton::clicked, this, [] { Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/Console"), QStringLiteral("users") }); });
        connect(m_password, &QPushButton::clicked, this, [this] { ResetPasswordDialog(Chosen(), this).exec(); });
        m_isPossible = AutoLogon::IsPossible();
        m_automatic = AutoLogon::User();
        m_must->setChecked(m_automatic.isEmpty());
        Fill();
    }
    void Load(ConfigFile const&) override { }
    void Save(ConfigFile&) override { }
    bool Confirm() override
    {
        if (m_must->isChecked() == m_automatic.isEmpty())
            return true;
        bool isDone = false;
        if (m_must->isChecked())
            isDone = RootDialog::Run(this, Title(), tr("change how users log on"), AutoLogon::CommandFor({}));
        else
            isDone = AutoLogonDialog(m_list->selectedItems().isEmpty() ? QString() : Chosen().login, this).exec() == QDialog::Accepted;
        m_automatic = AutoLogon::User();
        // As in the original, the box says again how it is.
        if (!isDone)
            m_must->setChecked(m_automatic.isEmpty());
        Update();
        return isDone;
    }

private:
    UserEntry Chosen() const
    {
        auto const chosen = m_list->selectedItems();
        return chosen.isEmpty() ? UserEntry {} : UserEntry::Find(chosen.first()->data(0, Qt::UserRole).toString());
    }

    void Add()
    {
        bool isGiven = false;
        auto const name = QInputDialog::getText(this, tr("Add New User"), tr("&User name:"), QLineEdit::Normal, {}, &isGiven).trimmed();
        if (!isGiven || name.isEmpty())
            return;
        if (UserEntry::LoginFor(name).isEmpty()) {
            QMessageBox::warning(this, tr("Add New User"), tr("A user name begins with a letter, and has no colon or comma."));
            return;
        }
        if (!UserEntry::Create(this, name, false))
            return;
        Fill();
        ResetPasswordDialog(UserEntry::Find(UserEntry::LoginFor(name)), this).exec();
    }

    void Fill()
    {
        m_list->clear();
        for (auto const& user : UserEntry::All()) {
            auto* item = new QTreeWidgetItem(m_list, { user.login, user.isAdministrator ? tr("Administrators") : tr("Users") });
            item->setIcon(0, Icon("vitre32-user-local", "system-users"));
            item->setData(0, Qt::UserRole, user.login);
            item->setSelected(user.isMe);
        }
        Update();
    }

    void Update()
    {
        // Without a password, nobody has to be told apart.
        bool const isUsable = m_must->isChecked();
        auto const user = Chosen();
        bool const isChosen = isUsable && !user.login.isEmpty();
        // Gray, but its letters stay black, as in the original
        m_list->setAttribute(Qt::WA_TransparentForMouseEvents, !isUsable);
        m_list->setFocusPolicy(isUsable ? Qt::StrongFocus : Qt::NoFocus);
        auto colors = m_list->palette();
        colors.setColor(QPalette::Base, isUsable ? palette().color(QPalette::Base) : palette().color(QPalette::Button));
        m_list->setPalette(colors);
        m_add->setEnabled(isUsable);
        m_remove->setEnabled(isChosen && !user.isMe && user.login != QLatin1String("root"));
        m_properties->setEnabled(isChosen);
        m_password->setEnabled(isChosen && !user.isMe);
        m_box->setTitle(tr("Password for %1").arg(user.login));
        m_text->setText(user.login.isEmpty() ? QString()
                : user.isMe                  ? tr("To change your password, press Ctrl-Alt-Del and select Change Password.")
                : XdgPaths::Edition() == "2000" ? tr("To change the password for %1, click Set Password.").arg(user.login)
                                                : tr("To change the password for %1, click Reset Password.").arg(user.login));
    }

    QCheckBox* m_must;
    QTreeWidget* m_list;
    QPushButton* m_add;
    QPushButton* m_remove;
    QPushButton* m_properties;
    QGroupBox* m_box;
    QLabel* m_text;
    QPushButton* m_password;
    bool m_isPossible { false };
    QString m_automatic;
};

// Without certificates and the logon with Ctrl+Alt+Del, which there is nothing for here
class AdvancedTab final : public SettingsTab {
public:
    AdvancedTab()
    {
        bool const isOld = XdgPaths::Edition() == "2000";
        int y = 11;
        if (!isOld) {
            auto* passwords = new QGroupBox(Tr("Passwords"), this);
            passwords->setGeometry(10, y, 357, 100);
            Text(this, Tr("You can manage the passwords you have stored on this computer"), 21, 34, 336, 30);
            auto* manage = Button(this, Tr("&Manage Passwords"), 238, 78, 117);
            QString program;
            for (auto const* name : { "kwalletmanager5", "kwalletmanager6", "kwalletmanager", "seahorse" })
                program = program.isEmpty() ? QStandardPaths::findExecutable(QLatin1String(name)) : program;
            manage->setEnabled(!program.isEmpty());
            connect(manage, &QPushButton::clicked, this, [program] { Launcher::Run({ program }); });
            y = 117;
        }
        auto* users = new QGroupBox(isOld ? Tr("Advanced User Management") : Tr("Advanced user management"), this);
        users->setGeometry(10, y, 357, 88);
        PictureOf(this, "vitre32-users-access", "system-users", 21, y + 23);
        Text(this, Tr("Local Users and Groups can be used to perform advanced user management tasks."), 62, y + 23, 295, 28);
        connect(Button(this, Tr("Ad&vanced"), 282, y + 54), &QPushButton::clicked, this, [] { Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/Console"), QStringLiteral("users") }); });
    }
    void Load(ConfigFile const&) override { }
    void Save(ConfigFile&) override { }
};

}

void ShowUserList()
{
    auto* window = new SettingsWindow(Title());
    window->setWindowIcon(Icon("vitre32-users-access", "system-users"));
    window->setAttribute(Qt::WA_DeleteOnClose);
    window->SetSize(398, 423);
    window->AddTab(new UsersTab, Tr("Users"), QStringLiteral("users"));
    window->AddTab(new AdvancedTab, Tr("Advanced"), QStringLiteral("advanced"));
    window->show();
}

void ShowUsers()
{
    // "control userpasswords2" is that window in all versions.
    if (XdgPaths::Edition() == "2000" || QCoreApplication::arguments().value(2) == QLatin1String("list")) {
        ShowUserList();
        return;
    }
    // Since Windows Vista, these are pages of the Control Panel.
    if (XdgPaths::IsSince("Vista")) {
        Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/FileManager"), QStringLiteral("control:/UserAccounts") });
        QTimer::singleShot(0, qApp, &QCoreApplication::quit);
        return;
    }
    ShowUsersOfXp(QCoreApplication::arguments().value(2));
}

}

#include "Users.moc"
