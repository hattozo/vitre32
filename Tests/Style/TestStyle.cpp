// SPDX-License-Identifier: BSD-2-Clause
// Runs offscreen with the real plugins, loaded the way any Qt program would.
#include "Gallery.h"

#include <LibVitre32Core/ConfigFile.h>
#include <LibVitre32Core/XdgPaths.h>

#include <QApplication>
#include <QFontInfo>
#include <QLabel>
#include <QPushButton>
#include <QSet>
#include <QStyle>
#include <QStyleHints>
#include <QTemporaryDir>
#include <QTest>
#include <QToolTip>

using namespace Vitre32;

class TestStyle final : public QObject {
    Q_OBJECT

    static void Choose(char const* theme)
    {
        ConfigFile settings;
        settings.Set("Theme", "Name", theme);
        QVERIFY(settings.Save(XdgPaths::SettingsFile()));
    }

    static QColor WindowColor() { return QApplication::palette().color(QPalette::Window); }

private Q_SLOTS:
    void PluginsAreUsed()
    {
        QCOMPARE(QApplication::style()->objectName(), QStringLiteral("vitre32"));
        QCOMPARE(WindowColor(), QColor(0xd4d0c8));
        QCOMPARE(QApplication::palette().color(QPalette::Highlight), QColor(0x84351a));
        QCOMPARE(QToolTip::palette().color(QPalette::Window), QColor(0xffffe1));
    }

    void FontIsSerenitys()
    {
        auto const font = QApplication::font();
        QCOMPARE(QFontInfo(font).family(), QStringLiteral("Katica"));
        QCOMPARE(QFontMetrics(font).height(), 13);
        // Without smoothing there are only two colors.
        QLabel label(QStringLiteral("Vitre32 Axgp"));
        auto const image = label.grab().toImage();
        QSet<QRgb> colors;
        for (int y = 0; y < image.height(); ++y) {
            for (int x = 0; x < image.width(); ++x)
                colors.insert(image.pixel(x, y));
        }
        QCOMPARE(colors.size(), 2);
    }

    void ButtonHasSerenityBevel()
    {
        QPushButton button;
        button.resize(60, 22);
        auto const image = button.grab().toImage();
        QCOMPARE(image.pixelColor(0, 10), QColor(0xffffff));
        QCOMPARE(image.pixelColor(3, 10), QColor(0xd4d0c8));
        QCOMPARE(image.pixelColor(58, 10), QColor(0x808080));
        QCOMPARE(image.pixelColor(59, 10), QColor(0x404040));
        button.setDown(true);
        QCOMPARE(button.grab().toImage().pixelColor(0, 10), QColor(0x404040));
    }

    void GalleryRenders()
    {
        std::unique_ptr<QWidget> gallery(CreateGallery());
        gallery->show();
        QVERIFY(QTest::qWaitForWindowExposed(gallery.get()));
        for (auto direction : { Qt::LeftToRight, Qt::RightToLeft }) {
            gallery->setLayoutDirection(direction);
            QVERIFY(!gallery->grab().isNull());
        }
    }

    // The process must follow a theme switch and an edit without a restart.
    void ThemeReloadsLive()
    {
        QPushButton button;
        // Away from the offscreen pointer at (0, 0), which would hover it.
        button.setGeometry(300, 300, 60, 22);
        button.show();
        QVERIFY(QTest::qWaitForWindowExposed(&button));

        Choose("DarkVitre32");
        QTRY_COMPARE(WindowColor(), QColor(0x323232));
        QCOMPARE(QGuiApplication::styleHints()->colorScheme(), Qt::ColorScheme::Dark);
        QCOMPARE(button.grab().toImage().pixelColor(3, 10), QColor(0x555555));

        auto const path = XdgPaths::DataHome() / "Vitre32/Themes/Mine.ini";
        auto theme = ConfigFile::Parse("[Colors]\nWindow=#112233\n");
        QVERIFY(theme.Save(path));
        Choose("Mine");
        QTRY_COMPARE(WindowColor(), QColor(0x112233));
        for (auto const* color : { "#445566", "#778899" }) {
            theme.Set("Colors", "Window", color);
            QVERIFY(theme.Save(path));
            QTRY_COMPARE(WindowColor(), QColor(QLatin1String(color)));
        }
    }
};

int main(int argc, char** argv)
{
    QTemporaryDir home;
    if (!home.isValid())
        return 1;
    qputenv("XDG_CONFIG_HOME", (home.path() + "/config").toUtf8());
    qputenv("XDG_DATA_HOME", (home.path() + "/data").toUtf8());
    QApplication app(argc, argv);
    TestStyle test;
    return QTest::qExec(&test, argc, argv);
}

#include "TestStyle.moc"
