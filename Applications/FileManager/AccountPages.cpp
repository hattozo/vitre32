// SPDX-License-Identifier: BSD-2-Clause
// User Accounts, as it is since Windows Vista: pages instead of a window. All places
// are those of Windows 7. The system's own commands make the changes.
#include "SettingsPages.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreShell/Account.h>
#include <LibVitreShell/Banner.h>
#include <LibVitreShell/Launcher.h>
#include <LibVitreShell/PasswordChanger.h>
#include <LibVitreShell/RootDialog.h>

#include <QAbstractButton>
#include <QDir>
#include <QFileDialog>
#include <QImageReader>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPainter>
#include <QProcess>
#include <QPushButton>
#include <QRadioButton>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTemporaryFile>

#include <grp.h>
#include <pwd.h>
#include <unistd.h>

namespace Vitre {

namespace {

constexpr int s_left = 103;  // of pages without links at their left
constexpr int s_width = 580; // of what stands there

struct Account {
    QString login;
    QString name;
    bool isAdministrator { false };
    bool isMe { false };
};

// The group whose members may become root
QString AdministratorGroup()
{
    for (auto const* name : { "wheel", "sudo" }) {
        if (::getgrnam(name))
            return QString::fromLatin1(name);
    }
    return {};
}

Account MakeAccount(passwd const& user)
{
    Account account { QString::fromLocal8Bit(user.pw_name), {}, user.pw_uid == 0, user.pw_uid == ::getuid() };
    account.name = UserName(account.login);
    return account;
}

void FindRights(Account& account)
{
    for (auto const* name : { "wheel", "sudo" }) {
        auto const* group = ::getgrnam(name);
        for (char** member = group ? group->gr_mem : nullptr; member && *member; ++member)
            account.isAdministrator = account.isAdministrator || account.login == QString::fromLocal8Bit(*member);
    }
}

QList<Account> Accounts()
{
    QList<Account> all;
    QList<QByteArray> logins;
    ::setpwent();
    while (auto const* user = ::getpwent()) {
        // The others are for services.
        QByteArray const shell(user->pw_shell);
        if (user->pw_uid >= 1000 && user->pw_uid < 60000 && !shell.endsWith("nologin") && !shell.endsWith("/false"))
            logins << user->pw_name;
    }
    ::endpwent();
    for (auto const& login : std::as_const(logins)) {
        if (auto const* user = ::getpwnam(login.constData()))
            all << MakeAccount(*user);
    }
    for (auto& account : all)
        FindRights(account);
    std::ranges::stable_sort(all, [](auto const& a, auto const& b) { return a.isMe && !b.isMe; });
    return all;
}

// The one that the other pages are about: that of the user, or one that was chosen
QString s_chosen;

Account Chosen()
{
    auto const* user = s_chosen.isEmpty() ? ::getpwuid(::getuid()) : ::getpwnam(s_chosen.toLocal8Bit().constData());
    if (!user)
        return { QString::number(::getuid()), QString::number(::getuid()), false, true };
    auto account = MakeAccount(*user);
    FindRights(account);
    return account;
}

QString TypeOf(Account const& account) { return account.isAdministrator ? SettingsPage::tr("Administrator") : SettingsPage::tr("Standard user"); }

// Its picture in a frame, the name and what it may do
class AccountTile final : public QAbstractButton {
public:
    enum class Look { Plain, Box, Choice };
    AccountTile(Account const& account, Look look, QWidget* parent)
        : QAbstractButton(parent)
        , m_account(account)
        , m_look(look)
    {
        setAccessibleName(account.name);
        setAttribute(Qt::WA_Hover);
        if (look == Look::Choice)
            setCursor(Qt::PointingHandCursor);
        else
            setFocusPolicy(Qt::NoFocus);
        resize(look == Look::Choice ? QSize(250, 77) : look == Look::Box ? QSize(240, 87) : QSize(400, 70));
        SetPicture(UserPicture(account.login));
    }
    void SetPicture(QPixmap const& picture)
    {
        m_picture = picture;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        if (m_look == Look::Box || (m_look == Look::Choice && (underMouse() || hasFocus()))) {
            QLinearGradient light(0, 0, 0, height());
            light.setColorAt(0, QColor(252, 253, 255));
            light.setColorAt(1, QColor(238, 244, 252));
            painter.setRenderHint(QPainter::Antialiasing);
            painter.setBrush(light);
            painter.setPen(QColor(200, 217, 238));
            painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 2, 2);
            painter.setRenderHint(QPainter::Antialiasing, false);
        }
        QPoint const corner = m_look == Look::Box ? QPoint(12, 11) : m_look == Look::Choice ? QPoint(12, 6) : QPoint(2, 2);
        painter.drawPixmap(QRect(corner + QPoint(8, 8), QSize(48, 48)), m_picture);
        painter.drawPixmap(corner, PictureFrame());
        auto large = font();
        large.setPixelSize(15);
        painter.setFont(large);
        painter.setPen(palette().color(QPalette::WindowText));
        QRect const text(corner.x() + 75, corner.y() + 15, width() - corner.x() - 80, 20);
        painter.drawText(text, Qt::AlignLeft | Qt::AlignVCenter, painter.fontMetrics().elidedText(m_account.name, Qt::ElideRight, text.width()));
        painter.setFont(font());
        painter.drawText(text.translated(0, 18), Qt::AlignLeft | Qt::AlignVCenter, TypeOf(m_account));
    }

private:
    Account m_account;
    Look m_look;
    QPixmap m_picture;
};

// What all of them have
class AccountPage : public SettingsPage {
public:
    bool HasPane() const override { return false; }
    bool IsCentered() const override { return !HasPane(); }
    void PaintBands(QPainter& painter, QRect const& all) const override
    {
        if (m_do)
            painter.fillRect(all.x(), all.y() + m_line, all.width(), 1, QColor(204, 204, 204));
    }
    int ContentHeight(int) const override { return m_line + 60; }

protected:
    using SettingsPage::SettingsPage;

