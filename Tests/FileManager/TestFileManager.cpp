// SPDX-License-Identifier: BSD-2-Clause
// Copying and moving files, where mistakes lose data; and the window.
#include "FileModel.h"
#include "FileTable.h"
#include "FileTransfer.h"
#include "MainWindow.h"
#include "PathBar.h"

#include <LibVitre32Shell/IconView.h>
#include <LibVitre32Shell/Launcher.h>
#include <LibVitre32Shell/OpenWithDialog.h>
#include <LibVitre32Shell/Sound.h>
#include <LibVitre32Shell/TrashCan.h>

#include <QAbstractItemView>
#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QDir>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QSignalSpy>
#include <QStatusBar>
#include <QTemporaryDir>
#include <QTest>
#include <QToolBar>

#include <filesystem>
#include <unistd.h>

using namespace Vitre32;
using Answer = FileTransfer::Answer;
using Kind = FileTransfer::Kind;

class TestFileManager final : public QObject {
    Q_OBJECT

    std::unique_ptr<QTemporaryDir> m_dir;
    int m_questions { 0 };

    QString Path(char const* name) const { return m_dir->filePath(QLatin1String(name)); }
    void Write(char const* name, QByteArray const& text) const
    {
        QDir().mkpath(QFileInfo(Path(name)).path());
        QFile file(Path(name));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(text);
    }
    QByteArray Read(char const* name) const
    {
        QFile file(Path(name));
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("<missing>");
    }
    QStringList Run(Kind kind, QList<char const*> const& sources, char const* directory, Answer answer = Answer::Cancel, bool cancel = false)
    {
        QStringList paths;
        for (auto const* source : sources)
            paths << Path(source);
        m_questions = 0;
        FileTransfer transfer(kind, paths, Path(directory),
            { .resolve = [&](QString const&, QString const&, bool) { ++m_questions; return answer; },
                .progress = [](QString const&, qint64, qint64) {},
                .cancelled = [cancel] { return cancel; } });
        transfer.Run();
        return transfer.Errors();
    }

private Q_SLOTS:
    void init()
    {
        m_dir = std::make_unique<QTemporaryDir>();
        QDir().mkpath(Path("target"));
        qputenv("XDG_CONFIG_HOME", Path("config").toUtf8()); // never the user's own settings
    }

    void CopiesTree()
    {
        Write("a/one", "1");
        Write("a/sub/.hidden", "2");
        std::filesystem::create_symlink("/etc", Path("a/link").toStdString());
        QFile::setPermissions(Path("a/one"), QFile::ReadOwner | QFile::ExeOwner);
        QCOMPARE(Run(Kind::Copy, { "a" }, "target"), QStringList());
        QCOMPARE(Read("target/a/one"), "1");
        QCOMPARE(Read("target/a/sub/.hidden"), "2");
        QVERIFY(QFileInfo(Path("target/a/one")).isExecutable());
        QVERIFY(!QFileInfo(Path("target/a/one")).isWritable() || ::getuid() == 0);
        QCOMPARE(QFileInfo(Path("target/a/link")).symLinkTarget(), QStringLiteral("/etc"));
        QCOMPARE(Read("a/one"), "1");
    }

