// SPDX-License-Identifier: BSD-2-Clause
// Logs on to a pretended LogonManager, never to a real one (see TestLogonManager).
#include <LoginWindow.h>
#include <OrbWindow.h>
#include <LibVitreShell/BootSettings.h>
#include <LibVitreShell/StatusMessages.h>
#include <VistaWindow.h>
#include <WelcomeWindow.h>

#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTest>
#include <QSignalSpy>
#include <QSocketNotifier>
#include <QTimer>

#include <memory>
#include <sys/socket.h>
#include <unistd.h>

using namespace Vitre;

// Knows one user, whose password is "secret". A user "careful" also needs a code.
class Manager final : public QObject {
public:
    QString path;
    QList<QStringList> requests;
    QString user;
    int step { 0 };

    explicit Manager(QString const& where)
        : path(where)
        , m_listener(Logon::Listen(where.toStdString(), 0600))
        , m_waiting(m_listener, QSocketNotifier::Read)
    {
        connect(&m_waiting, &QSocketNotifier::activated, this, [this] {
            m_client = ::accept(m_listener, nullptr, nullptr);
            m_said = std::make_unique<QSocketNotifier>(m_client, QSocketNotifier::Read);
            connect(m_said.get(), &QSocketNotifier::activated, this, [this] {
                auto const message = Logon::Receive(m_client);
                if (!message) {
                    m_said->setEnabled(false);
                    return;
                }
                QStringList request;
                for (auto const& text : *message)
                    request << QString::fromStdString(text);
                Handle(request);
            });
        });
    }
    ~Manager() override
    {
        ::close(m_client);
        ::close(m_listener);
    }

    void Send(Logon::Message const& message) { Logon::Send(m_client, message); }
    QStringList blank; // who has no password
    void Handle(QStringList const& request)
    {
        if (request.first() == "blank") {
            Send({ "blank", request.value(1).toStdString(), blank.contains(request.value(1)) ? "yes" : "no" });
            return;
        }
        requests << request;
        auto const& type = request.first();
        if (type == "automatic" || (type == "login" && blank.contains(request.value(1)))) {
            user = request.value(1);
            Send({ "ready" });
        } else if (type == "login") {
            user = request.value(1);
            step = 1;
            Send({ "tell", "Welcome" });
            Send({ "ask", "secret", "Password:" });
        } else if (type == "answer") {
            if (step == 1 && request.value(1) != "secret") {
                Send({ "refused" });
            } else if (step == 1 && user == "careful") {
                step = 2;
                Send({ "ask", "visible", "Code:" });
            } else if (step == 2 && request.value(1) != "42") {
                Send({ "refused" });
            } else {
                Send({ "ready" });
            }
        } else {
            Send({ type == "cancel" ? "cancelled" : "started" });
        }
    }

private:
    int m_listener;
    int m_client { -1 };
    QSocketNotifier m_waiting;
    std::unique_ptr<QSocketNotifier> m_said;
};

class TestLogin final : public QObject {
    Q_OBJECT

    QTemporaryDir m_directory;
    QList<Session> const m_sessions { { "Vitre32.desktop", "Vitre32", { "/bin/vitre32" }, { "Vitre32" } }, { "other.desktop", "Other", { "other", "--flag" }, {} } };

