// SPDX-License-Identifier: BSD-2-Clause
// Runs as the session of a compositor with two screens.
#include <ClockTab.h>
#include <GeneralTab.h>
#include <SoundsTab.h>
#include <Streams.h>
#include "MouseTabs.h"
#include "XCursorFile.h"
#include "StartButtonTab.h"
#include "WorkspacesTab.h"
#include <Tabs.h>

#include <LibVitreCore/Sound.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreWayland/LayerShell.h>
#include <LibVitreWayland/MainScreen.h>
#include <LibVitreWayland/ShellClient.h>

#include <QDir>
#include <QImage>
#include <QScopeGuard>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QCheckBox>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QScreen>
#include <QSlider>
#include <QSpinBox>
#include <QTreeWidget>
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

    void changesMouse()
    {
        SettingsWindow window(QStringLiteral("Test"));
        window.AddTab(new ButtonsTab, QStringLiteral("Buttons"), QStringLiteral("b"));
        window.AddTab(new PointersTab, QStringLiteral("Pointers"), QStringLiteral("p"));
        window.AddTab(new MotionTab, QStringLiteral("Motion"), QStringLiteral("m"));
        window.show();
        auto* apply = Button(window, QStringLiteral("Apply"));
        QVERIFY(!apply->isEnabled());
        auto const slider = [&](char const* name) {
            for (auto* candidate : window.findChildren<QSlider*>()) {
                if (candidate->accessibleName() == QLatin1String(name))
                    return candidate;
            }
            return static_cast<QSlider*>(nullptr);
        };
        QCOMPARE(slider("Double-click speed")->value(), (900 - 500) / 50);
        QCOMPARE(slider("Speed")->value(), 5);
        slider("Double-click speed")->setValue(2);
        slider("Speed")->setValue(8);
        QVERIFY(apply->isEnabled());
        apply->click();
        QCOMPARE(Settings().GetInt("Mouse", "DoubleClickTime"), 800);
        QCOMPARE(Settings().GetInt("Mouse", "Speed"), 3);
        QCOMPARE(Settings().GetBool("Mouse", "LeftHanded"), false);
        // Qt programs follow.
        QTRY_COMPARE(QApplication::doubleClickInterval(), 800);
        // The pointers are those of the desktop.
        QVERIFY(!LoadPointer(QString::fromStdString(XdgPaths::IconTheme()), QStringLiteral("left_ptr")).isNull());
        QVERIFY(LoadPointer(QStringLiteral("no such theme"), QStringLiteral("left_ptr")).isNull());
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
        window.AddTab(new AppearanceTab(*background), QStringLiteral("Appearance"), QStringLiteral("t"));
        window.show();
        auto* pictures = window.findChild<QListWidget*>();
        QVERIFY(pictures->count() >= 4);
        auto* apply = Button(window, QStringLiteral("Apply"));
        QVERIFY(!apply->isEnabled());

        pictures->setCurrentRow(1);
        apply->click();
        QCOMPARE(QString::fromStdString(Settings().Get("Desktop", "Wallpaper").value_or("")), pictures->item(1)->data(Qt::UserRole).toString());

        // A scheme brings its own color.
        auto settings = Settings();
        settings.Set("Desktop", "Color", "#112233");
        QVERIFY(settings.Save(XdgPaths::SettingsFile()));
        auto* schemes = [&] {
            for (auto* box : window.findChildren<QComboBox*>()) {
                if (box->accessibleName() == QLatin1String("Scheme"))
                    return box;
            }
            return static_cast<QComboBox*>(nullptr);
        }();
        QVERIFY(schemes);
        QVERIFY(schemes->count() >= 2);
        int const classic = schemes->findText(QStringLiteral("Windows Classic"));
        QVERIFY(classic >= 0);
        schemes->setCurrentIndex(classic);
        Q_EMIT schemes->activated(classic);
        apply->click();
        QCOMPARE(Settings().Get("Theme", "Scheme"), "Windows Classic");
        QVERIFY(!Settings().Get("Desktop", "Color"));

        // Changing a part makes a scheme of its own.
        QTRY_COMPARE(schemes->currentText(), QStringLiteral("Windows Classic"));
        auto* items = [&] {
            for (auto* box : window.findChildren<QComboBox*>()) {
                if (box->findData(QStringLiteral("Active Title Bar")) >= 0)
                    return box;
            }
            return static_cast<QComboBox*>(nullptr);
        }();
        QVERIFY(items);
        items->setCurrentIndex(items->findData(QStringLiteral("Active Title Bar")));
        QSpinBox* size = nullptr;
        for (auto* box : window.findChildren<QSpinBox*>()) {
            if (box->isEnabled() && box->value() == 18)
                size = box;
        }
        QVERIFY(size);
        size->setValue(25);
        QCOMPARE(schemes->currentIndex(), -1);
        apply->click();
        QCOMPARE(Settings().Get("Theme", "Scheme"), "Current Settings");
        auto const own = Theme::Load(XdgPaths::DataHome() / "Vitre32/Schemes/Current Settings.ini");
        QVERIFY(own);
        QCOMPARE((*own)[MetricRole::CaptionHeight], 25);
        QCOMPARE((*own)[ColorRole::ActiveTitle].ToString(), std::string("#000080"));
    }

    void changesScreenSaver()
    {
        SettingsWindow window(QStringLiteral("Test"));
        window.AddTab(new ScreenSaverTab, QStringLiteral("Screen Saver"), QStringLiteral("s"));
        window.show();
        auto* minutes = window.findChild<QSpinBox*>();
        QCOMPARE(minutes->value(), 10);
        minutes->setValue(25);
        Button(window, QStringLiteral("Apply"))->click();
        QCOMPARE(Settings().GetInt("ScreenLock", "Minutes"), 25);
        window.findChild<QCheckBox*>()->click();
        QVERIFY(!minutes->isEnabled());
        Button(window, QStringLiteral("Apply"))->click();
        QCOMPARE(Settings().GetInt("ScreenLock", "Minutes"), 0);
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
        choose(QStringLiteral("24-hour"));
        choose(QStringLiteral("12-hour"));
        choose(QStringLiteral("Apply"));
        QCOMPARE(Settings().Get("Taskbar", "ClockFormat"), "h:mm AP");
        choose(QStringLiteral("Show seconds"));
        choose(QStringLiteral("Apply"));
        QCOMPARE(Settings().Get("Taskbar", "ClockFormat"), "h:mm:ss AP");
        choose(QStringLiteral("Defaults"));
        choose(QStringLiteral("Apply"));
        QCOMPARE(Settings().Get("Taskbar", "ClockFormat"), "h:mm AP");
    }

    void changesSecondsOnTheFirstPage()
    {
        GeneralTab general;
        ClockTab clock;
        connect(&general, &GeneralTab::SecondsChosen, &clock, &ClockTab::ShowSeconds);
        connect(&clock, &ClockTab::SecondsShown, &general, &GeneralTab::SetSeconds);
        QCheckBox* box = nullptr;
        for (auto* other : general.findChildren<QCheckBox*>()) {
            if (other->text().remove(QLatin1Char('&')) == QLatin1String("Show seconds"))
                box = other;
        }
        QVERIFY(box);
        for (auto const& [without, with] : { std::pair { "h:mm AP", "h:mm:ss AP" }, { "ddd HH:mm", "ddd HH:mm:ss" } }) {
            ConfigFile settings;
            settings.Set("Taskbar", "ClockFormat", without);
            general.Load(settings);
            clock.Load(settings);
            QVERIFY(!box->isChecked());
            box->click();
            clock.Save(settings);
            QCOMPARE(settings.Get("Taskbar", "ClockFormat"), with);
            QVERIFY(box->isChecked());
            box->click();
            clock.Save(settings);
            QCOMPARE(settings.Get("Taskbar", "ClockFormat"), without);
        }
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

    void readsTheStreamsOfTheMixer()
    {
        auto const streams = Streams::Parse(R"([
            {"index":7,"mute":false,"volume":{"front-left":{"value_percent":"50%"},"front-right":{"value_percent":" 70%"}},
             "properties":{"application.name":"Browser","application.process.id":"12","application.icon_name":"browser"}},
            {"index":9,"mute":true,"volume":{"mono":{"value_percent":"140%"}},
             "properties":{"application.name":"Browser","application.process.id":"12"}},
            {"index":10,"volume":{},"properties":{"application.process.binary":"pw-play"}},
            {"index":11,"mute":true,"volume":{"mono":{"value_percent":"0%"}},"properties":{"application.process.binary":"player"}},
            {"index":"x"}, 3 ])");
        QCOMPARE(streams.size(), 2); // the desktop's own sounds are not among them
        QCOMPARE(streams[0].name, QStringLiteral("Browser"));
        QCOMPARE(streams[0].ids, (QList<int> { 7, 9 }));
        QCOMPARE(streams[0].percent, 100);
        QVERIFY(!streams[0].muted);
        QCOMPARE(streams[1].icon, QStringLiteral("player"));
        QVERIFY(streams[1].muted);
        QVERIFY(Streams::Parse("no json").isEmpty());
    }

    void soundsFollowTheScheme()
    {
        SettingsWindow window(QStringLiteral("Test"));
        window.AddTab(new SoundsTab, QStringLiteral("Sounds"), QStringLiteral("s"));
        QCOMPARE(Sound::CurrentScheme(), std::string("Windows Default"));
        QVERIFY(Sound::FileFor("SystemDefault", Sound::CurrentScheme()));
        QVERIFY(!Sound::FileFor("SystemHand", Sound::CurrentScheme()));
        QVERIFY(!Sound::FileFor("SystemDefault", "../Schemes/x"));
        // Giving one event another sound makes a scheme without a name.
        auto* events = window.findChild<QTreeWidget*>();
        auto const found = events->findItems(QStringLiteral("Critical Stop"), Qt::MatchExactly | Qt::MatchRecursive);
        QCOMPARE(found.size(), 1);
        events->setCurrentItem(found[0]);
        QComboBox* files = nullptr;
        for (auto* box : window.findChildren<QComboBox*>()) {
            if (box->findData(QStringLiteral("Beep.wav")) >= 0)
                files = box;
        }
        QVERIFY(files);
        QCOMPARE(files->currentIndex(), 0);
        files->setCurrentIndex(files->findData(QStringLiteral("Beep.wav")));
        Q_EMIT files->activated(files->currentIndex());
        Button(window, QStringLiteral("Apply"))->click();
        QCOMPARE(Sound::CurrentScheme(), std::string("Current Settings"));
        QVERIFY(Sound::FileFor("SystemHand", Sound::CurrentScheme()));
        QVERIFY(Sound::FileFor("SystemDefault", Sound::CurrentScheme()));
    }

    // A saved scheme had only the events of the list, and that lacked the logon.
    void soundsKeepAllEvents()
    {
        auto const file = XdgPaths::DataHome() / "Vitre32/SoundSchemes/Mine.ini";
        std::filesystem::create_directories(file.parent_path());
        ConfigFile scheme;
        scheme.Set("Sounds", "WindowsLogon", "Beep.wav");
        scheme.Set("Sounds", "MailBeep", "Beep.wav"); // not in the list
        QVERIFY(scheme.Save(file));
        ConfigFile settings;
        settings.Set("Sounds", "Scheme", "Mine");
        SoundsTab tab;
        tab.Load(settings);
        auto* events = tab.findChild<QTreeWidget*>();
        auto const count = [&](QString const& name) { return events->findItems(name, Qt::MatchExactly | Qt::MatchRecursive).size(); };
        QCOMPARE(count(QStringLiteral("Windows Logon")), XdgPaths::IsSince("XP") ? 1 : 0);
        QCOMPARE(count(QStringLiteral("Windows Logoff")), count(QStringLiteral("Windows Logon")));
        events->setCurrentItem(events->findItems(QStringLiteral("Critical Stop"), Qt::MatchExactly | Qt::MatchRecursive).value(0));
        for (auto* box : tab.findChildren<QComboBox*>()) {
            if (auto const index = box->findData(QStringLiteral("Beep.wav")); index >= 0)
                Q_EMIT box->activated(index);
        }
        tab.Save(settings);
        QCOMPARE(settings.Get("Sounds", "Scheme"), "Current Settings");
        for (auto const* event : { "WindowsLogon", "MailBeep", "SystemHand" })
            QVERIFY(Sound::FileFor(event, "Current Settings"));
        std::filesystem::remove(file);
    }

    // Menus of the taskbar were elsewhere after a screen had moved, as the taskbar
    // itself doesn't notice.
    void panelsKnowWhereTheyAre()
    {
        QTRY_COMPARE(QGuiApplication::screens().size(), 2);
        auto* screen = QGuiApplication::screens().constFirst();
        auto const place = [&] { return QRect(screen->geometry().left(), screen->geometry().bottom() + 1 - 28, screen->geometry().width(), 28); };
        QWidget panel;
        panel.setFixedHeight(28);
        panel.resize(screen->size().width(), 28);
        LayerOptions options;
        options.screen = screen;
        options.anchors = Qt::BottomEdge | Qt::LeftEdge | Qt::RightEdge;
        QVERIFY(MakeLayerSurface(panel, options));
        panel.show();
        QTRY_COMPARE(panel.geometry(), place());

        auto const before = screen->geometry().topLeft();
        auto settings = Settings();
        auto const section = "Monitor " + screen->name().toStdString();
        auto const other = "Monitor " + QGuiApplication::screens().at(1)->name().toStdString();
        settings.Set(section, "Position", "1280,720");
        settings.Set(other, "Position", "0,0");
        QVERIFY(settings.Save(XdgPaths::SettingsFile()));
        QTRY_VERIFY(screen->geometry().topLeft() != before);
        QTRY_COMPARE(panel.geometry(), place());
        settings.Remove(section, "Position");
        settings.Remove(other, "Position");
        QVERIFY(settings.Save(XdgPaths::SettingsFile()));
        QTRY_COMPARE(screen->geometry().topLeft(), before);
        QTRY_COMPARE(panel.geometry(), place());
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
