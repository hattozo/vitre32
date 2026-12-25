// SPDX-License-Identifier: BSD-2-Clause
// Runs offscreen with the real plugins, loaded the way any Qt program would.
#include "Gallery.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>

#include <QApplication>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QFontInfo>
#include <QLabel>
#include <QPushButton>
#include <QSlider>
#include <QSet>
#include <QStyle>
#include <QStyleHints>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QToolTip>
#include <QWindow>

using namespace Vitre;

class TestStyle final : public QObject {
    Q_OBJECT

    static void Choose(char const* theme)
    {
        ConfigFile settings;
        settings.Set("Theme", "Scheme", theme);
        QVERIFY(settings.Save(XdgPaths::SettingsFile()));
    }

    static QColor WindowColor() { return QApplication::palette().color(QPalette::Window); }

private Q_SLOTS:
    void PluginsAreUsed()
    {
        QCOMPARE(QApplication::style()->objectName(), QStringLiteral("vitre32"));
        QCOMPARE(WindowColor(), QColor(0xd4d0c8));
        QCOMPARE(QApplication::palette().color(QPalette::Highlight), QColor(0x0a246a));
        QCOMPARE(QToolTip::palette().color(QPalette::Window), QColor(0xffffe1));
    }

    // Qt has an invisible dialog of its own, which must not block the visible one.
    void FileDialogCanBeUsed_data()
    {
        QTest::addColumn<bool>("isStatic");
        QTest::newRow("exec") << true;
        QTest::newRow("open") << false;
    }
    void FileDialogCanBeUsed()
    {
        QFETCH(bool, isStatic);
        QWidget parent;
        parent.show();
        bool clicked = false;
        QTimer timer;
        connect(&timer, &QTimer::timeout, this, [&] {
            for (auto* widget : QApplication::topLevelWidgets()) {
                if (clicked || !widget->isVisible() || !widget->inherits("Vitre::FileDialog"))
                    continue;
                for (auto* button : widget->findChildren<QPushButton*>()) {
                    if (button->text() != QLatin1String("Cancel") || !button->isVisible())
                        continue;
                    clicked = true;
                    // To the window, as only this notices when it is blocked.
                    QTest::mouseClick(widget->windowHandle(), Qt::LeftButton, {}, button->mapTo(widget, button->rect().center()));
                }
            }
        });
        timer.start(50);
        QTimer::singleShot(5000, this, [] {
            for (auto* widget : QApplication::topLevelWidgets()) {
                if (auto* dialog = qobject_cast<QDialog*>(widget))
                    dialog->reject();
            }
        });
        QElapsedTimer time;
        time.start();
        if (isStatic) {
            QVERIFY(QFileDialog::getOpenFileNames(&parent, "Open", QDir::homePath()).isEmpty());
        } else {
            QFileDialog dialog(&parent);
            dialog.open();
            QTRY_VERIFY_WITH_TIMEOUT(!dialog.isVisible(), 6000);
        }
        QVERIFY(clicked);
        QVERIFY(time.elapsed() < 4000);
    }

    void FontIsThatOfTheScheme()
    {
        auto const font = QApplication::font();
        QCOMPARE(font.family(), QStringLiteral("Tahoma"));
        QCOMPARE(font.pixelSize(), 11);
        QVERIFY(!font.bold());
        // Without an import, it is that of Wine. Windows does not smooth it.
        QCOMPARE(QFontInfo(font).family(), QStringLiteral("Tahoma"));
        QVERIFY(font.styleStrategy() & QFont::NoAntialias);
        QVERIFY(!font.kerning());
    }

    void SliderLightsUpWhileHeld()
    {
        QSlider slider(Qt::Vertical);
        slider.setFixedSize(21, 65);
        slider.setRange(0, 100);
        slider.setValue(100); // the thumb is at the top
        slider.show();
        auto const isDithered = [&] {
            auto const image = slider.grab().toImage();
            return image.pixelColor(5, 4) != image.pixelColor(6, 4) && image.pixelColor(5, 4) == image.pixelColor(6, 5);
        };
        QVERIFY(!isDithered());
        QTest::mousePress(&slider, Qt::LeftButton, {}, QPoint(10, 5));
        QVERIFY(isDithered());
        QTest::mouseRelease(&slider, Qt::LeftButton, {}, QPoint(10, 5));
        QVERIFY(!isDithered());
    }

    void ButtonHasTheEdgesOfWindows()
    {
        QPushButton button;
        button.resize(60, 22);
        auto const image = button.grab().toImage();
        QCOMPARE(image.pixelColor(0, 10), QColor(0xffffff));
        QCOMPARE(image.pixelColor(3, 10), QColor(0xd4d0c8));
        QCOMPARE(image.pixelColor(58, 10), QColor(0x808080));
        QCOMPARE(image.pixelColor(59, 10), QColor(0x404040));
        button.setDown(true);
        auto const pressed = button.grab().toImage();
        QCOMPARE(pressed.pixelColor(0, 10), QColor(Qt::black));
        QCOMPARE(pressed.pixelColor(1, 10), QColor(0x808080));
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

        auto const path = XdgPaths::DataHome() / "Vitre32/Schemes/Mine.ini";
        auto theme = ConfigFile::Parse("[Colors]\nButtonFace=#112233\n");
        QVERIFY(theme.Save(path));
        Choose("Mine");
        QTRY_COMPARE(WindowColor(), QColor(0x112233));
        QCOMPARE(QGuiApplication::styleHints()->colorScheme(), Qt::ColorScheme::Dark);
        QCOMPARE(button.grab().toImage().pixelColor(3, 10), QColor(0x112233));
        for (auto const* color : { "#445566", "#778899" }) {
            theme.Set("Colors", "ButtonFace", color);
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
