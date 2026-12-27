// SPDX-License-Identifier: BSD-2-Clause
// Logs on to a pretended greetd, never to a real one.
#include <LoginWindow.h>
#include <OrbWindow.h>
#include <LibVitreShell/StatusMessages.h>
#include <VistaWindow.h>
#include <WelcomeWindow.h>

#include <QComboBox>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QLocalServer>
#include <QMessageBox>
#include <QPushButton>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTest>
#include <QSignalSpy>
#include <QTimer>

using namespace Vitre;

// Knows one user, whose password is "secret". A user "careful" also needs a code.
class Greetd final : public QObject {
public:
    QLocalServer server;
    QList<QJsonObject> requests;
    QLocalSocket* socket { nullptr };
    QString user;
    int step { 0 };

    explicit Greetd(QString const& path)
    {
        server.listen(path);
        connect(&server, &QLocalServer::newConnection, this, [this] {
            socket = server.nextPendingConnection();
            connect(socket, &QLocalSocket::readyRead, this, [this] {
                while (socket->bytesAvailable() >= 4) {
                    quint32 size = 0;
                    socket->read(reinterpret_cast<char*>(&size), 4);
                    while (socket->bytesAvailable() < size && socket->waitForReadyRead(1000)) { }
                    Handle(QJsonDocument::fromJson(socket->read(size)).object());
                }
            });
        });
    }

    void Send(QJsonObject const& message)
    {
        auto const text = QJsonDocument(message).toJson(QJsonDocument::Compact);
        auto const size = quint32(text.size());
        // In pieces, as a real one may
        socket->write(reinterpret_cast<char const*>(&size), 4);
        socket->flush();
        socket->write(text.left(5));
        socket->flush();
        socket->write(text.mid(5));
        socket->flush();
    }
    void Ask(char const* kind, char const* text) { Send({ { "type", "auth_message" }, { "auth_message_type", kind }, { "auth_message", text } }); }

    void Handle(QJsonObject const& request)
    {
        requests << request;
        auto const type = request["type"].toString();
        if (type == "create_session") {
            user = request["username"].toString();
            step = 0;
            Ask("info", "Welcome");
        } else if (type == "post_auth_message_response") {
            if (step == 0) {
                step = 1;
                Ask("secret", "Password:");
            } else if (step == 1 && request["response"] != "secret") {
                Send({ { "type", "error" }, { "error_type", "auth_error" }, { "description", "pam_authenticate: AUTH_ERR" } });
            } else if (step == 1 && user == "careful") {
                step = 2;
                Ask("visible", "Code:");
            } else if (step == 2 && request["response"] != "42") {
                Send({ { "type", "error" }, { "error_type", "auth_error" }, { "description", "" } });
            } else {
                Send({ { "type", "success" } });
            }
        } else {
            Send({ { "type", "success" } });
        }
    }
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
    void logsOn()
    {
        Greetd greetd(m_directory.filePath("a"));
        GreetdClient client(greetd.server.fullServerName());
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
        QCOMPARE(greetd.requests.first()["username"], "someone");
        QCOMPARE(greetd.requests.last()["type"], "start_session");
        QCOMPARE(greetd.requests.last()["cmd"].toArray(), (QJsonArray { "other", "--flag" }));
        QVERIFY(greetd.requests.last()["env"].toArray().contains("XDG_SESSION_TYPE=wayland"));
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

        Greetd greetd(m_directory.filePath("v"));
        GreetdClient client(greetd.server.fullServerName());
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
        Greetd greetd(m_directory.filePath("w"));
        GreetdClient client(greetd.server.fullServerName());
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
        QCOMPARE(greetd.requests.last()["type"], "start_session");
        QCOMPARE(greetd.user, "someone");
        // They are chosen already the next time.
        WelcomeWindow again(client, m_sessions, { "somebody", "someone" }, state);
        again.resize(800, 600);
        again.show();
        QVERIFY(again.findChild<QLineEdit*>()->isVisible());
    }

    // Without its pictures, but everything works.
    void showsPeopleAsInVista()
    {
        Greetd greetd(m_directory.filePath("v"));
        GreetdClient client(greetd.server.fullServerName());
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
        QCOMPARE(greetd.requests.last()["type"], "start_session");
        QCOMPARE(greetd.user, "someone");
        QFile file(state);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QVERIFY(!file.readAll().contains("secret"));
    }

    // Who is alone is asked for the password at once, and without anybody, for a name.
    void asksForNamesAsInVista()
    {
        Greetd greetd(m_directory.filePath("n"));
        GreetdClient client(greetd.server.fullServerName());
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
        QTRY_VERIFY(!greetd.requests.isEmpty() && greetd.requests.last()["type"] == "start_session");
        QCOMPARE(greetd.user, "someone");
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
        Greetd greetd(m_directory.filePath("b"));
        GreetdClient client(greetd.server.fullServerName());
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
        QCOMPARE(greetd.requests.last()["type"], "cancel_session");
        // The next try starts from the beginning.
        Password(window)->setText("secret");
        Press(window, "OK");
        QTRY_COMPARE(window.result(), int(QDialog::Accepted));
        QCOMPARE(messages, 1);
    }

    void asksForMore()
    {
        Greetd greetd(m_directory.filePath("c"));
        GreetdClient client(greetd.server.fullServerName());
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
        QCOMPARE(greetd.requests.last()["type"], "start_session");
    }

    void importsAsTheUser()
    {
        Greetd greetd(m_directory.filePath("d"));
        GreetdClient client(greetd.server.fullServerName());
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
        QVERIFY(greetd.requests.isEmpty() && !client.IsBusy());
        Password(window)->setText("secret");
        import->click();
        QTRY_COMPARE(window.result(), int(QDialog::Accepted));
        QCOMPARE(greetd.requests.last()["cmd"].toArray(), (QJsonArray { "/bin/login", "--import" }));
    }

    void worksWithoutTheService()
    {
        GreetdClient client(QStringLiteral(""));
        QVERIFY(!client.IsUsable());
        QString why;
        connect(&client, &GreetdClient::Failed, this, [&](QString const& text) { why = text; });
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
