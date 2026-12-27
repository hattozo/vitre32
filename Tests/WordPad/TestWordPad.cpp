// SPDX-License-Identifier: BSD-2-Clause
#include "RichText.h"
#include "WordPadWindow.h"

#include <QRandomGenerator>
#include <QImage>
#include <QUrl>
#include <QTemporaryDir>
#include <QTest>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextEdit>
#include <QTextList>

using namespace Vitre;

class TestWordPad : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        QVERIFY(m_directory.isValid());
        qputenv("XDG_CONFIG_HOME", m_directory.path().toUtf8());
    }

    void readsWhatWordPadWrites()
    {
        QTextDocument document;
        auto const loaded = RichText::Read("{\\rtf1\\ansi\\ansicpg1252\\deff0{\\fonttbl{\\f0\\fswiss\\fcharset0 Arial;}{\\f1\\froman Times New Roman;}}\r\n"
                                           "{\\colortbl ;\\red255\\green0\\blue0;}\r\n{\\*\\generator Msftedit 5.41;}\\viewkind4\\uc1\\pard\\qc\\f0\\fs20 Plain \\b bold\\b0  \\i\\cf1 red\\cf0\\i0\\par\r\n"
                                           "\\pard\\li720\\f1\\fs48 caf\\'e9 \\u8364? \\{braces\\}\\par\r\n"
                                           "\\pard{\\pntext\\f2\\'B7\\tab}{\\*\\pn\\pnlvlblt\\pnf2\\pnindent0{\\pntxtb\\'B7}}\\fi-360\\li720 one\\par\r\n{\\pntext\\f2\\'B7\\tab}two\\par\r\n\\pard end{\\pict\\wmetafile8 0123456789abcdef}\\par\r\n}\r\n",
            document);
        QVERIFY(loaded.isGood);
        QCOMPARE(loaded.leftOut, 1);
        QCOMPARE(document.toPlainText(), QStringLiteral("Plain bold red\ncafé € {braces}\none\ntwo\nend\n"));
        QTextCursor cursor(&document);
        cursor.setPosition(8);
        QCOMPARE(cursor.charFormat().fontWeight(), int(QFont::Bold));
        QCOMPARE(cursor.charFormat().fontFamilies().toStringList(), QStringList { "Arial" });
        QCOMPARE(cursor.charFormat().fontPointSize(), 10.0);
        QCOMPARE(cursor.blockFormat().alignment(), Qt::AlignHCenter);
        cursor.setPosition(13);
        QCOMPARE(cursor.charFormat().foreground().color(), QColor(255, 0, 0));
        QVERIFY(cursor.charFormat().fontItalic() && cursor.charFormat().fontWeight() != QFont::Bold);
        QCOMPARE(document.findBlockByNumber(1).blockFormat().leftMargin(), 48.0);
        QVERIFY(document.findBlockByNumber(2).textList() && document.findBlockByNumber(2).textList() == document.findBlockByNumber(3).textList());
        QVERIFY(!document.findBlockByNumber(4).textList());
    }

    void keepsPictures()
    {
        QImage image(6, 4, QImage::Format_ARGB32);
        image.fill(QColor(10, 200, 30));
        QTextDocument document;
        document.addResource(QTextDocument::ImageResource, QUrl("p"), image);
        QTextCursor cursor(&document);
        cursor.insertText("before ");
        QTextImageFormat format;
        format.setName("p");
        format.setWidth(60);
        format.setHeight(40);
        cursor.insertImage(format);
        cursor.insertText(" after");
        QTextBlockFormat paragraph;
        paragraph.setLineHeight(150, QTextBlockFormat::ProportionalHeight);
        cursor.mergeBlockFormat(paragraph);
        QTextDocument again;
        auto const loaded = RichText::Read(RichText::Write(document), again);
        QVERIFY(loaded.isGood && loaded.leftOut == 0);
        QCOMPARE(again.toPlainText(), document.toPlainText());
        QTextCursor at(&again);
        at.setPosition(8);
        auto const picture = at.charFormat().toImageFormat();
        QCOMPARE(QSizeF(picture.width(), picture.height()), QSizeF(60, 40));
        auto const loadedImage = qvariant_cast<QImage>(again.resource(QTextDocument::ImageResource, QUrl(picture.name())));
        QCOMPARE(loadedImage.size(), image.size());
        QCOMPARE(loadedImage.pixelColor(2, 2), QColor(10, 200, 30));
        QCOMPARE(at.blockFormat().lineHeight(), 150.0);
        // One that is broken is counted, and the text goes on.
        auto const broken = RichText::Read("{\\rtf1 a{\\*\\shppict{\\pict\\pngblip 89504e47zz}}b{\\nonshppict{\\pict\\wmetafile8 00}}}", again);
        QCOMPARE(broken.leftOut, 1);
        QCOMPARE(again.toPlainText(), QStringLiteral("ab"));
    }

    void keepsFormats()
    {
        QTextDocument document;
        QTextCursor cursor(&document);
        QTextCharFormat format;
        format.setFontFamilies({ "Courier New" });
        format.setFontPointSize(14);
        format.setFontUnderline(true);
        format.setForeground(QColor(1, 2, 3));
        cursor.insertText("a\\b{c} \u20ac \U0001f600\ttab", format);
        QTextBlockFormat paragraph;
        paragraph.setAlignment(Qt::AlignRight);
        paragraph.setTabPositions({ { 96, QTextOption::LeftTab } });
        cursor.insertBlock(paragraph);
        cursor.insertText("second");
        cursor.insertBlock(QTextBlockFormat());
        cursor.createList(QTextListFormat::ListDisc);
        cursor.insertText("item");
        QTextDocument again;
        QVERIFY(RichText::Read(RichText::Write(document), again).isGood);
        QCOMPARE(again.toPlainText(), document.toPlainText());
        QTextCursor at(&again);
        at.setPosition(1);
        QCOMPARE(at.charFormat().fontFamilies().toStringList(), QStringList { "Courier New" });
        QCOMPARE(at.charFormat().fontPointSize(), 14.0);
        QVERIFY(at.charFormat().fontUnderline());
        QCOMPARE(at.charFormat().foreground().color(), QColor(1, 2, 3));
        QCOMPARE(again.findBlockByNumber(1).blockFormat().alignment(), Qt::AlignRight);
        QCOMPARE(again.findBlockByNumber(1).blockFormat().tabPositions().value(0).position, 96.0);
        QVERIFY(again.findBlockByNumber(2).textList());
    }

    void survivesBrokenFiles()
    {
        QByteArray const good = "{\\rtf1{\\fonttbl{\\f0 A;}}{\\colortbl;\\red1;}\\pard\\b x\\par{\\*\\pn\\pnlvlblt}\\u8364?\\'e9\\bin3abc}";
        for (qsizetype i = 0; i <= good.size(); ++i) {
            QTextDocument document;
            RichText::Read(good.left(i), document);
        }
        QRandomGenerator random(7);
        for (int i = 0; i < 3000; ++i) {
            auto bad = good;
            for (int j = 0; j < 4; ++j)
                bad[random.bounded(bad.size())] = char(random.bounded(256));
            QTextDocument document;
            RichText::Read(bad, document);
        }
        QTextDocument document;
        RichText::Read("{\\rtf1" + QByteArray(100000, '{') + "\\b\\fs99999999999999999\\li-2147483648\\cf-5 x", document);
        QVERIFY(!RichText::Read("no rich text", document).isGood);
    }

    void savesAndOpens()
    {
        WordPadWindow window;
        window.setAttribute(Qt::WA_DeleteOnClose, false);
        auto* edit = window.findChild<QTextEdit*>();
        QVERIFY(edit);
        auto const path = m_directory.filePath("a.rtf");
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("{\\rtf1 hello \\b world}");
        file.close();
        QVERIFY(window.Open(path));
        QCOMPARE(edit->toPlainText(), QStringLiteral("hello world"));
        QVERIFY(!edit->document()->isModified());
        QVERIFY(window.windowTitle().startsWith("a.rtf"));
    }

private:
    QTemporaryDir m_directory;
};

QTEST_MAIN(TestWordPad)
#include "TestWordPad.moc"
