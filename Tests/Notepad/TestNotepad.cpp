// SPDX-License-Identifier: BSD-2-Clause
#include <NotepadWindow.h>

#include <QFile>
#include <QPlainTextEdit>
#include <QTemporaryDir>
#include <QTest>
#include <QTextBlock>

using namespace Vitre;
using Encoding = TextFile::Encoding;

class TestNotepad final : public QObject {
    Q_OBJECT

    QTemporaryDir m_directory;

    QString Path(char const* name) const { return m_directory.filePath(QLatin1String(name)); }
    QByteArray Read(char const* name) const
    {
        QFile file(Path(name));
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("<missing>");
    }
    void Write(char const* name, QByteArray const& data) const
    {
        QFile file(Path(name));
        QVERIFY(file.open(QIODevice::WriteOnly) && file.write(data) == data.size());
    }

private Q_SLOTS:
    void initTestCase() { qputenv("XDG_CONFIG_HOME", m_directory.path().toUtf8()); }

    void keepsHowFilesAreStored_data()
    {
        QTest::addColumn<QByteArray>("data");
        QTest::addColumn<int>("encoding");
        QTest::addColumn<QString>("text");
        QTest::newRow("empty") << QByteArray() << int(Encoding::Utf8) << QString();
        QTest::newRow("unix") << QByteArray("a\nb\n") << int(Encoding::Utf8) << QStringLiteral("a\nb\n");
        QTest::newRow("windows") << QByteArray("a\r\nb\r\n") << int(Encoding::Utf8) << QStringLiteral("a\nb\n");
        QTest::newRow("utf-8") << QByteArray("\xc3\xa9\xe2\x82\xac") << int(Encoding::Utf8) << QString::fromUtf8("\xc3\xa9\xe2\x82\xac");
        QTest::newRow("utf-8 with a mark") << QByteArray("\xef\xbb\xbfx") << int(Encoding::Utf8) << QStringLiteral("x");
        QTest::newRow("ansi") << QByteArray("caf\xe9 \x80") << int(Encoding::Ansi) << QString::fromUtf8("caf\xc3\xa9 \xe2\x82\xac");
        QTest::newRow("unicode") << QByteArray("\xff\xfe" "a\0\r\0\n\0", 8) << int(Encoding::Utf16) << QStringLiteral("a\n");
        QTest::newRow("big endian") << QByteArray("\xfe\xff\0a", 4) << int(Encoding::Utf16BigEndian) << QStringLiteral("a");
    }

    void keepsHowFilesAreStored()
    {
        QFETCH(QByteArray, data);
        QFETCH(int, encoding);
        QFETCH(QString, text);
        auto const file = TextFile::Decode(data);
        QCOMPARE(int(file.encoding), encoding);
        QCOMPARE(file.text, text);
        QCOMPARE(file.Encode().value(), data);

        // Also through the window
        Write("file.txt", data);
        NotepadWindow window;
        QVERIFY(window.Open(Path("file.txt")));
        QCOMPARE(window.Editor().toPlainText(), text);
        QVERIFY(window.SaveTo(Path("copy.txt")));
        QCOMPARE(Read("copy.txt"), data);
    }

    void refusesLettersThatAnsiLacks()
    {
        TextFile file { QStringLiteral("\u0416"), Encoding::Ansi };
        QVERIFY(!file.Encode());
        QString error;
        QVERIFY(!file.Save(Path("no.txt"), error));
        QVERIFY(!error.isEmpty() && !QFile::exists(Path("no.txt")));
    }

    void findsAndReplaces()
    {
        NotepadWindow window;
        auto& editor = window.Editor();
        editor.setPlainText(QStringLiteral("one One ONE two"));
        editor.moveCursor(QTextCursor::Start);
        QVERIFY(window.Find(QStringLiteral("ONE"), true, false));
        QCOMPARE(editor.textCursor().selectionStart(), 8);
        QVERIFY(!window.Find(QStringLiteral("ONE"), true, false));
        QVERIFY(window.Find(QStringLiteral("one"), false, true));
        QCOMPARE(editor.textCursor().selectionStart(), 4);
        // Not again what was put in
        QCOMPARE(window.ReplaceAll(QStringLiteral("one"), QStringLiteral("one one"), false), 3);
        QCOMPARE(editor.toPlainText(), QStringLiteral("one one one one one one two"));
        editor.undo();
        QCOMPARE(editor.toPlainText(), QStringLiteral("one One ONE two"));
    }

    void logsGetTheDate()
    {
        Write("diary.txt", ".LOG\n");
        NotepadWindow window;
        QVERIFY(window.Open(Path("diary.txt")));
        QVERIFY(window.Editor().toPlainText().contains(QString::number(QDate::currentDate().day())));
        window.Editor().document()->setModified(false);
    }
};

QTEST_MAIN(TestNotepad)
#include "TestNotepad.moc"