    // Both below a line at that height
    void AddButtons(int line, QString const& accept)
    {
        m_line = line;
        auto* cancel = new QPushButton(tr("Cancel"), this);
        cancel->setGeometry(s_left + s_width - 75, line + 10, 74, 22);
        connect(cancel, &QPushButton::clicked, this, [this] { Q_EMIT Left(); });
        m_do = new QPushButton(accept, this);
        int const width = std::max(74, m_do->fontMetrics().horizontalAdvance(accept) + 32);
        m_do->setGeometry(cancel->x() - 8 - width, line + 10, width, 22);
        m_do->setDefault(true);
        connect(m_do, &QPushButton::clicked, this, [this] { Accept(); });
    }
    QLineEdit* AddField(QString const& cue, int y, bool isSecret)
    {
        auto* field = new QLineEdit(this);
        field->setGeometry(s_left, y, 185, 20);
        field->setPlaceholderText(cue);
        field->setAccessibleName(cue);
        if (isSecret)
            field->setEchoMode(QLineEdit::Password);
        connect(field, &QLineEdit::returnPressed, this, [this] {
            if (m_do && m_do->isEnabled())
                m_do->click();
        });
        return field;
    }
    void AddShield(int x, int y)
    {
        auto* shield = new QLabel(this);
        shield->setPixmap(QIcon::fromTheme(QStringLiteral("vitre32-shield"), QIcon::fromTheme(QStringLiteral("security-high"))).pixmap(16, 16));
        shield->setGeometry(x, y, 16, 16);
    }
    bool RunAsRoot(QString const& purpose, QStringList const& command)
    {
        if (QStandardPaths::findExecutable(command.first()).isEmpty() && !QFileInfo::exists(QStringLiteral("/usr/sbin/") + command.first())) {
            QMessageBox::warning(this, tr("User Accounts"), tr("This system has no command \"%1\", which is needed for this.").arg(command.first()));
            return false;
        }
        return RootDialog::Run(this, tr("User Accounts"), purpose, command);
    }
    void paintEvent(QPaintEvent* event) override
    {
        SettingsPage::paintEvent(event);
        if (m_do)
            QPainter(this).fillRect(0, m_line, width(), 1, QColor(204, 204, 204));
    }

