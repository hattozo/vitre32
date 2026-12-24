// SPDX-License-Identifier: BSD-2-Clause
// Runs as the session of a compositor with two screens.
#include <ClockTab.h>
#include "StartButtonTab.h"
#include <Tabs.h>

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreWayland/MainScreen.h>
#include <LibVitreWayland/ShellClient.h>

#include <QDir>
#include <QImage>
#include <QScopeGuard>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QScreen>
#include <QSpinBox>
#include <QTabWidget>
#include <QTest>
#include <QTimer>

using namespace Vitre;

class TestDisplaySettings final : public QObject {
    Q_OBJECT

    static QPushButton* Button(QWidget& window, QString const& text)
    {
        for (auto* button : window.findChildren<QPushButton*>()) {
            if (button->text().remove(QLatin1Char('&')) == text)
                return button;
        }
        return nullptr;
    }
    static ConfigFile Settings() { return ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}); }
    // Answers the question whether to keep the new layout.
    static void Answer(QMessageBox::StandardButton button)
    {
        QTimer::singleShot(300, [button] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            QVERIFY(box);
            box->button(button)->click();
        });
    }

private Q_SLOTS:
    void changesWorkspaces()
    {
        SettingsWindow window(QStringLiteral("Test"));
        window.AddTab(new WorkspacesTab, QStringLiteral("Workspaces"), QStringLiteral("w"));
        window.show();
        auto const boxes = window.findChildren<QSpinBox*>();
        QCOMPARE(boxes.size(), 2);
        QCOMPARE(boxes[0]->value(), 1); // off unless the user wants them
        QCOMPARE(boxes[1]->value(), 1);
        auto* apply = Button(window, QStringLiteral("Apply"));
        QVERIFY(!apply->isEnabled());
        boxes[0]->setValue(2);
        boxes[1]->setValue(3);
        QVERIFY(apply->isEnabled());
        apply->click();
        QVERIFY(!apply->isEnabled());
        ShellClient shell;
        QTRY_COMPARE(shell.WorkspaceCount(), 6);
        QTRY_COMPARE(shell.WorkspaceColumns(), 3);
        QCOMPARE(Settings().GetInt("Workspaces", "Columns"), 3);
    }

    void changesBackgroundAndTheme()
    {
        // They would come from an ISO.
        auto const wallpapers = QString::fromStdString((XdgPaths::ConfigHome() / "wallpapers").string());
        QVERIFY(QDir().mkpath(wallpapers + QStringLiteral("/Wallpapers")));
        for (auto const* name : { "One", "Two", "Three" }) {
            QImage image(8, 8, QImage::Format_RGB32);
            image.fill(Qt::green);
            QVERIFY(image.save(wallpapers + QStringLiteral("/Wallpapers/") + QLatin1String(name) + QStringLiteral(".png")));
        }
        auto const resources = qgetenv("VITRE_RES_DIR");
        qputenv("VITRE_RES_DIR", wallpapers.toUtf8());
        auto const restore = qScopeGuard([&] { qputenv("VITRE_RES_DIR", resources); });
        SettingsWindow window(QStringLiteral("Test"));
        auto* background = new BackgroundTab;
        qputenv("VITRE_RES_DIR", resources);
        window.AddTab(background, QStringLiteral("Background"), QStringLiteral("b"));
        window.AddTab(new ThemesTab(*background), QStringLiteral("Themes"), QStringLiteral("t"));
        window.show();
        auto* pictures = window.findChild<QListWidget*>();
        QVERIFY(pictures->count() >= 4);
        auto* apply = Button(window, QStringLiteral("Apply"));
        QVERIFY(!apply->isEnabled());

        pictures->setCurrentRow(1);
        auto* color = window.findChild<QLineEdit*>();
        color->setText(QStringLiteral("#112233"));
        Q_EMIT color->editingFinished();
        apply->click();
        QCOMPARE(QString::fromStdString(Settings().Get("Desktop", "Wallpaper").value_or("")), pictures->item(1)->data(Qt::UserRole).toString());
        QCOMPARE(Settings().Get("Desktop", "Color"), "#112233");

        // A theme brings its own color.
        auto* themes = [&] {
            for (auto* box : window.findChildren<QComboBox*>()) {
                if (box->accessibleName() == QLatin1String("Theme"))
                    return box;
            }
            return static_cast<QComboBox*>(nullptr);
        }();
        QVERIFY(themes);
        QVERIFY(themes->count() >= 2);
        int const classic = themes->findText(QStringLiteral("Windows Classic"));
        QVERIFY(classic >= 0);
        themes->setCurrentIndex(classic);
        Q_EMIT themes->activated(classic);
        apply->click();
        QCOMPARE(Settings().Get("Theme", "Scheme"), "Windows Classic");
        QVERIFY(!Settings().Get("Desktop", "Color"));
        QTRY_VERIFY(color->text() != QLatin1String("#112233"));
    }

    void changesClock()
    {
        SettingsWindow window(QStringLiteral("Test"), nullptr, SettingsWindow::DefaultsButton::Yes);
        window.AddTab(new ClockTab, QStringLiteral("Clock"), QStringLiteral("c"));
        window.show();
        auto const choose = [&](QString const& text) {
            for (auto* button : window.findChildren<QAbstractButton*>()) {
                if (button->text().remove(QLatin1Char('&')) == text)
                    button->click();
            }
        };
        choose(QStringLiteral("12-hour"));
        choose(QStringLiteral("Apply"));
        QCOMPARE(Settings().Get("Taskbar", "ClockFormat"), "hh:mm AP");
        choose(QStringLiteral("Show seconds"));
        choose(QStringLiteral("Apply"));
        QCOMPARE(Settings().Get("Taskbar", "ClockFormat"), "hh:mm:ss AP");
        choose(QStringLiteral("Defaults"));
        choose(QStringLiteral("Apply"));
        QCOMPARE(Settings().Get("Taskbar", "ClockFormat"), "HH:mm");
    }

    void changesStartButton()
    {
        ConfigFile settings;
        settings.Set("Taskbar", "StartText", "Old");
        settings.Set("Taskbar", "StartIcon", "/a/picture.png");
        StartButtonTab tab;
        tab.Load(settings);
        auto* text = tab.findChild<QLineEdit*>();
        QCOMPARE(text->text(), QStringLiteral("Old"));
        text->setText(QString());
        tab.Save(settings);
        QCOMPARE(settings.Get("Taskbar", "StartText"), ""); // only the icon
        QCOMPARE(settings.Get("Taskbar", "StartIcon"), "/a/picture.png");
        tab.Defaults();
        tab.Save(settings);
        QVERIFY(!settings.Get("Taskbar", "StartText") && !settings.Get("Taskbar", "StartIcon"));
    }

    void changesMainScreen()
    {
        QTRY_COMPARE(QGuiApplication::screens().size(), 2);
        QTRY_VERIFY(MainScreen::Instance().Get());
        auto const before = MainScreen::Instance().Get()->name();
        SettingsWindow window(QStringLiteral("Test"));
        auto* tab = new MonitorTab;
        window.AddTab(tab, QStringLiteral("Monitor"), QStringLiteral("m"));
        window.show();
        auto* screens = tab->findChild<QComboBox*>();
        QTRY_COMPARE(screens->count(), 2);
        auto* main = tab->findChild<QCheckBox*>();
        QVERIFY(main->isChecked());

        auto const choose = [&](QString const& name) {
            int const index = screens->findData(name);
            screens->setCurrentIndex(index);
            Q_EMIT screens->activated(index);
        };
        auto const other = screens->itemData(1 - screens->findData(before)).toString();
        choose(other);
        QVERIFY(!main->isChecked());
        main->click();

        // It goes back if the user can't see the question.
        Answer(QMessageBox::No);
        Button(window, QStringLiteral("Apply"))->click();
        QTRY_COMPARE(MainScreen::Instance().Get()->name(), before);
        QVERIFY(!Settings().Get("Display", "Main"));

        choose(other);
        main->click();
        Answer(QMessageBox::Yes);
        Button(window, QStringLiteral("Apply"))->click();
        QTRY_COMPARE(MainScreen::Instance().Get()->name(), other);
        QCOMPARE(QString::fromStdString(Settings().Get("Display", "Main").value_or("")), other);
        QVERIFY(Settings().Get("Monitor " + other.toStdString(), "Position"));
    }
};

QTEST_MAIN(TestDisplaySettings)
#include "TestDisplaySettings.moc"