    static QLineEdit* Password(LoginWindow& window)
    {
        for (auto* edit : window.findChildren<QLineEdit*>()) {
            if (edit->echoMode() == QLineEdit::Password)
                return edit;
        }
        return nullptr;
    }
    static void Press(QWidget& window, char const* text)
    {
        for (auto* button : window.findChildren<QPushButton*>()) {
            if (button->text().remove('&') == QLatin1String(text))
                button->click();
        }
    }

private Q_SLOTS:
    // What the page Boot Screen of the Control Panel asks root for
    void changesTheBootScreen()
    {
        auto const command = [](BootSettings const& now, bool isOn, bool isQuiet) { return now.CommandFor(isOn, isQuiet).mid(1).join(QLatin1Char(' ')); };
        BootSettings now { true, true, false, true, false };
        QCOMPARE(command(now, false, false), QString());
        QCOMPARE(command(now, true, false), QStringLiteral("boot-screen on"));
        QCOMPARE(command(now, true, true), QStringLiteral("boot-screen on hide"));
        QCOMPARE(command(now, false, true), QStringLiteral("kernel-messages hide"));
        now.isOn = now.isQuiet = true;
        QCOMPARE(command(now, true, false), QStringLiteral("kernel-messages show"));
        QCOMPARE(command(now, false, true), QStringLiteral("boot-screen off hide"));
        // Its version can be another one than that of the login screen.
        auto const choose = [&](char const* version) { return now.CommandFor(true, true, QString::fromLatin1(version)).mid(1).join(QLatin1Char(' ')); };
        QCOMPARE(choose(""), QString());
        QCOMPARE(choose("XP"), QStringLiteral("boot-screen on leave XP"));
        now.version = QStringLiteral("XP");
        QCOMPARE(choose("XP"), QString());
        QCOMPARE(choose(""), QStringLiteral("boot-screen on leave login"));
        QCOMPARE(now.CommandFor(true, false, QStringLiteral("2000")).mid(1).join(QLatin1Char(' ')), QStringLiteral("boot-screen on show 2000"));
        QCOMPARE(now.CommandFor(false, true, QStringLiteral("2000")).mid(1).join(QLatin1Char(' ')), QStringLiteral("boot-screen off hide"));
        QVERIFY(now.Problem().isEmpty());
        now.canHide = false;
        QCOMPARE(command(now, false, false), QStringLiteral("boot-screen off"));
        QVERIFY(now.Problem().contains(QLatin1String("quiet")));
        // Newer files are worth a renewal, also if nothing else changes.
        now.isOutdated = true;
        QVERIFY(now.CanRenew());
        QCOMPARE(command(now, true, true), QStringLiteral("boot-screen on"));
        now.isOn = false;
        QCOMPARE(command(now, false, true), QString());
    }

    void logsOn()
    {
        Manager manager(m_directory.filePath("a"));
        LogonClient client(manager.path);
        QVERIFY(client.IsUsable());
        auto const state = m_directory.filePath("Login.ini");
        {
            LoginWindow window(client, m_sessions, { "someone" }, state);
            window.show();
            QVERIFY(!window.close()); // there is nothing else
            QVERIFY(window.isVisible());
            Password(window)->setText("secret");
            window.findChild<QComboBox*>()->setCurrentIndex(1);
            Press(window, "OK");
            QTRY_COMPARE(window.result(), int(QDialog::Accepted));
        }
        QCOMPARE(manager.requests.first(), (QStringList { "login", "someone" }));
        QCOMPARE(manager.requests.last().first(), "start");
        QCOMPARE(manager.requests.last().mid(1, 3), (QStringList { "2", "other", "--flag" }));
        QVERIFY(manager.requests.last().contains("XDG_SESSION_TYPE=wayland"));
        // It knows who was here, but not the password.
        LoginWindow again(client, m_sessions, { "a", "b" }, state);
        QCOMPARE(again.findChild<QComboBox*>()->currentIndex(), 1);
        QFile file(state);
        QVERIFY(file.open(QIODevice::ReadOnly));
        auto const text = file.readAll();
        QVERIFY(text.contains("someone") && !text.contains("secret"));
    }

    // "Verbose vs normal status messages"
    void namesEachStep()
    {
        QFile policies(qEnvironmentVariable("VITRE_TEST_POLICIES"));
        QVERIFY(!policies.fileName().isEmpty() && policies.open(QIODevice::WriteOnly));
        policies.write("[Policies]\nVerboseStatus=Enabled\n");
        policies.close();
        auto const clean = qScopeGuard([&] { policies.remove(); });
        QTRY_VERIFY(StatusMessages::AreVerbose());

        Manager manager(m_directory.filePath("v"));
        LogonClient client(manager.path);
        LoginWindow window(client, m_sessions, { "someone" }, m_directory.filePath("Verbose.ini"));
        window.show();
        Password(window)->setText("secret");
        Press(window, "OK");
        QStringList seen;
        QTRY_VERIFY_WITH_TIMEOUT(([&] {
            for (auto* label : window.findChildren<QLabel*>()) {
                if (label->text().endsWith("settings...") && label->isVisible() && !seen.contains(label->text()))
                    seen << label->text();
            }
            return window.result() == int(QDialog::Accepted);
        }()), 10000);
        QCOMPARE(seen, StatusMessages::LoggingOn());
    }

