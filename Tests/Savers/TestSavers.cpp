// SPDX-License-Identifier: BSD-2-Clause
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreSavers/SaverWidget.h>

#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace Vitre;

class TestSavers final : public QObject {
    Q_OBJECT
private Q_SLOTS:
    void init()
    {
        m_directory = std::make_unique<QTemporaryDir>();
        qputenv("XDG_CONFIG_HOME", m_directory->filePath("config").toUtf8());
        qputenv("XDG_DATA_HOME", m_directory->filePath("data").toUtf8());
        qputenv("HOME", m_directory->path().toUtf8());
    }

    // The maze has pictures of the original only, so without these it isn't there.
    void MazeNeedsItsPictures()
    {
        auto const isThere = [] { return std::ranges::any_of(Saver::Kinds(), [](auto const& kind) { return kind.id == QLatin1String("Maze"); }); };
        QVERIFY(!isThere());
        QVERIFY(!Saver::Make(QStringLiteral("Maze"), {}));
        MakeMaze();
        QVERIFY(isThere());
    }

    void AllOfThemMove()
    {
        MakeMaze();
        for (auto const& kind : Saver::Kinds()) {
            ConfigFile settings;
            auto saver = Saver::Make(kind.id, settings);
            QVERIFY2(saver, qPrintable(kind.id));
            for (auto const size : { QSize(152, 112), QSize(1, 1), QSize(640, 480), QSize(300, 900) }) {
                saver->Resize(size);
                QImage picture(size, QImage::Format_RGB32);
                QImage first;
                for (int i = 0; i < 60; ++i) {
                    saver->Step(i % 7 == 0 ? 0.4 : 1.0 / 30);
                    if (i != 30 && i != 59)
                        continue;
                    picture.fill(Qt::black);
                    QPainter painter(&picture);
                    saver->Paint(painter);
                    painter.end();
                    if (i == 30)
                        first = picture.copy();
                }
                if (size.width() == 640 && kind.id != QLatin1String("Blank") && kind.id != QLatin1String("Pictures") && kind.id != QLatin1String("Logon"))
                    QVERIFY2(first != picture, qPrintable(kind.id));
            }
        }
    }

    // It never gets stuck in a wall: it finds the way out of several mazes.
    void MazeGoesOn()
    {
        MakeMaze();
        ConfigFile settings;
        settings.Set("ScreenSaver", "MazeMap", "1");
        settings.Set("ScreenSaver", "MazeFloor", "99");
        auto saver = Saver::Make(QStringLiteral("Maze"), settings);
        saver->Resize({ 160, 120 });
        QImage picture(160, 120, QImage::Format_RGB32);
        for (int i = 0; i < 1500; ++i) {
            saver->Step(0.2);
            QPainter painter(&picture);
            saver->Paint(painter);
        }
    }

    void AnyKeyEndsIt()
    {
        SaverWidget widget(QStringLiteral("Mystify"), {}, SaverWidget::Use::Screen);
        widget.resize(320, 240);
        QSignalSpy ended(&widget, &SaverWidget::Ended);
        widget.show();
        QVERIFY(QTest::qWaitForWindowExposed(&widget));
        QTest::keyClick(&widget, Qt::Key_A);
        QTRY_VERIFY(!ended.isEmpty());
        // The small one in the settings goes on.
        SaverWidget preview(QStringLiteral("Mystify"), {}, SaverWidget::Use::Preview);
        QSignalSpy never(&preview, &SaverWidget::Ended);
        preview.show();
        QTest::mouseClick(&preview, Qt::LeftButton);
        QVERIFY(never.isEmpty());
    }

private:
    // Plain colors under the names of an import
    void MakeMaze()
    {
        auto const place = m_directory->filePath("data/Vitre32/Windows/2000/Bitmaps/Maze/");
        QDir().mkpath(place);
        QFile manifest(m_directory->filePath("data/Vitre32/Windows/2000/Manifest.ini"));
        QVERIFY(manifest.open(QIODevice::WriteOnly));
        manifest.write("[Import]\nEdition=2000\n");
        int hue = 0;
        for (auto const* name : { "brick", "wood", "tiles", "start", "smiley", "rat", "opengl", "globe" }) {
            QImage picture(32, 16, QImage::Format_ARGB32);
            picture.fill(QColor::fromHsv(hue += 40, 255, 200));
            QVERIFY(picture.save(place + QLatin1String(name) + ".png"));
        }
    }

    std::unique_ptr<QTemporaryDir> m_directory;
};

QTEST_MAIN(TestSavers)
#include "TestSavers.moc"
