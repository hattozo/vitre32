// SPDX-License-Identifier: BSD-2-Clause
// The wizard for the login screen, with a sudo that only pretends.
#include <SetupWizard.h>
#include <LibVitreImport/Importer.h>

#include <QCheckBox>
#include <QAbstractButton>
#include <QFile>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QRadioButton>
#include <QTemporaryDir>
#include <QTest>

using namespace Vitre;

class TestSetup final : public QObject {
    Q_OBJECT

    QTemporaryDir m_directory;

    static void Write(QString const& path, QByteArray const& text)
    {
        QDir().mkpath(QFileInfo(path).path());
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(text);
    }
    static QString Said(QWizard& wizard)
    {
        QString text;
        for (auto const* label : wizard.currentPage()->findChildren<QLabel*>())
            text += label->text() + QLatin1Char('\n');
        return text;
    }

private Q_SLOTS:
    void initTestCase()
    {
        qputenv("HOME", m_directory.path().toUtf8());
        qputenv("XDG_DATA_HOME", m_directory.filePath("data").toUtf8());
        qputenv("VITRE_TEST_LOGIN_IMPORTS", m_directory.filePath("shared").toUtf8());
        Write(m_directory.filePath("shared/2000/Manifest.ini"), "[Import]\nEdition=2000\nFormat=1\n");
        qputenv("XDG_CONFIG_HOME", m_directory.filePath("config").toUtf8());
        auto const sudo = m_directory.filePath("bin/sudo");
        Write(sudo, "#!/bin/sh\nread -r password\necho \"$@\" > \"$HOME/arguments\"\n"
                    "[ \"$password\" = full ] && { echo 'ImportWindows: the disk is full' >&2; exit 1; }\n"
                    "[ \"$password\" = secret ] || { echo 'sudo: no password was provided' >&2; exit 1; }\n");
        QFile::setPermissions(sudo, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        qputenv("PATH", m_directory.filePath("bin").toUtf8() + ":" + qgetenv("PATH"));
    }

    void needsAnIso()
    {
        SetupWizard wizard(SetupWizard::Purpose::LoginScreen);
        wizard.show();
        wizard.next();
        QCOMPARE(wizard.currentId(), int(SetupWizard::Artwork));
        // Without one there would be nothing to do.
        for (auto const* choice : wizard.currentPage()->findChildren<QRadioButton*>())
            QCOMPARE(choice->isVisible(), choice->isChecked());
        QVERIFY(!wizard.button(QWizard::NextButton)->isEnabled());
    }

    // Only Windows 2000 can do without its ISO.
    void onlyTheOldestNeedsNoIso()
    {
        for (QString const edition : { "2000", "XP", "Vista" }) {
            QDir(m_directory.filePath("data/Vitre32/Windows/" + edition)).removeRecursively();
            SetupWizard wizard;
            wizard.show();
            wizard.next();
            QCOMPARE(wizard.currentId(), int(SetupWizard::Version));
            for (auto* choice : wizard.currentPage()->findChildren<QRadioButton*>()) {
                QVERIFY(choice->isEnabled());
                if (choice->property("edition").toString() == edition)
                    choice->setChecked(true);
            }
            wizard.next();
            QCOMPARE(wizard.currentId(), int(SetupWizard::Artwork));
            QRadioButton* without = nullptr;
            for (auto* choice : wizard.currentPage()->findChildren<QRadioButton*>()) {
                if (choice->text().contains(QLatin1String("without")))
                    without = choice;
            }
            QVERIFY(without);
            QCOMPARE(without->isVisible(), edition == QLatin1String("2000"));
            if (without->isVisible())
                without->click();
            QCOMPARE(wizard.button(QWizard::NextButton)->isEnabled(), edition == QLatin1String("2000"));
        }
    }

    // Each version begins with its own colors.
    void offersTheUsualColors()
    {
        for (auto const& [edition, scheme] : { std::pair { "XP", "Windows XP style - Default (blue)" }, std::pair { "Vista", "Windows Aero" } }) {
            QString const import = m_directory.filePath(QStringLiteral("data/Vitre32/Windows/") + QLatin1String(edition));
            Write(import + "/Manifest.ini", QByteArray("[Import]\nEdition=") + edition + "\n");
            Write(import + "/Schemes/" + scheme + ".ini", QByteArray("[Scheme]\nEdition=") + edition + "\n");
            SetupWizard wizard;
            wizard.Edition = edition;
            wizard.setStartId(SetupWizard::Preferences);
            wizard.show();
            auto const* page = qobject_cast<PreferencesPage*>(wizard.currentPage());
            QVERIFY(page);
            QCOMPARE(page->Scheme(), QLatin1String(scheme));
            QDir(import).removeRecursively();
        }
    }

    void sharesWhatIsThere()
    {
        Write(m_directory.filePath("data/Vitre32/Windows/2000/Manifest.ini"), "[Import]\nEdition=2000\n");
        SetupWizard wizard(SetupWizard::Purpose::LoginScreen);
        wizard.show();
        wizard.next();
        wizard.next();
        QCOMPARE(wizard.currentId(), int(SetupWizard::Sharing));
        auto* next = wizard.button(QWizard::NextButton);
        QVERIFY(!next->isEnabled());
        auto* password = wizard.currentPage()->findChild<QLineEdit*>();
        for (auto const& [text, answer] : { std::pair { "guess", "password is wrong" }, { "full", "the disk is full" } }) {
            password->setText(text);
            next->click();
            QTRY_VERIFY(Said(wizard).contains(answer));
            QCOMPARE(wizard.currentId(), int(SetupWizard::Sharing));
            QVERIFY(password->text().isEmpty() && password->isEnabled());
        }
        password->setText("secret");
        next->click();
        QTRY_COMPARE(wizard.currentId(), int(SetupWizard::Finished));
        QFile file(m_directory.filePath("arguments"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        auto const arguments = file.readAll();
        QVERIFY(arguments.contains("ImportWindows --share " + m_directory.filePath("data/Vitre32/Windows/2000").toUtf8()));
        QVERIFY(!arguments.contains("secret"));
        wizard.button(QWizard::FinishButton)->click();
        QVERIFY(!wizard.isVisible());
        // The user's own desktop is as it was.
        QVERIFY(!QFile::exists(m_directory.filePath("config/Vitre32/Settings.ini")));
    }

    void offersTheLoginScreen_data()
    {
        QTest::addColumn<QByteArray>("status");
        QTest::addColumn<QByteArray>("wanted");
        QTest::newRow("on") << QByteArray("off") << QByteArray("enable ");
        QTest::newRow("back") << QByteArray("on") << QByteArray("disable");
    }
    void offersTheLoginScreen()
    {
        if (!QFileInfo(QStringLiteral("/run/systemd/system")).isDir())
            QSKIP("only with systemd");
        QFETCH(QByteArray, status);
        QFETCH(QByteArray, wanted);
        auto const helper = m_directory.filePath("bin/SetUpLogin");
        Write(helper, "#!/bin/sh\necho " + status + "\n"); // for the boot screen, too
        QFile::setPermissions(helper, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        qputenv("VITRE_TEST_LOGIN_HELPER", helper.toUtf8());
        auto const shared = m_directory.filePath("shared.ini");
        Write(shared, "[Shell]\nEdition=2000\n");
        qputenv("VITRE_TEST_LOGIN_SETTINGS", shared.toUtf8());
        QFile::remove(m_directory.filePath("arguments"));
        Write(m_directory.filePath("data/Vitre32/Windows/2000/Manifest.ini"), "[Import]\nEdition=2000\n");
        for (bool const change : { false, true }) {
            SetupWizard wizard;
            wizard.show();
            for (int i = 0; i < 10 && wizard.currentId() != int(SetupWizard::Login); ++i)
                wizard.next();
            QCOMPARE(wizard.currentId(), int(SetupWizard::Login));
            // What is there now is chosen, so that nothing changes by accident.
            auto choices = wizard.currentPage()->findChildren<QRadioButton*>();
            choices.removeIf([&](auto const* choice) { return !choice->isVisibleTo(&wizard); });
            QCOMPARE(choices.first()->isChecked(), status == "on");
            if (!change) {
                wizard.next();
                QCOMPARE(wizard.currentId(), int(SetupWizard::Finished));
                QVERIFY(!QFile::exists(m_directory.filePath("arguments")));
                continue;
            }
            choices.at(status == "on" ? 1 : 0)->click();
            wizard.next();
            QCOMPARE(wizard.currentId(), int(SetupWizard::Sharing));
            wizard.currentPage()->findChild<QLineEdit*>()->setText("secret");
            wizard.button(QWizard::NextButton)->click();
            QTRY_COMPARE(wizard.currentId(), int(SetupWizard::Finished));
            QFile file(m_directory.filePath("arguments"));
            QVERIFY(file.open(QIODevice::ReadOnly));
            auto const arguments = file.readAll();
            QVERIFY(arguments.contains(helper.toUtf8() + ' ' + wanted));
            QCOMPARE(arguments.contains("boot-screen on"), status == "off");
            // The artwork goes along.
            QCOMPARE(arguments.contains("data/Vitre32/Windows/2000"), status == "off");
        }
        qunsetenv("VITRE_TEST_LOGIN_HELPER");
    }

    // The boot screen is a choice of its own, and nobody has to have it.
    void offersTheBootScreen()
    {
        if (!QFileInfo(QStringLiteral("/run/systemd/system")).isDir())
            QSKIP("only with systemd");
        auto const helper = m_directory.filePath("bin/SetUpLogin");
        auto const begin = [&](QByteArray const& login, QByteArray const& boot, QByteArray const& messages = "unknown") {
            Write(helper, "#!/bin/sh\ncase $1 in boot-screen) echo " + boot + " ;; kernel-messages) echo " + messages + " ;; *) echo " + login + " ;; esac\n");
            QFile::setPermissions(helper, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
            QFile::remove(m_directory.filePath("arguments"));
        };
        auto const change = [&](SetupWizard& wizard, bool isOn, bool isQuiet = false) {
            wizard.show();
            for (int i = 0; i < 10 && wizard.currentId() != int(SetupWizard::Login); ++i)
                wizard.next();
            if (auto const choices = wizard.currentPage()->findChildren<QRadioButton*>(); !choices.isEmpty())
                choices.at(1)->click(); // our login screen
            auto const boxes = wizard.currentPage()->findChildren<QCheckBox*>();
            auto* box = boxes.at(0);
            bool const was = box->isChecked();
            box->setChecked(isOn);
            if (boxes.at(1)->isVisible())
                boxes.at(1)->setChecked(isQuiet);
            wizard.next();
            wizard.currentPage()->findChild<QLineEdit*>()->setText("secret");
            wizard.button(QWizard::NextButton)->click();
            for (int i = 0; i < 100 && wizard.currentId() != int(SetupWizard::Finished); ++i)
                QTest::qWait(20);
            QFile file(m_directory.filePath("arguments"));
            return QPair { was, file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray() };
        };
        qputenv("VITRE_TEST_LOGIN_HELPER", helper.toUtf8());
        auto const shared = m_directory.filePath("shared.ini");
        Write(shared, "[Shell]\nEdition=2000\n");
        qputenv("VITRE_TEST_LOGIN_SETTINGS", shared.toUtf8());
        begin("off", "off");
        {
            SetupWizard wizard; // it is suggested, but not taken
            auto const [was, arguments] = change(wizard, false);
            QVERIFY(was && arguments.contains(" enable") && !arguments.contains("boot-screen"));
            QVERIFY(arguments.contains("recovery on ") && arguments.contains("Windows/2000")); // by itself
        }
        begin("on", "on");
        {
            SetupWizard wizard; // it is there, and is not wanted any more
            auto const [was, arguments] = change(wizard, false);
            QVERIFY(was && arguments.contains("boot-screen off") && !arguments.contains("enable"));
        }
        begin("on", "off");
        {
            SetupWizard wizard;
            auto const [was, arguments] = change(wizard, true);
            QVERIFY(!was && arguments.contains("boot-screen on") && !arguments.contains("enable"));
            QVERIFY(!arguments.contains("hide")); // not with a boot loader that isn't known
        }
        begin("off", "off", "shown");
        {
            SetupWizard wizard; // all at once
            auto const [was, arguments] = change(wizard, true, true);
            QVERIFY(was && arguments.contains(" enable") && arguments.contains("boot-screen on hide"));
            QVERIFY(arguments.contains("recovery on-later") && arguments.indexOf("recovery") < arguments.indexOf("boot-screen on"));
        }
        begin("on", "on", "shown");
        {
            SetupWizard wizard; // only the messages
            auto const [was, arguments] = change(wizard, true, true);
            QVERIFY(was && arguments.contains("kernel-messages hide") && !arguments.contains("boot-screen"));
        }
        begin("on", "on", "hidden");
        {
            SetupWizard wizard; // SetUpLogin shows them again by itself
            auto const [was, arguments] = change(wizard, false);
            QVERIFY(was && arguments.contains("boot-screen off") && !arguments.contains("hide"));
        }
        qunsetenv("VITRE_TEST_LOGIN_HELPER");
        qunsetenv("VITRE_TEST_LOGIN_SETTINGS");
    }

    // Whoever chooses another version needn't change the login screen by hand.
    void changesTheLoginScreenToo()
    {
        if (!QFileInfo(QStringLiteral("/run/systemd/system")).isDir())
            QSKIP("only with systemd");
        auto const helper = m_directory.filePath("bin/SetUpLogin");
        Write(helper, "#!/bin/sh\necho on\n");
        QFile::setPermissions(helper, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        qputenv("VITRE_TEST_LOGIN_HELPER", helper.toUtf8());
        auto const shared = m_directory.filePath("shared.ini");
        Write(shared, "[Shell]\nEdition=XP\n");
        qputenv("VITRE_TEST_LOGIN_SETTINGS", shared.toUtf8());
        QFile::remove(m_directory.filePath("arguments"));
        Write(m_directory.filePath("data/Vitre32/Windows/2000/Manifest.ini"), "[Import]\nEdition=2000\n");
        SetupWizard wizard;
        wizard.show();
        for (int i = 0; i < 10 && wizard.currentId() != int(SetupWizard::Login); ++i)
            wizard.next();
        QCOMPARE(wizard.currentId(), int(SetupWizard::Login));
        auto const choices = wizard.currentPage()->findChildren<QRadioButton*>();
        auto const chosen = std::ranges::find_if(choices, [](auto const* choice) { return choice->isChecked(); });
        QVERIFY(chosen != choices.end() && (*chosen)->text().contains("Windows 2000"));
        wizard.next();
        QCOMPARE(wizard.currentId(), int(SetupWizard::Sharing));
        wizard.currentPage()->findChild<QLineEdit*>()->setText("secret");
        wizard.button(QWizard::NextButton)->click();
        QTRY_COMPARE(wizard.currentId(), int(SetupWizard::Finished));
        QFile file(m_directory.filePath("arguments"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        QVERIFY(file.readAll().contains("ImportWindows --share " + m_directory.filePath("data/Vitre32/Windows/2000").toUtf8()));
        qunsetenv("VITRE_TEST_LOGIN_HELPER");
        qunsetenv("VITRE_TEST_LOGIN_SETTINGS");
    }

    // The login screen has the same version already, but its files are from before there
    // were boot screens. What was just copied has to get there.
    void renewsTheFilesOfTheSameVersion()
    {
        if (!QFileInfo(QStringLiteral("/run/systemd/system")).isDir())
            QSKIP("only with systemd");
        auto const helper = m_directory.filePath("bin/SetUpLogin");
        Write(helper, "#!/bin/sh\necho on\n");
        QFile::setPermissions(helper, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        qputenv("VITRE_TEST_LOGIN_HELPER", helper.toUtf8());
        auto const settings = m_directory.filePath("shared.ini");
        Write(settings, "[Shell]\nEdition=2000\n");
        qputenv("VITRE_TEST_LOGIN_SETTINGS", settings.toUtf8());
        auto const import = m_directory.filePath("data/Vitre32/Windows/2000");
        for (bool const isNewer : { true, false }) {
            Write(import + "/Manifest.ini", isNewer ? "[Import]\nEdition=2000\nFormat=30\n" : "[Import]\nEdition=2000\nFormat=1\n");
            if (isNewer)
                Write(import + "/Bitmaps/BootScreen.png", "x");
            else
                QFile::remove(import + "/Bitmaps/BootScreen.png");
            QFile::remove(m_directory.filePath("arguments"));
            SetupWizard wizard;
            wizard.show();
            for (int i = 0; i < 10 && wizard.currentId() != int(SetupWizard::Login); ++i)
                wizard.next();
            // It says so if there would only be a plain boot screen.
            auto const labels = wizard.currentPage()->findChildren<QLabel*>();
            QCOMPARE(std::ranges::any_of(labels, [](auto const* label) { return label->isVisible() && label->text().contains("lack its boot screen"); }), !isNewer);
            wizard.next();
            QCOMPARE(wizard.currentId(), int(isNewer ? SetupWizard::Sharing : SetupWizard::Finished));
            if (!isNewer)
                continue;
            wizard.currentPage()->findChild<QLineEdit*>()->setText("secret");
            wizard.button(QWizard::NextButton)->click();
            QTRY_COMPARE(wizard.currentId(), int(SetupWizard::Finished));
            QFile file(m_directory.filePath("arguments"));
            QVERIFY(file.open(QIODevice::ReadOnly));
            QVERIFY(file.readAll().contains("ImportWindows --share " + import.toUtf8()));
        }
        qunsetenv("VITRE_TEST_LOGIN_HELPER");
        qunsetenv("VITRE_TEST_LOGIN_SETTINGS");
    }

    // Whoever has files from an older version is offered the ISO that they came from.
    void takesOldFilesAnew()
    {
        auto const import = m_directory.filePath("data/Vitre32/Windows/2000");
        auto const iso = m_directory.filePath("Windows.iso");
        Write(iso, "x");
        for (auto const& [format, isOffered] : { std::pair { QByteArray("1"), true }, { QByteArray(Import::FormatVersion()), false } }) {
            Write(import + "/Manifest.ini", "[Import]\nEdition=2000\nFormat=" + format + "\nIso=" + iso.toUtf8() + "\n");
            SetupWizard wizard;
            wizard.show();
            for (int i = 0; i < 10 && wizard.currentId() != int(SetupWizard::Artwork); ++i)
                wizard.next();
            QCOMPARE(wizard.currentPage()->findChild<QListWidget*>()->selectedItems().size(), isOffered ? 1 : 0);
            QCOMPARE(wizard.currentPage()->findChildren<QRadioButton*>().at(0)->isChecked(), isOffered);
        }
        QFile::remove(import + "/Manifest.ini");
    }
};

QTEST_MAIN(TestSetup)
#include "TestSetup.moc"