    void welcomesPeople()
    {
        Manager manager(m_directory.filePath("w"));
        LogonClient client(manager.path);
        auto const state = m_directory.filePath("Welcome.ini");
        WelcomeWindow window(client, m_sessions, { "somebody", "someone", "third" }, state);
        window.resize(800, 600);
        window.show();
        QVERIFY(!window.close());
        auto* password = window.findChild<QLineEdit*>();
        QVERIFY(!password->isVisible()); // until somebody is chosen
        QTest::keyClick(&window, Qt::Key_Down);
        QVERIFY(password->isVisible());
        QTest::keyClick(password, Qt::Key_Down);
        // A wrong one can be corrected.
        QTest::keyClicks(password, "wrong");
        QTest::keyClick(password, Qt::Key_Return);
        QTRY_VERIFY(password->isEnabled() && password->text().isEmpty());
        QSignalSpy done(&window, &WelcomeWindow::LoggedOn);
        QTRY_VERIFY(!client.IsBusy());
        QTest::keyClicks(password, "secret");
        QTest::keyClick(password, Qt::Key_Return);
        QTRY_COMPARE(done.size(), 1);
        QCOMPARE(manager.requests.last().first(), "start");
        QCOMPARE(manager.user, "someone");
        // They are chosen already the next time.
        WelcomeWindow again(client, m_sessions, { "somebody", "someone" }, state);
        again.resize(800, 600);
        again.show();
        QVERIFY(again.findChild<QLineEdit*>()->isVisible());
    }

