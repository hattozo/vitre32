// SPDX-License-Identifier: BSD-2-Clause
// Takes screenshots of a compositor with two screens.
#include <QApplication>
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
        process.start(qEnvironmentVariable("VITRE32_SHOT"), arguments);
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