    void NeverReplacesUnasked()
    {
        Write("f", "new");
        Write("target/f", "old");
        for (auto const kind : { Kind::Copy, Kind::Move }) {
            Run(kind, { "f" }, "target", Answer::Skip);
            QCOMPARE(m_questions, 1);
            QCOMPARE(Read("target/f"), "old");
            QCOMPARE(Read("f"), "new");
        }
        QCOMPARE(Run(Kind::Copy, { "f" }, "target", Answer::Replace), QStringList());
        QCOMPARE(Read("target/f"), "new");
        // No temporary files stay behind.
        QCOMPARE(QDir(Path("target")).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot), QStringList { "f" });
    }

    void CopyBesideOriginalGetsNewName()
    {
        Write("f.txt", "x");
        Run(Kind::Copy, { "f.txt" }, ".");
        Run(Kind::Copy, { "f.txt" }, ".");
        QCOMPARE(Read("f (2).txt"), "x");
        QCOMPARE(Read("f (3).txt"), "x");
        QCOMPARE(m_questions, 0);
        QCOMPARE(UniqueName(m_dir->path(), QStringLiteral(".profile")), QStringLiteral(".profile"));
    }

    void SameFileSurvives()
    {
        Write("f", "x");
        QCOMPARE(Run(Kind::Move, { "f" }, "."), QStringList());
        QCOMPARE(Read("f"), "x");
        std::filesystem::create_hard_link(Path("f").toStdString(), Path("target/f").toStdString());
        QCOMPARE(Run(Kind::Move, { "f" }, "target", Answer::Replace).size(), 1);
        QCOMPARE(Read("f"), "x");
        QCOMPARE(Read("target/f"), "x");
    }

    void NotIntoItself()
    {
        Write("a/sub/f", "x");
        for (auto const kind : { Kind::Copy, Kind::Move }) {
            QCOMPARE(Run(kind, { "a" }, "a/sub").size(), 1);
            QCOMPARE(Run(kind, { "a" }, "a").size(), 1);
        }
        QCOMPARE(Read("a/sub/f"), "x");
        // A similar name is no obstacle.
        QDir().mkpath(Path("ab"));
        QCOMPARE(Run(Kind::Copy, { "a" }, "ab"), QStringList());
    }

    void MergingMoveKeepsWhatWasSkipped()
    {
        Write("a/same", "new");
        Write("a/other", "o");
        Write("target/a/same", "old");
        int calls = 0;
        FileTransfer transfer(Kind::Move, { Path("a") }, Path("target"),
            { .resolve = [&](QString const&, QString const&, bool directories) { ++calls; return directories ? Answer::Replace : Answer::Skip; },
                .progress = [](QString const&, qint64, qint64) {},
                .cancelled = [] { return false; } });
        transfer.Run();
        QCOMPARE(calls, 2);
        QCOMPARE(Read("target/a/other"), "o");
        QCOMPARE(Read("target/a/same"), "old");
        QCOMPARE(Read("a/same"), "new");
        QVERIFY(!QFile::exists(Path("a/other")));
    }

    void DifferentKindsAreNotReplaced()
    {
        Write("a", "file");
        Write("target/a/f", "x");
        QCOMPARE(Run(Kind::Copy, { "a" }, "target", Answer::Replace).size(), 1);
        QCOMPARE(Read("target/a/f"), "x");
    }

    void DeletingKeepsLinkTargets()
    {
        Write("precious/f", "x");
        QDir().mkpath(Path("a"));
        std::filesystem::create_symlink(Path("precious").toStdString(), Path("a/link").toStdString());
        std::filesystem::create_symlink(Path("precious").toStdString(), Path("link").toStdString());
        QCOMPARE(Run(Kind::Delete, { "a", "link" }, "."), QStringList());
        QVERIFY(!QFileInfo(Path("a")).exists() && !QFileInfo(Path("link")).isSymLink());
        QCOMPARE(Read("precious/f"), "x");
    }

    void CancellingLeavesNothingBehind()
    {
        Write("f", QByteArray(100000, 'x'));
        Run(Kind::Move, { "f" }, "target", Answer::Cancel, true);
        QCOMPARE(QFileInfo(Path("f")).size(), 100000);
        QVERIFY(QDir(Path("target")).isEmpty(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot));
    }

    void dragsBetweenIconsToSelect()
    {
        for (auto const* name : { "marked/a", "marked/b", "marked/c" })
            Write(name, "");
        MainWindow window(Path("marked"));
        window.setAttribute(Qt::WA_DeleteOnClose, false);
        window.show();
        auto* view = window.findChild<IconView*>();
        QTRY_COMPARE(view->model()->rowCount(view->rootIndex()), 3);
        auto const cell = [&](int row) { return view->visualRect(view->model()->index(row, 0, view->rootIndex())); };
        QTRY_VERIFY(cell(2).x() > cell(1).x());
        // The corner of a cell is empty.
        QVERIFY(view->indexAt(cell(0).center() - QPoint(0, 15)).isValid());
        QVERIFY(!view->indexAt(cell(0).topLeft() + QPoint(4, 30)).isValid());
        auto* viewport = view->viewport();
        QTest::mousePress(viewport, Qt::LeftButton, {}, cell(0).topLeft() + QPoint(4, 4));
        QTest::mouseMove(viewport, cell(1).center());
        QTest::mouseMove(viewport, cell(1).center() + QPoint(5, 5));
        QCOMPARE(view->selectionModel()->selectedIndexes().size(), 2);
        QTest::mouseMove(viewport, cell(2).center());
        QCOMPARE(view->selectionModel()->selectedIndexes().size(), 3);
        QTest::mouseRelease(viewport, Qt::LeftButton, {}, cell(2).center());

        auto const trigger = [&](QString const& text) {
            for (auto* action : window.actions()) {
                if (action->text().remove(QLatin1Char('&')) == text)
                    action->trigger();
            }
        };
        trigger(QStringLiteral("Copy as Path"));
        QCOMPARE(QApplication::clipboard()->text().split(QLatin1Char('\n')).size(), 3);
        QVERIFY(QApplication::clipboard()->text().startsWith(Path("marked/")));
        view->clearSelection();
        trigger(QStringLiteral("Copy as Path"));
        QCOMPARE(QApplication::clipboard()->text(), Path("marked"));
    }

    void showsDetailsLikeSerenityOS()
    {
        Write("details/.hidden", QByteArray(176, 'x'));
        Write("details/file", QByteArray(9830, 'x'));
        QFile::setPermissions(Path("details/file"), QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadGroup);
        QVERIFY(QFile::link(QStringLiteral("/nonexistent"), Path("details/broken")));
        Write("config/Vitre32/Settings.ini", "[FileManager]\nView=1\nShowDotfiles=true\nShowToolbar=false\n");
        MainWindow window(Path("details"));
        window.setAttribute(Qt::WA_DeleteOnClose, false);
        window.show();
        auto* table = window.findChild<FileTable*>();
        QVERIFY(table->isVisible());
        QTRY_COMPARE(table->model()->rowCount(table->rootIndex()), 3);
        QTRY_VERIFY(!window.findChild<QToolBar*>(QStringLiteral("tools"))->isVisible());
        QStringList titles;
        for (int column = 0; column < table->model()->columnCount(); ++column)
            titles << table->model()->headerData(column, Qt::Horizontal).toString();
        QCOMPARE(titles.join(QLatin1Char(' ')), QStringLiteral("Name Size User Group Mode Modified"));
        auto const text = [&](char const* name, int column) {
            for (int row = 0; row < 3; ++row) {
                if (auto const index = table->model()->index(row, 0, table->rootIndex()); index.data().toString() == QLatin1String(name))
                    return index.siblingAtColumn(column).data().toString();
            }
            return QString();
        };
        QCOMPARE(text(".hidden", FileModel::Size), QStringLiteral("176 B"));
        QCOMPARE(text("file", FileModel::Size), QStringLiteral("9.6 KiB"));
        QCOMPARE(text("file", FileModel::Mode), QStringLiteral("-rw-r-----"));
        QCOMPARE(text("broken", FileModel::Mode), QStringLiteral("lrwxrwxrwx"));
        QCOMPARE(text("broken", FileModel::Size), QStringLiteral("12 B"));
        QCOMPARE(QDateTime::fromString(text("file", FileModel::Modified), QStringLiteral("yyyy-MM-dd HH:mm:ss")).date(), QFileInfo(Path("details/file")).lastModified().date());
        // Wide enough for everything
        QTRY_VERIFY(table->columnWidth(FileModel::Modified) >= table->fontMetrics().horizontalAdvance(text("file", FileModel::Modified)));

        // The icon of a dotfile is half transparent.
        auto const opacity = [&](char const* name) {
            int most = 0;
            for (int row = 0; row < 3; ++row) {
                auto const index = table->model()->index(row, 0, table->rootIndex());
                if (index.data().toString() != QLatin1String(name))
                    continue;
                auto const image = index.data(Qt::DecorationRole).value<QIcon>().pixmap(16, 16).toImage();
                for (int y = 0; y < image.height(); ++y) {
                    for (int x = 0; x < image.width(); ++x)
                        most = std::max(most, image.pixelColor(x, y).alpha());
                }
            }
            return most;
        };
        QCOMPARE(opacity("file"), 255);
        QVERIFY(std::abs(opacity(".hidden") - 128) <= 1);
    }

    void showsTheFullAddress()
    {
        PathBar bar;
        bar.SetPath(QStringLiteral("/usr/share"));
        bar.show();
        auto* edit = bar.findChild<QLineEdit*>();
        QVERIFY(!edit->isVisible());
        bar.SetAlwaysText(true);
        QVERIFY(edit->isVisible());
        QCOMPARE(edit->text(), QStringLiteral("/usr/share"));
        bar.SetPath(QStringLiteral("/usr"));
        QVERIFY(edit->isVisible());
        QCOMPARE(edit->text(), QStringLiteral("/usr"));
        QSignalSpy spy(&bar, &PathBar::Chosen);
        edit->setText(QStringLiteral("share"));
        QTest::keyClick(edit, Qt::Key_Return);
        QCOMPARE(spy.value(0).value(0).toString(), QStringLiteral("/usr/share"));
    }

    void beepsWithoutAskingForMuch()
    {
        // Stands in for the sound system's player.
        Write("bin/pw-play", "#!/bin/sh\necho \"$1\" >> \"$BEEPS\"\n");
        QVERIFY(QFile::setPermissions(Path("bin/pw-play"), QFileDevice::ReadOwner | QFileDevice::ExeOwner));
        auto const before = qgetenv("PATH");
        qputenv("PATH", Path("bin").toUtf8());
        qputenv("BEEPS", Path("beeps").toUtf8());
        for (int i = 0; i < 5; ++i)
            Beep(); // too many at once
        QTRY_VERIFY(Read("beeps").endsWith("Beep.wav\n"));
        QTest::qWait(100);
        QCOMPARE(Read("beeps").count('\n'), 1);
        qputenv("PATH", before);
    }

    void trashCanRestoresAndDeletes()
    {
        qputenv("XDG_DATA_HOME", Path("data").toUtf8()); // never the user's own trash
        QVERIFY(QDir().mkpath(Path("data")));
        auto const mine = [&] {
            QList<TrashCan::Item> items;
            for (auto const& item : TrashCan::Items()) {
                if (item.path.startsWith(Path("data")))
                    items << item;
            }
            return items;
        };
        Write("a b%.txt", "one");
        Write("folder/inside", "two");
        QVERIFY(QFile::link(Path("target"), Path("link")));
        Write("target/kept", "three");
        for (auto const* name : { "a b%.txt", "folder", "link" })
            QVERIFY(QFile::moveToTrash(Path(name)));
        QCOMPARE(mine().size(), 3);
        for (auto const& item : mine()) {
            QVERIFY(item.deleted.isValid());
            if (item.original == Path("a b%.txt")) {
                // Not over a new file of that name.
                Write("a b%.txt", "new");
                QVERIFY(!TrashCan::Restore(item).isEmpty());
                QCOMPARE(Read("a b%.txt"), "new");
                QVERIFY(QFile::remove(Path("a b%.txt")));
                QCOMPARE(TrashCan::Restore(item), QString());
                QCOMPARE(Read("a b%.txt"), "one");
            } else {
                QCOMPARE(TrashCan::Delete(item), QString());
            }
        }
        QCOMPARE(mine().size(), 0);
        QVERIFY(!QFileInfo::exists(Path("folder")));
        QCOMPARE(Read("target/kept"), "three"); // what the link pointed to
        QVERIFY(QDir(Path("data/Trash/info")).isEmpty());
        qunsetenv("XDG_DATA_HOME");
    }

    void choosesProgramsForFiles()
    {
        for (auto const* name : { "XDG_DATA_HOME", "XDG_DATA_DIRS", "XDG_CONFIG_HOME", "XDG_CONFIG_DIRS" })
            qputenv(name, Path(name).toUtf8());
        QVERIFY(QDir().mkpath(Path("XDG_DATA_DIRS")));
        QVERIFY(QFile::link(QStringLiteral("/usr/share/mime"), Path("XDG_DATA_DIRS/mime"))); // Qt has no types of its own
        Write("XDG_DATA_HOME/applications/one.desktop", "[Desktop Entry]\nType=Application\nName=One\nExec=true %f\nMimeType=image/png;\n");
        Write("XDG_DATA_HOME/applications/two.desktop", "[Desktop Entry]\nType=Application\nName=Two\nExec=true %f\nMimeType=image/png;\n");
        Write("XDG_DATA_HOME/applications/other.desktop", "[Desktop Entry]\nType=Application\nName=Other\nExec=true\n");
        Write("picture.png", "\x89PNG\r\n\x1a\n");
        QFileInfo const file(Path("picture.png"));
        Launcher launcher;
        QCOMPARE(launcher.ProgramsFor(file).size(), 2);
        QVERIFY(!launcher.DefaultFor(file));
        Write("XDG_DATA_HOME/applications/mimeapps.list", "[Default Applications]\nimage/png=missing.desktop;one.desktop;\n");
        QCOMPARE(launcher.DefaultFor(file)->name, "One");
        // The user's own choice counts more.
        QVERIFY(Launcher::SetDefault(QStringLiteral("image/png"), QStringLiteral("two.desktop")));
        QCOMPARE(launcher.DefaultFor(file)->name, "Two");

        OpenWithDialog dialog(file.fileName(), launcher.ProgramsFor(file), launcher.Entries());
        dialog.Select(QStringLiteral("two.desktop"));
        QCOMPARE(dialog.Chosen(), QStringLiteral("two.desktop"));
        dialog.Select(QStringLiteral("other.desktop"));
        QCOMPARE(dialog.Chosen(), QStringLiteral("two.desktop")); // not shown
        dialog.SetSuitable({});
        QCOMPARE(dialog.Chosen(), QString());
        for (auto const* name : { "XDG_DATA_HOME", "XDG_DATA_DIRS", "XDG_CONFIG_DIRS" })
            qunsetenv(name);
    }

    void SideButtonsGoBackAndForward()
    {
        Write("s/one/two/f", "x");
        auto* window = new MainWindow(Path("s"));
        window->show();
        auto const isAt = [&](char const* end) { return window->windowTitle().endsWith(QLatin1String(end) + QStringLiteral(" - File Manager")); };
        QVERIFY(isAt("/s"));
        auto const go = [&](char const* where) {
            for (auto* action : window->findChildren<QAction*>()) {
                if (action->text().remove(QLatin1Char('&')) == QLatin1String(where))
                    action->trigger();
            }
        };
        go("Open Parent Directory");
        go("Up");
        QVERIFY(!isAt("/s"));
        auto* view = window->findChild<QAbstractItemView*>();
        QVERIFY(view);
        QTest::mouseClick(view->viewport(), Qt::BackButton);
        QVERIFY(isAt("/s"));
        QTest::mouseClick(view->viewport(), Qt::BackButton); // there is nothing before
        QVERIFY(isAt("/s"));
        QTest::mouseClick(window->statusBar(), Qt::ForwardButton);
        QVERIFY(!isAt("/s"));
        window->close();
    }

    void WindowShowsAndCreatesFiles()
    {
        Write("w/sub/f", "x");
        Write("w/b", "12345");
        auto* window = new MainWindow(Path("w"));
        window->show();
        auto* status = window->statusBar()->findChild<QLabel*>();
        QTRY_VERIFY(status->text().startsWith(QStringLiteral("2 items (")));
        QVERIFY(window->windowTitle().endsWith(QLatin1String("/w - File Manager")));

        for (auto* action : window->findChildren<QAction*>()) {
            if (action->text() == QLatin1String("New &Directory"))
                action->trigger();
        }
        // Its name can be typed at once.
        QTRY_VERIFY(QFileInfo(Path("w/New Directory")).isDir());
        QTRY_VERIFY(QApplication::focusWidget() && QApplication::focusWidget()->inherits("QLineEdit"));
        QTest::keyClicks(QApplication::focusWidget(), QStringLiteral("Mine"));
        QTest::keyClick(QApplication::focusWidget(), Qt::Key_Return);
        QTRY_VERIFY(QFileInfo(Path("w/Mine")).isDir());

        // If the directory goes away, the window goes to the one above.
        QVERIFY(QDir(Path("w")).removeRecursively());
        QTRY_VERIFY(!window->windowTitle().contains(QLatin1String("/w -")));
        window->close();
    }
};

QTEST_MAIN(TestFileManager)
#include "TestFileManager.moc"