    // Without its pictures, but everything works.
    void showsPeopleAsInVista()
    {
        Manager manager(m_directory.filePath("v"));
        LogonClient client(manager.path);
        auto const state = m_directory.filePath("Vista.ini");
        VistaWindow window(client, m_sessions, { "somebody", "someone", "third" }, state, {});
        window.resize(800, 600);
        window.show();
        QVERIFY(!window.close());
        auto const field = [&]() -> QLineEdit* {
            for (auto* edit : window.findChildren<QLineEdit*>()) {
                if (edit->isVisible())
                    return edit;
            }
            return nullptr;
        };
        auto const press = [&](char const* text) {
            for (auto* button : window.findChildren<QAbstractButton*>()) {
                if (button->isVisible() && button->text().remove('&') == QLatin1String(text)) {
                    button->click();
                    return true;
                }
            }
            return false;
        };
        QVERIFY(!field()); // until somebody is chosen
        QVERIFY(press("someone"));
        QVERIFY(field() && !window.grab().isNull());
        // Escape goes back to all of them.
        QTest::keyClick(field(), Qt::Key_Escape);
        QVERIFY(!field());
        QVERIFY(press("someone"));
        QTest::keyClicks(field(), "wrong");
        QTest::keyClick(field(), Qt::Key_Return);
        QVERIFY(!field()); // while it is checked
        bool isClosed = false;
        QTRY_VERIFY(isClosed || (isClosed = press("OK")));
        QTRY_VERIFY(!client.IsBusy());
        QVERIFY(field() && field()->text().isEmpty());
        QSignalSpy done(&window, &VistaWindow::LoggedOn);
        QTest::keyClicks(field(), "secret");
        QTest::keyClick(field(), Qt::Key_Return);
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 6000);
        QCOMPARE(manager.requests.last().first(), "start");
        QCOMPARE(manager.user, "someone");
        QFile file(state);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QVERIFY(!file.readAll().contains("secret"));
    }

    // Who is alone is asked for the password at once, and without anybody, for a name.
    void asksForNamesAsInVista()
    {
        Manager manager(m_directory.filePath("n"));
        LogonClient client(manager.path);
        auto const count = [](QWidget& window) {
            auto const all = window.findChildren<QLineEdit*>();
            return std::count_if(all.begin(), all.end(), [](auto const* edit) { return edit->isVisible(); });
        };
        VistaWindow alone(client, m_sessions, { "someone" }, m_directory.filePath("n1.ini"), {});
        alone.show();
        QCOMPARE(count(alone), 1);
        VistaWindow nobody(client, m_sessions, {}, m_directory.filePath("n2.ini"), {});
        nobody.show();
        QCOMPARE(count(nobody), 2);
        auto const fields = nobody.findChildren<QLineEdit*>();
        QTest::keyClicks(fields[0], "someone");
        QTest::keyClick(fields[0], Qt::Key_Return); // goes on to the password
        QTest::keyClicks(fields[1], "secret");
        QTest::keyClick(fields[1], Qt::Key_Return);
        QTRY_VERIFY(!manager.requests.isEmpty() && manager.requests.last().first() == "start");
        QCOMPARE(manager.user, "someone");
    }

    // As in Windows, one click is enough for whoever has no password.
    void needsNoPasswordForSome()
    {
        Manager manager(m_directory.filePath("blank"));
        manager.blank << "someone";
        LogonClient client(manager.path);
        VistaWindow window(client, m_sessions, { "someone" }, m_directory.filePath("bl1.ini"), {});
        window.show();
        auto const hasField = [&] { return std::ranges::any_of(window.findChildren<QLineEdit*>(), [](auto const* edit) { return edit->isVisible(); }); };
        QVERIFY(hasField());
        QTRY_VERIFY(!hasField()); // once that is known
        QSignalSpy done(&window, &VistaWindow::LoggedOn);
        for (auto* button : window.findChildren<QAbstractButton*>()) {
            if (button->isVisible() && button->text() == "someone")
                button->click();
        }
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 6000);
        QCOMPARE(manager.user, "someone");

        WelcomeWindow welcome(client, m_sessions, { "someone", "third" }, m_directory.filePath("bl2.ini"));
        welcome.resize(800, 600);
        welcome.show();
        QTest::keyClick(&welcome, Qt::Key_Down);
        QVERIFY(!welcome.findChild<QLineEdit*>()->isVisible());
        QTest::keyClick(&welcome, Qt::Key_Down);
        QVERIFY(welcome.findChild<QLineEdit*>()->isVisible());
        QTest::keyClick(&welcome, Qt::Key_Up);
        manager.requests.clear();
        QSignalSpy greeted(&welcome, &WelcomeWindow::LoggedOn);
        QTest::keyClick(&welcome, Qt::Key_Return);
        QTRY_COMPARE(greeted.size(), 1);
        QCOMPARE(manager.requests.first(), (QStringList { "login", "someone" }));
    }

    // As the computer has just started, in each of the three windows
    void logsOnAutomatically()
    {
        qputenv("VITRE_AUTO_LOGON", "someone");
        auto const clean = qScopeGuard([] { qunsetenv("VITRE_AUTO_LOGON"); });
        for (int kind = 0; kind < 3; ++kind) {
            Manager manager(m_directory.filePath(QStringLiteral("auto%1").arg(kind)));
            LogonClient client(manager.path);
            auto const state = m_directory.filePath(QStringLiteral("auto%1.ini").arg(kind));
            QStringList const users { "somebody", "someone" };
            std::unique_ptr<QWidget> window;
            if (kind == 0)
                window = std::make_unique<LoginWindow>(client, m_sessions, users, state);
            else if (kind == 1)
                window = std::make_unique<WelcomeWindow>(client, m_sessions, users, state);
            else
                window = std::make_unique<VistaWindow>(client, m_sessions, users, state, QStringList {});
            window->resize(800, 600);
            window->show();
            QTRY_VERIFY_WITH_TIMEOUT(manager.requests.size() == 2, 3000);
            QCOMPARE(manager.requests.first(), QStringList { "automatic" });
            QCOMPARE(manager.requests.last().mid(0, 3), (QStringList { "start", "1", "/bin/vitre32" }));
            QTRY_VERIFY(QFile::exists(state));
            QFile file(state);
            QVERIFY(file.open(QIODevice::ReadOnly) && file.readAll().contains("User=someone"));
            QVERIFY(client.Automatic().isEmpty()); // only once
        }
    }

    void asksAboutSecurity()
    {
        LogonView view;
        view.resize(800, 600);
        view.show();
        QList<LogonView::Choice> chosen;
        connect(&view, &LogonView::Chosen, this, [&](LogonView::Choice choice) { chosen << choice; });
        view.ShowSecurity(true);
        QTest::keyClick(&view, Qt::Key_T);
        QTest::keyClick(&view, Qt::Key_K);
        QCOMPARE(chosen, (QList { LogonView::Choice::TaskManager, LogonView::Choice::Lock }));
        QSignalSpy canceled(&view, &LogonView::Canceled);
        QTest::keyClick(&view, Qt::Key_Escape);
        QCOMPARE(canceled.size(), 1);
        view.ShowChange({ "someone", {}, {} });
        QSignalSpy entered(&view, &LogonView::PasswordsEntered);
        QList<QLineEdit*> fields;
        for (auto* edit : view.findChildren<QLineEdit*>()) {
            if (edit->isVisible())
                fields << edit;
        }
        QCOMPARE(fields.size(), 4);
        QVERIFY(fields[0]->isReadOnly());
        for (int i = 1; i < 4; ++i) {
            QTest::keyClicks(fields[i], i == 1 ? "old" : "new");
            QTest::keyClick(fields[i], Qt::Key_Return);
        }
        QCOMPARE(entered.size(), 1);
        QCOMPARE(entered.first(), (QVariantList { "old", "new", "new" }));
    }

    void refusesWrongPasswords()
    {
        Manager manager(m_directory.filePath("b"));
        LogonClient client(manager.path);
        LoginWindow window(client, m_sessions, { "someone" }, m_directory.filePath("none.ini"));
        window.show();
        int messages = 0;
        QTimer closer;
        connect(&closer, &QTimer::timeout, this, [&] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                ++messages;
                box->close();
            }
        });
        closer.start(20);
        Password(window)->setText("guess");
        Press(window, "OK");
        QTRY_COMPARE(messages, 1);
        QTRY_VERIFY(Password(window)->isEnabled());
        QVERIFY(Password(window)->text().isEmpty());
        QTRY_VERIFY(!client.IsBusy());
        QCOMPARE(manager.requests.last().first(), "answer");
        // The next try starts from the beginning.
        Password(window)->setText("secret");
        Press(window, "OK");
        QTRY_COMPARE(window.result(), int(QDialog::Accepted));
        QCOMPARE(messages, 1);
    }

    void asksForMore()
    {
        Manager manager(m_directory.filePath("c"));
        LogonClient client(manager.path);
        LoginWindow window(client, m_sessions, { "careful" }, m_directory.filePath("none2.ini"));
        window.show();
        QTimer answers;
        connect(&answers, &QTimer::timeout, this, [&] {
            if (auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                dialog->findChild<QLineEdit*>()->setText("42");
                dialog->accept();
            }
        });
        answers.start(20);
        Password(window)->setText("secret");
        Press(window, "OK");
        QTRY_COMPARE(window.result(), int(QDialog::Accepted));
        QCOMPARE(manager.requests.last().first(), "start");
    }

    void importsAsTheUser()
    {
        Manager manager(m_directory.filePath("d"));
        LogonClient client(manager.path);
        LoginWindow window(client, m_sessions, { "someone" }, m_directory.filePath("none3.ini"), { "/bin/login", "--import" });
        window.show();
        QPushButton* import = nullptr;
        for (auto* button : window.findChildren<QPushButton*>()) {
            if (button->text().contains("ISO"))
                import = button;
        }
        QVERIFY(import && !import->isVisible());
        Press(window, "Options >>");
        QVERIFY(import->isVisible());
        // It needs to know who.
        import->click();
        QVERIFY(manager.requests.isEmpty() && !client.IsBusy());
        Password(window)->setText("secret");
        import->click();
        QTRY_COMPARE(window.result(), int(QDialog::Accepted));
        QCOMPARE(manager.requests.last().mid(1, 3), (QStringList { "2", "/bin/login", "--import" }));
    }

    void worksWithoutTheService()
    {
        LogonClient client(QStringLiteral(""));
        QVERIFY(!client.IsUsable());
        QString why;
        connect(&client, &LogonClient::Failed, this, [&](QString const& text) { why = text; });
        client.LogIn("a", "b", { "c" }, {});
        QVERIFY(!why.isEmpty());
    }

    void findsSessions()
    {
        QDir().mkpath(m_directory.filePath("data/wayland-sessions"));
        for (auto const& [name, text] : { std::pair { "aaa.desktop", "Name=Aaa\nExec=aaa \"two words\"\nDesktopNames=A;B\n" }, { "Vitre32.desktop", "Name=Vitre32\nExec=/x/SessionManager\n" }, { "gone.desktop", "Name=Gone\nExec=x\nHidden=true\n" } }) {
            QFile file(m_directory.filePath(QStringLiteral("data/wayland-sessions/") + name));
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(QByteArray("[Desktop Entry]\nType=Application\n") + text);
        }
        qputenv("XDG_DATA_DIRS", m_directory.filePath("data").toUtf8());
        auto const cleanup = qScopeGuard([] { qunsetenv("XDG_DATA_DIRS"); });
        auto const sessions = LoadSessions();
        QCOMPARE(sessions.size(), 2);
        QCOMPARE(sessions[0].id, "Vitre32.desktop");
        QCOMPARE(sessions[1].command, (QStringList { "aaa", "two words" }));
        QVERIFY(sessions[1].Environment().contains("XDG_CURRENT_DESKTOP=A:B"));
    }
};

QTEST_MAIN(TestLogin)
#include "TestLogin.moc"
