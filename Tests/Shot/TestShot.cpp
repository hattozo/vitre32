// SPDX-License-Identifier: BSD-2-Clause
// Takes screenshots of a compositor with two screens.
#include "SnipFile.h"

#include <QApplication>
#include <QBuffer>
#include <QImageReader>
#include <QClipboard>
#include <QImage>
#include <QProcess>
#include <QTemporaryDir>
#include <QTest>
#include <QWidget>

class TestShot final : public QObject {
    Q_OBJECT

    QTemporaryDir m_directory;
    QWidget m_window;

    // Also lets this program's own window draw itself.
    static int Run(QStringList const& arguments, QString const& directory = {})
    {
        QProcess process;
        process.setProcessChannelMode(QProcess::ForwardedErrorChannel);
        process.setWorkingDirectory(directory);
        process.start(qEnvironmentVariable("VITRE_SHOT"), arguments);
        if (!QTest::qWaitFor([&] { return process.state() == QProcess::NotRunning; }, 10000))
            return -1;
        return process.exitCode();
    }
    static int Count(QImage const& image, QColor const& color)
    {
        int count = 0;
        for (int y = 0; y < image.height(); ++y) {
            for (int x = 0; x < image.width(); ++x)
                count += image.pixelColor(x, y) == color;
        }
        return count;
    }

private Q_SLOTS:
    void initTestCase()
    {
        m_window.setWindowTitle(QStringLiteral("Subject"));
        m_window.setFixedSize(300, 200);
        auto palette = m_window.palette();
        palette.setColor(QPalette::Window, Qt::green);
        m_window.setPalette(palette);
        m_window.show();
        QVERIFY(QTest::qWaitForWindowActive(&m_window));
    }

    void takesTheDesktop()
    {
        auto const file = m_directory.filePath(QStringLiteral("all.png"));
        QCOMPARE(Run({ file }), 0);
        QImage const image(file);
        QCOMPARE(image.size(), QSize(2560, 720));
        QCOMPARE(Count(image, Qt::green), 300 * 200);
    }

    void takesOneScreen()
    {
        int seen = 0;
        for (int i = 0; i < 2; ++i) {
            auto const file = m_directory.filePath(QStringLiteral("one.png"));
            QCOMPARE(Run({ QStringLiteral("-s"), QString::number(i), file }), 0);
            QImage const image(file);
            QCOMPARE(image.size(), QSize(1280, 720));
            seen += Count(image, Qt::green);
        }
        QCOMPARE(seen, 300 * 200);
        QCOMPARE(Run({ QStringLiteral("-s"), QStringLiteral("5"), QStringLiteral("/dev/null") }), 1);
    }

    void takesTheActiveScreen()
    {
        // The pointer begins on the main screen, where the window opened.
        auto const file = m_directory.filePath(QStringLiteral("active.png"));
        QCOMPARE(Run({ QStringLiteral("-a"), file }), 0);
        QImage const image(file);
        QCOMPARE(image.size(), QSize(1280, 720));
        QCOMPARE(Count(image, Qt::green), 300 * 200);
    }

    void takesTheActiveWindow()
    {
        auto const file = m_directory.filePath(QStringLiteral("window.png"));
        QCOMPARE(Run({ QStringLiteral("-w"), file }), 0);
        QImage const image(file);
        QCOMPARE(image.size(), QSize(300, 200));
        QCOMPARE(Count(image, Qt::green), 300 * 200);
    }

    // Of all sizes at which the codes of a GIF get longer or begin anew
    void writesGifs()
    {
        for (auto const size : { QSize(1, 1), QSize(3, 2), QSize(40, 30), QSize(300, 200), QSize(900, 700) }) {
            QImage image(size, QImage::Format_RGB32);
            for (int y = 0; y < size.height(); ++y) {
                for (int x = 0; x < size.width(); ++x)
                    image.setPixel(x, y, QColor((x * 7 + y * y) % 6 * 51, (x ^ y) % 6 * 51, (x + y) % 6 * 51).rgb());
            }
            auto data = Vitre::SnipFile::ToGif(image);
            QBuffer buffer(&data);
            QImageReader reader(&buffer, "gif");
            auto const read = reader.read();
            QCOMPARE(read.size(), size);
            for (int y = 0; y < size.height(); ++y) {
                for (int x = 0; x < size.width(); ++x)
                    QCOMPARE(read.pixelColor(x, y), image.pixelColor(x, y));
            }
        }
        auto const html = Vitre::SnipFile::ToHtml(QImage(4, 4, QImage::Format_RGB32), QStringLiteral("<x>"));
        QVERIFY(html.startsWith("MIME-Version: 1.0") && html.contains("Content-Type: image/png"));
    }

    void choosesAName()
    {
        QCOMPARE(Run({ QStringLiteral("-s"), QStringLiteral("0") }, m_directory.path()), 0);
        QCOMPARE(QDir(m_directory.path()).entryList({ QStringLiteral("screenshot-*.png") }).size(), 1);
    }

    void copies()
    {
        QCOMPARE(Run({ QStringLiteral("-w"), QStringLiteral("-c") }), 0);
        // The program has ended, but the picture stays.
        QTRY_COMPARE(QApplication::clipboard()->image().size(), QSize(300, 200));
        QCOMPARE(Count(QApplication::clipboard()->image(), Qt::green), 300 * 200);
    }
};

QTEST_MAIN(TestShot)
#include "TestShot.moc"
