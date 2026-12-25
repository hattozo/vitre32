// SPDX-License-Identifier: BSD-2-Clause
// The wizard for the login screen, with a sudo that only pretends.
#include <SetupWizard.h>

#include <QAbstractButton>
#include <QFile>
#include <QLabel>
#include <QLineEdit>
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
};

QTEST_MAIN(TestSetup)
#include "TestSetup.moc"