    QPushButton* m_do { nullptr };
    int m_line { 300 };
};

// Which starts a program, if one of them is there
bool RunFirst(std::initializer_list<char const*> programs)
{
    for (auto const* program : programs) {
        if (!QStandardPaths::findExecutable(QLatin1String(program)).isEmpty()) {
            Launcher::Run({ QLatin1String(program) });
            return true;
        }
    }
    return false;
}

class HomePage final : public AccountPage {
public:
    explicit HomePage(QWidget* parent)
        : AccountPage(parent)
    {
        s_chosen.clear();
        auto const me = Vitre::Chosen();
        AddTitle(tr("Make changes to your user account"), 23, 20);
        auto const go = [this](QString const& text, int y, char const* page) {
            connect(AddLink(text, 45, y), &QAbstractButton::clicked, this, [this, page] { Q_EMIT Chosen(QLatin1String(page)); });
        };
        go(tr("Change your password"), 61, "ChangePassword");
        go(tr("Change your picture"), 83, "ChangePicture");
        go(tr("Change your account name"), 105, "ChangeAccountName");
        AddShield(23, 146);
        go(tr("Manage another account"), 146, "ManageAccounts");
        m_tile = new AccountTile(me, AccountTile::Look::Box, this);
    }
    bool HasPane() const override { return true; }

protected:
    void resizeEvent(QResizeEvent* event) override
    {
        AccountPage::resizeEvent(event);
        m_tile->move(std::max(300, width() - 252), 54);
    }

private:
    AccountTile* m_tile;
};

class ManagePage final : public AccountPage {
public:
    explicit ManagePage(QWidget* parent)
        : AccountPage(parent)
    {
        AddTitle(tr("Choose the account you would like to change"), s_left, 21);
        auto const all = Accounts();
        m_box = QRect(s_left, 55, s_width, std::max(283, (int(all.size()) + 1) / 2 * 87 + 20));
        for (int i = 0; i < all.size(); ++i) {
            auto* tile = new AccountTile(all[i], AccountTile::Look::Choice, this);
            tile->move(m_box.x() + 9 + i % 2 * 290, m_box.y() + 10 + i / 2 * 87);
            connect(tile, &QAbstractButton::clicked, this, [this, login = all[i].login, isMe = all[i].isMe] {
                s_chosen = login;
                Q_EMIT Chosen(isMe ? QStringLiteral("UserAccounts") : QStringLiteral("ChangeAccount"));
            });
        }
        int const y = m_box.bottom() + 5;
        connect(AddLink(tr("Create a new account"), s_left, y), &QAbstractButton::clicked, this, [this] { Q_EMIT Chosen(QStringLiteral("CreateAccount")); });
        connect(AddLink(tr("Go to the main User Accounts page"), s_left, y + 22), &QAbstractButton::clicked, this, [this] { Q_EMIT Chosen(QStringLiteral("UserAccounts")); });
        m_line = y + 20;
    }

protected:
    void paintEvent(QPaintEvent* event) override
    {
        AccountPage::paintEvent(event);
        QPainter painter(this);
        painter.setPen(QColor(204, 204, 204));
        painter.drawRect(m_box.adjusted(0, 0, -1, -1));
    }

private:
    QRect m_box;
};

class OtherPage final : public AccountPage {
public:
    explicit OtherPage(QWidget* parent)
        : AccountPage(parent)
    {
        auto const account = Vitre::Chosen();
        AddTitle(tr("Make changes to %1's account").arg(account.name), s_left, 21);
        int y = 54;
        for (auto const& [text, page] : { std::pair { tr("Change the account name"), "ChangeAccountName" }, { tr("Change the password"), "ChangePassword" }, { tr("Change the picture"), "ChangePicture" },
                 { tr("Change the account type"), "ChangeAccountType" }, { tr("Delete the account"), "DeleteAccount" } }) {
            connect(AddLink(text, s_left, y), &QAbstractButton::clicked, this, [this, page] { Q_EMIT Chosen(QLatin1String(page)); });
            y += 22;
        }
        connect(AddLink(tr("Manage another account"), s_left, y + 7), &QAbstractButton::clicked, this, [this] { Q_EMIT Chosen(QStringLiteral("ManageAccounts")); });
        auto* tile = new AccountTile(account, AccountTile::Look::Box, this);
        tile->move(s_left + s_width - 240, 48);
    }
};

// A picture that can be chosen
class PictureChoice final : public QAbstractButton {
public:
    PictureChoice(QString const& path, QWidget* parent)
        : QAbstractButton(parent)
        , m_path(path)
        , m_picture(QPixmap(path).scaled(48, 48, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation))
    {
        setCheckable(true);
        setAutoExclusive(true);
        setAttribute(Qt::WA_Hover);
        setAccessibleName(QFileInfo(path).completeBaseName());
        resize(58, 58);
    }
    QString const& Path() const { return m_path; }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        if (auto const* skin = ThemeWatcher::Instance().Current().GetSkin(); skin && (isChecked() || underMouse())) {
            QtCanvas canvas(painter);
            skin->Draw(canvas, FromQRect(rect()), isChecked() ? "explorer::listview.listitem(selected)" : "explorer::listview.listitem(hot)");
        }
        painter.drawPixmap(QRect(5, 5, 48, 48), m_picture, QRect((m_picture.width() - 48) / 2, (m_picture.height() - 48) / 2, 48, 48));
    }

private:
    QString m_path;
    QPixmap m_picture;
};

