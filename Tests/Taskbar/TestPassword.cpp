// SPDX-License-Identifier: BSD-2-Clause
// Changes a password with a passwd that only pretends, never the real one.
#include <LibVitreShell/PasswordChanger.h>

#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace Vitre;

class TestPassword final : public QObject {
    Q_OBJECT

    QTemporaryDir m_directory;

private Q_SLOTS:
    void initTestCase()
    {
        // As with PAM on Linux. The old password is "old", and "short" is refused.
        QFile file(m_directory.filePath("passwd"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(
            "#!/bin/sh\n"
            "stty -echo\n"
            "echo \"Changing password for someone.\"\n"
            "printf 'Current password: '; read -r old; echo\n"
            "[ \"$old\" = old ] || { echo 'passwd: Authentication token manipulation error'; echo 'passwd: password unchanged'; exit 10; }\n"
            "for try in 1 2 3; do\n"
            "    printf 'New password: '; read -r new; echo\n"
            "    if [ \"$new\" = short ]; then echo 'BAD PASSWORD: The password is too short'; continue; fi\n"
            "    printf 'Retype new password: '; read -r again; echo\n"
            "    [ \"$new\" = \"$again\" ] || exit 11\n"
            "    echo \"$new\" > \"${0%/*}/changed\"\n"
            "    echo 'passwd: password updated successfully'\n"
            "    exit 0\n"
            "done\n"
            "exit 12\n");
        file.close();
        QVERIFY(file.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        qputenv("PATH", m_directory.path().toUtf8() + ":" + qgetenv("PATH"));
    }

    void changesIt()
    {
        PasswordChanger changer;
        QSignalSpy changed(&changer, &PasswordChanger::Changed);
        changer.Start("old", "a new one");
        QVERIFY(changed.wait());
        QFile file(m_directory.filePath("changed"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), "a new one\n");
    }

    void saysWhyNot()
    {
        PasswordChanger changer;
        QSignalSpy wrong(&changer, &PasswordChanger::OldIsWrong);
        QSignalSpy failed(&changer, &PasswordChanger::Failed);
        changer.Start("guess", "a new one");
        QVERIFY(wrong.wait());
        // The same one again
        changer.Start("old", "short");
        QVERIFY(failed.wait());
        QCOMPARE(failed.first().first().toString(), "The password is too short");
        QCOMPARE(wrong.size(), 1);
    }

    void canBeLeftAlone()
    {
        PasswordChanger changer;
        changer.Start("old", "x");
    }
};

QTEST_MAIN(TestPassword)
#include "TestPassword.moc"
