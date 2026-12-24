// SPDX-License-Identifier: BSD-2-Clause
#include "ViewerWindow.h"

#include <LibVitre32Core/ConfigFile.h>
#include <LibVitre32Core/XdgPaths.h>

#include <QAction>
#include <QTemporaryDir>
#include <QTest>
#include <QWheelEvent>

using namespace Vitre32;

class TestImageViewer final : public QObject {
    Q_OBJECT

    QTemporaryDir m_dir;
    ViewerWindow* m_window { nullptr };
    ImageView* m_view { nullptr };

    QString Path(char const* name) const { return m_dir.filePath(QLatin1String(name)); }
    QAction* Find(QString const& text) const
    {
        for (auto* action : m_window->actions()) {
            if (action->text().remove(QLatin1Char('&')) == text)
                return action;
        }
        return nullptr;
    }

private Q_SLOTS:
    void initTestCase()
    {
        qputenv("XDG_CONFIG_HOME", Path("config").toUtf8());
        for (auto const& [name, color] : { std::pair { "2.png", Qt::red }, { "10.png", Qt::green }, { "1.png", Qt::blue } }) {
            QImage image(400, 200, QImage::Format_ARGB32);
            image.fill(color);
            image.setPixelColor(0, 0, Qt::black);
            image.setPixelColor(170, 90, Qt::black);
            QVERIFY(image.save(Path(name)));
        }
        QFile text(Path("5.png"));
        QVERIFY(text.open(QIODevice::WriteOnly));
        text.write("no picture");
        text.close();
        QVERIFY(QFile::rename(Path("5.png"), Path("text.txt")));
    }
    void init()
    {
        m_window = new ViewerWindow;
        m_view = m_window->findChild<ImageView*>();
        m_window->show();
        m_window->Open(Path("1.png"));
    }
    void cleanup() { delete m_window; }

    void walksThroughTheDirectory()
    {
        QVERIFY(!Find(QStringLiteral("Go to Previous"))->isEnabled());
        auto* next = Find(QStringLiteral("Go to Next"));
        next->trigger();
        QCOMPARE(m_window->Path(), Path("2.png"));
        next->trigger();
        QCOMPARE(m_window->Path(), Path("10.png"));
        QVERIFY(!next->isEnabled());
        Find(QStringLiteral("Go to First"))->trigger();
        QCOMPARE(m_window->Path(), Path("1.png"));
    }

    void zoomsAndRotates()
    {
        QCOMPARE(m_view->Scale(), 1.0); // the window fits
        QVERIFY(m_view->contentsRect().width() >= 400);
        Find(QStringLiteral("Zoom In"))->trigger();
        QCOMPARE(m_view->Scale(), 1.44);
        QVERIFY(m_window->windowTitle().contains(QStringLiteral("[400x200] 144%")));
        Find(QStringLiteral("Original Size"))->trigger();
        QCOMPARE(m_view->Scale(), 1.0);
        Find(QStringLiteral("Rotate Clockwise"))->trigger();
        QCOMPARE(m_view->Image().size(), QSize(200, 400));
        QCOMPARE(m_view->Image().pixelColor(199, 0), QColor(Qt::black));
        Find(QStringLiteral("Flip Horizontally"))->trigger();
        QCOMPARE(m_view->Image().pixelColor(0, 0), QColor(Qt::black));
    }

    void wheelZoomsWhereThePointerIs()
    {
        m_window->resize(500, 400);
        m_view->SetScaling(ImageView::Scaling::Nearest);
        QTRY_COMPARE(m_window->size(), QSize(500, 400));
        m_view->SetScale(2); // larger than the window
        // The marked pixel stays below the pointer.
        QPoint corner;
        auto const find = [&] {
            auto const shot = m_view->grab().toImage();
            for (int y = 3; y < shot.height() - 3; ++y) {
                for (int x = 3; x < shot.width() - 3; ++x) {
                    if (shot.pixelColor(x, y).value() < 100)
                        return QPoint(x, y);
                }
            }
            return QPoint(-1, -1);
        };
        corner = find();
        QVERIFY(corner.x() > 0);
        QWheelEvent wheel(corner, m_view->mapToGlobal(corner), {}, { 0, 240 }, Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QApplication::sendEvent(m_view, &wheel);
        QCOMPARE(m_view->Scale(), 2.88);
        QVERIFY((find() - corner).manhattanLength() <= 2);
    }

    void setsTheWallpaper()
    {
        Find(QStringLiteral("Set as Desktop Wallpaper"))->trigger();
        auto const settings = ConfigFile::Load(XdgPaths::SettingsFile());
        QVERIFY(settings);
        QCOMPARE(settings->Get("Desktop", "Wallpaper"), Path("1.png").toStdString());
    }

    void reportsBrokenFiles()
    {
        QVERIFY(!m_view->Open(Path("text.txt")).isEmpty());
        QVERIFY(m_view->IsEmpty());
        QVERIFY(!Find(QStringLiteral("Zoom In"))->isEnabled());
        QCOMPARE(m_view->Open(QString()), QString());
    }
};

QTEST_MAIN(TestImageViewer)
#include "TestImageViewer.moc"