class PicturePage final : public AccountPage {
public:
    explicit PicturePage(QWidget* parent)
        : AccountPage(parent)
        , m_account(Vitre::Chosen())
    {
        AddTitle(m_account.isMe ? tr("Choose a new picture for your account") : tr("Choose a new picture for %1's account").arg(m_account.name), s_left, 21);
        m_tile = new AccountTile(m_account, AccountTile::Look::Plain, this);
        m_tile->move(s_left + 2, 58);
        // The login screen runs as another user, who may not see into this directory.
        bool const isPrivate = !QFile::permissions(QDir::homePath()).testFlag(QFile::ExeOther);
        AddText(!m_account.isMe ? tr("The picture you choose will appear on the login screen.")
                : isPrivate     ? tr("The picture you choose will appear on the Start menu and while the computer is locked.")
                                : tr("The picture you choose will appear on the login screen and on the Start menu."),
            s_left, 135, s_width);
        QStringList paths;
        for (auto const& directory : XdgPaths::ResourceDirs()) {
            QDir const pictures(QString::fromStdString((directory / "UserPictures").string()));
            for (auto const& file : pictures.entryInfoList({ QStringLiteral("*.png"), QStringLiteral("*.jpg"), QStringLiteral("*.bmp") }, QDir::Files, QDir::Name))
                paths << file.filePath();
            if (!paths.isEmpty())
                break;
        }
        int const rows = std::max<int>(1, (int(paths.size()) + 8) / 9);
        m_box = QRect(s_left, 163, s_width, 12 + rows * 60);
        for (int i = 0; i < paths.size(); ++i) {
            auto* choice = new PictureChoice(paths[i], this);
            choice->move(m_box.x() + 8 + i % 9 * 62, m_box.y() + 7 + i / 9 * 60);
            connect(choice, &QAbstractButton::clicked, this, [this, path = paths[i]] { Take(path); });
        }
        connect(AddLink(tr("Browse for more pictures..."), s_left, m_box.bottom() + 7), &QAbstractButton::clicked, this, [this] {
            auto const path = QFileDialog::getOpenFileName(this, tr("Open"), QStandardPaths::writableLocation(QStandardPaths::PicturesLocation), tr("Pictures (*.png *.jpg *.jpeg *.bmp *.gif *.webp)"));
            if (!path.isEmpty())
                Take(path);
        });
        AddButtons(m_box.bottom() + 29, tr("Change Picture"));
        m_do->setEnabled(false);
    }

protected:
    void Accept() override
    {
        QImage const wanted = m_wanted.scaled(256, 256, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
        auto const square = wanted.copy((wanted.width() - 256) / 2, (wanted.height() - 256) / 2, 256, 256);
        if (m_account.isMe) {
            auto const path = QDir::homePath() + QStringLiteral("/.face");
            if (!square.save(path, "PNG")) {
                QMessageBox::warning(this, tr("User Accounts"), tr("The picture could not be saved."));
                return;
            }
            QFile::setPermissions(path, QFile::permissions(path) | QFile::ReadGroup | QFile::ReadOther); // for the login screen
        } else {
            QTemporaryFile file;
            if (!file.open() || !square.save(&file, "PNG") || !file.flush())
                return;
            if (!RunAsRoot(tr("change the picture of %1").arg(m_account.name), { QStringLiteral("install"), QStringLiteral("-D"), QStringLiteral("-m"), QStringLiteral("644"), file.fileName(), QStringLiteral("/var/lib/AccountsService/icons/") + m_account.login }))
                return;
        }
        Q_EMIT Left();
    }
    void paintEvent(QPaintEvent* event) override
    {
        AccountPage::paintEvent(event);
        QPainter painter(this);
        painter.setPen(QColor(204, 204, 204));
        painter.drawRect(m_box.adjusted(0, 0, -1, -1));
    }

private:
    void Take(QString const& path)
    {
        QImageReader reader(path);
        reader.setAutoTransform(true);
        auto const picture = reader.read();
        if (picture.isNull()) {
            QMessageBox::warning(this, tr("User Accounts"), tr("This file can't be used as a picture."));
            return;
        }
        m_wanted = picture;
        auto const small = picture.scaled(48, 48, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
        m_tile->SetPicture(QPixmap::fromImage(small.copy((small.width() - 48) / 2, (small.height() - 48) / 2, 48, 48)));
        m_do->setEnabled(true);
    }

    Account m_account;
    AccountTile* m_tile;
    QRect m_box;
    QImage m_wanted;
};

class PasswordPage final : public AccountPage {
public:
    explicit PasswordPage(QWidget* parent)
        : AccountPage(parent)
        , m_account(Vitre::Chosen())
    {
        AddTitle(m_account.isMe ? tr("Change your password") : tr("Change %1's password").arg(m_account.name), s_left, 21);
        auto* tile = new AccountTile(m_account, AccountTile::Look::Plain, this);
        tile->move(s_left + 2, 58);
        int y = 137;
        if (m_account.isMe) {
            m_old = AddField(tr("Current password"), y, true);
            y += 36;
        }
        m_new = AddField(tr("New password"), y, true);
        m_again = AddField(tr("Confirm new password"), y + 24, true);
        AddText(tr("If your password contains capital letters, they must be typed the same way every time you log on."), s_left, y + 47, s_width);
        m_error = AddText({}, s_left, y + 70, s_width);
        m_error->setFixedHeight(48);
        AddButtons(y + 126, tr("Change password"));
        (m_old ? m_old : m_new)->setFocus();
        connect(&m_changer, &PasswordChanger::Changed, this, [this] { Q_EMIT Left(); });
        connect(&m_changer, &PasswordChanger::OldIsWrong, this, [this] {
            Say(tr("The current password is not correct."));
            m_old->clear();
            m_old->setFocus();
        });
        connect(&m_changer, &PasswordChanger::Failed, this, [this](QString const& why) { Say(why.isEmpty() ? tr("The password could not be changed.") : why); });
    }

protected:
    void Accept() override
    {
        if (m_new->text() != m_again->text()) {
            Say(tr("The passwords you typed do not match. Please retype the new password in both boxes."));
            return;
        }
        if (m_new->text().isEmpty()) {
            Say(tr("Please type a password."));
            return;
        }
        if (m_account.isMe) {
            m_do->setEnabled(false);
            m_changer.Start(m_old->text(), m_new->text());
            return;
        }
        if (m_new->text().contains(QLatin1Char('\n')))
            return;
        // Through its input, as others can see the arguments of all programs
        auto program = RootDialog::Open(this, tr("User Accounts"), tr("change the password of %1").arg(m_account.name), { QStringLiteral("sh"), QStringLiteral("-c"), QStringLiteral("echo VITRE-STARTED; exec chpasswd") });
        if (!program)
            return;
        auto line = (m_account.login + QLatin1Char(':') + m_new->text() + QLatin1Char('\n')).toUtf8();
        program->write(line);
        line.fill('x');
        program->closeWriteChannel();
        if (!program->waitForFinished(15000) || program->exitCode() != 0) {
            auto const why = QString::fromLocal8Bit(program->readAllStandardError()).trimmed();
            Say(why.isEmpty() ? tr("The password could not be changed.") : why);
            return;
        }
        Q_EMIT Left();
    }

private:
    void Say(QString const& text)
    {
        m_error->setText(text);
        m_do->setEnabled(true);
    }

    Account m_account;
    QLineEdit* m_old { nullptr };
    QLineEdit* m_new;
    QLineEdit* m_again;
    QLabel* m_error;
    PasswordChanger m_changer;
};

// Both kinds, with what they mean
struct TypeChoice {
    QRadioButton* standard;
    QRadioButton* administrator;
};

class TypePage : public AccountPage {
protected:
    using AccountPage::AccountPage;
    TypeChoice AddTypes(int y)
    {
        TypeChoice choice { new QRadioButton(tr("Standard user"), this), new QRadioButton(tr("Administrator"), this) };
        choice.standard->setGeometry(s_left, y, 300, 17);
        AddText(tr("Standard account users can use most software and change system settings that do not affect other users or the security of the computer."), s_left + 17, y + 18, s_width - 17);
        choice.administrator->setGeometry(s_left, y + 54, 300, 17);
        AddText(tr("Administrators have complete access to the computer and can make any desired changes. They are asked for their password before making changes that affect other users."), s_left + 17, y + 72, s_width - 17);
        choice.administrator->setEnabled(!AdministratorGroup().isEmpty());
        return choice;
    }
};

class CreatePage final : public TypePage {
public:
    explicit CreatePage(QWidget* parent)
        : TypePage(parent)
    {
        AddTitle(tr("Name the account and choose an account type"), s_left, 21);
        AddText(tr("This name will appear on the login screen and on the Start menu."), s_left, 48, s_width);
        m_name = AddField(tr("New account name"), 65, false);
        m_login = AddText({}, s_left + 195, 68, s_width - 195, true);
        m_types = AddTypes(93);
        m_types.standard->setChecked(true);
        AddText(tr("The account can be used as soon as it has a password, which the next page asks for."), s_left + 17, 212, s_width - 17);
        AddButtons(250, tr("Create Account"));
        m_do->setEnabled(false);
        m_name->setFocus();
        connect(m_name, &QLineEdit::textChanged, this, [this] {
            auto const login = Login();
            m_login->setText(login.isEmpty() || login == m_name->text().trimmed() ? QString() : tr("Its short name is \"%1\".").arg(login));
            m_do->setEnabled(!login.isEmpty());
        });
    }

protected:
    void Accept() override
    {
        auto const login = Login();
        auto const name = m_name->text().trimmed();
        if (::getpwnam(login.toLatin1().constData())) {
            QMessageBox::warning(this, tr("User Accounts"), tr("There is already an account with the name \"%1\". Type a different name.").arg(login));
            return;
        }
        QStringList command { QStringLiteral("useradd"), QStringLiteral("-m"), QStringLiteral("-c"), name };
        if (m_types.administrator->isChecked())
            command << QStringLiteral("-G") << AdministratorGroup();
        command << login;
        if (!RunAsRoot(tr("create the account \"%1\"").arg(name), command))
            return;
        s_chosen = login;
        Q_EMIT Chosen(QStringLiteral("ChangePassword"));
    }

private:
    // As all systems allow, and nothing that a command could take for an option
    QString Login() const
    {
        auto const name = m_name->text().trimmed();
        if (name.contains(QLatin1Char(':')) || name.contains(QLatin1Char(',')))
            return {};
        QString login;
        for (auto const letter : name.normalized(QString::NormalizationForm_D).toLower()) {
            if ((letter >= QLatin1Char('a') && letter <= QLatin1Char('z')) || letter == QLatin1Char('_') || (!login.isEmpty() && (letter.isDigit() || letter == QLatin1Char('-')) && letter.unicode() < 128))
                login += letter;
            else if (letter == QLatin1Char(' ') && !login.isEmpty())
                login += QLatin1Char('_');
        }
        return login.left(30);
    }

    QLineEdit* m_name;
    QLabel* m_login;
    TypeChoice m_types;
};

class ChangeTypePage final : public TypePage {
public:
    explicit ChangeTypePage(QWidget* parent)
        : TypePage(parent)
        , m_account(Vitre::Chosen())
    {
        AddTitle(tr("Choose a new account type for %1").arg(m_account.name), s_left, 21);
        auto* tile = new AccountTile(m_account, AccountTile::Look::Plain, this);
        tile->move(s_left + 2, 58);
        m_types = AddTypes(142);
        (m_account.isAdministrator ? m_types.administrator : m_types.standard)->setChecked(true);
        AddButtons(270, tr("Change Account Type"));
        m_do->setEnabled(false);
        connect(m_types.administrator, &QRadioButton::toggled, this, [this](bool isOn) { m_do->setEnabled(isOn != m_account.isAdministrator); });
    }

protected:
    void Accept() override
    {
        if (RunAsRoot(tr("change what %1 may do").arg(m_account.name), { QStringLiteral("gpasswd"), m_types.administrator->isChecked() ? QStringLiteral("-a") : QStringLiteral("-d"), m_account.login, AdministratorGroup() }))
            Q_EMIT Left();
    }

private:
    Account m_account;
    TypeChoice m_types;
};

class NamePage final : public AccountPage {
public:
    explicit NamePage(QWidget* parent)
        : AccountPage(parent)
        , m_account(Vitre::Chosen())
    {
        AddTitle(m_account.isMe ? tr("Type a new account name for your account") : tr("Type a new account name for %1's account").arg(m_account.name), s_left, 21);
        auto* tile = new AccountTile(m_account, AccountTile::Look::Plain, this);
        tile->move(s_left + 2, 58);
        m_name = AddField(tr("New account name"), 137, false);
        AddText(tr("This name will appear on the login screen and on the Start menu. The short name \"%1\" and the folder of the account stay as they are.").arg(m_account.login), s_left, 161, s_width);
        AddButtons(210, tr("Change Name"));
        m_do->setEnabled(false);
        m_name->setFocus();
        connect(m_name, &QLineEdit::textChanged, this, [this](QString const& text) { m_do->setEnabled(!text.trimmed().isEmpty() && !text.contains(QLatin1Char(':')) && !text.contains(QLatin1Char(','))); });
    }

protected:
    void Accept() override
    {
        if (RunAsRoot(tr("change the name of %1").arg(m_account.name), { QStringLiteral("usermod"), QStringLiteral("-c"), m_name->text().trimmed(), m_account.login }))
            Q_EMIT Left();
    }

private:
    Account m_account;
    QLineEdit* m_name;
};

class DeletePage final : public AccountPage {
public:
    explicit DeletePage(QWidget* parent)
        : AccountPage(parent)
        , m_account(Vitre::Chosen())
    {
        AddTitle(tr("Do you want to keep %1's files?").arg(m_account.name), s_left, 21);
        auto const* user = ::getpwnam(m_account.login.toLocal8Bit().constData());
        auto const home = user ? QString::fromLocal8Bit(user->pw_dir) : QString();
        AddText(tr("The files of this account are in the folder \"%1\". You can keep that folder, or delete it together with the account. Deleted files can't be brought back.").arg(home), s_left, 50, s_width);
        AddButtons(100, tr("Keep Files"));
        auto* erase = new QPushButton(tr("Delete Files"), this);
        erase->setGeometry(m_do->x() - 8 - 100, m_do->y(), 100, 22);
        connect(erase, &QPushButton::clicked, this, [this, home] {
            if (QMessageBox::warning(this, tr("Confirm Deletion"), tr("Are you sure you want to delete %1's account and all files in \"%2\"?").arg(m_account.name, home), QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes)
                Delete(true);
        });
    }

protected:
    void Accept() override
    {
        if (QMessageBox::question(this, tr("Confirm Deletion"), tr("Are you sure you want to delete %1's account? The files are kept.").arg(m_account.name), QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes)
            Delete(false);
    }

private:
    void Delete(bool withFiles)
    {
        if (m_account.isMe || m_account.login == QLatin1String("root"))
            return;
        QStringList command { QStringLiteral("userdel") };
        if (withFiles)
            command << QStringLiteral("-r");
        if (!RunAsRoot(tr("delete the account of %1").arg(m_account.name), command << m_account.login))
            return;
        s_chosen.clear();
        Q_EMIT Chosen(QStringLiteral("ManageAccounts"));
    }

    Account m_account;
};

}

SettingsPage* MakeAccountPage(QString const& page, QWidget* parent)
{
    if (page == QLatin1String("UserAccounts"))
        return new HomePage(parent);
    if (page == QLatin1String("ManageAccounts"))
        return new ManagePage(parent);
    if (page == QLatin1String("CreateAccount"))
        return new CreatePage(parent);
    if (page == QLatin1String("ChangePassword"))
        return new PasswordPage(parent);
    if (page == QLatin1String("ChangePicture"))
        return new PicturePage(parent);
    if (page == QLatin1String("ChangeAccountName"))
        return new NamePage(parent);
    // These are only for others.
    if (Chosen().isMe)
        return page == QLatin1String("ChangeAccount") || page == QLatin1String("ChangeAccountType") || page == QLatin1String("DeleteAccount") ? new HomePage(parent) : nullptr;
    if (page == QLatin1String("ChangeAccount"))
        return new OtherPage(parent);
    if (page == QLatin1String("ChangeAccountType"))
        return new ChangeTypePage(parent);
    if (page == QLatin1String("DeleteAccount"))
        return new DeletePage(parent);
    return nullptr;
}

// Where passwords for other things are kept
bool OpenCredentials() { return RunFirst({ "kwalletmanager5", "kwalletmanager6", "kwalletmanager", "seahorse" }); }

bool AreAccountsMine() { return Chosen().isMe; }

}
