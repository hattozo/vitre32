// SPDX-License-Identifier: BSD-2-Clause
// Copying and moving files, where mistakes lose data; and the window.
#include <LibVitreExplorer/DialogFrame.h>
#include <LibVitreExplorer/Favorites.h>
#include <LibVitreExplorer/FileTable.h>
#include <LibVitreExplorer/VistaViews.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <QStandardItemModel>
#include <LibVitreExplorer/LibraryBar.h>
#include <LibVitreShell/FileDialog.h>
#include <LibVitreShell/ProgramAliases.h>
#include <LibVitreShell/Usage.h>
#include <LibVitreShell/FileModel.h>
#include "InfoPanel.h"
#include "FileTable.h"
#include "GroupedFiles.h"
#include "FileOperation.h"
#include "FileTiles.h"
#include "TaskPane.h"
#include "FileTransfer.h"
#include "MainWindow.h"
#include "UndoHistory.h"
#include <LibVitreShell/PermanentMounts.h>
#include <LibVitreShell/UnmountedDrives.h>
#include "AddressBar.h"
#include "ArchiveOperation.h"
#include "DiscImage.h"
#include "PropertiesDialog.h"
#include "FolderTree.h"
#include "SearchWindow.h"
#include "ControlPages.h"
#include "SearchResults.h"
#include "VistaBars.h"
#include "VistaDialogs.h"
#include "VistaViews.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/IconDelegate.h>
#include <LibVitreShell/IconView.h>
#include <LibVitreShell/Launcher.h>
#include <LibVitreShell/Libraries.h>
#include <LibVitreShell/Places.h>
#include <LibVitreShell/SettingsTasks.h>
#include <LibVitreWayland/OnlyOne.h>
#include <LibVitreShell/OpenWithDialog.h>
#include <LibVitreShell/MissingParts.h>
#include <LibVitreShell/ProgramFile.h>
#include <LibVitreShell/RootFiles.h>
#include <LibVitreCore/Sound.h>
#include <LibVitreShell/TrashCan.h>

#include <QFileSystemModel>
#include <QPointer>
#include <QTabBar>
#include <QAbstractItemView>
#include <QAction>
#include <QCheckBox>
#include <QPushButton>
#include <QApplication>
#include <QClipboard>
#include <QDir>
#include <QInputDialog>
#include <QMessageBox>
#include <QProcess>
#include <QStandardPaths>
#include <QLabel>
#include <QLineEdit>
#include <QHeaderView>
#include <QListView>
#include <QMenu>
#include <QMenuBar>
#include <QMimeData>
#include <QMimeDatabase>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QStatusBar>
#include <QTemporaryDir>
#include <QDataStream>
#include <QPainter>
#include <QTest>
#include <QTimer>
#include <QScopeGuard>
#include <QStackedWidget>
#include <QTreeView>
#include <QToolBar>
#include <QLayout>
#include <QTreeWidget>

#include <atomic>
#include <filesystem>
#include <thread>
#include <sys/stat.h>
#include <unistd.h>

using namespace Vitre;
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
        // Nor the windows that the user has open, which OnlyOne finds there
        QDir().mkpath(Path("runtime"));
        QFile::setPermissions(Path("runtime"), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        qputenv("XDG_RUNTIME_DIR", Path("runtime").toUtf8());
        // Some cases change this one. Without it, the next would see the user's files.
        static auto const s_data = qgetenv("XDG_DATA_HOME");
        qputenv("XDG_DATA_HOME", s_data.isEmpty() ? Path("data").toUtf8() : s_data);
        // Windows Vista needs an import. TestFileManagerVista names a made-up one.
        if (auto const import = qgetenv("VITRE_TEST_IMPORT"); !import.isEmpty()) {
            qputenv("XDG_DATA_DIRS", import + ":/usr/share");
            Write("config/Vitre32/Settings.ini", "[Shell]\nEdition=" + qEnvironmentVariable("VITRE_TEST_EDITION", QStringLiteral("Vista")).toUtf8() + "\n[FileManager]\nView=0\n"); // icons, also in Windows XP
            UseExplorerDialogs();
        }
    }

    void KeepsBoth()
    {
        Write("a.txt", "new");
        Write("target/a.txt", "old");
        Write("folder/b.txt", "new");
        Write("target/folder/b.txt", "old");
        QCOMPARE(Run(Kind::Copy, { "a.txt" }, "target", Answer::KeepBoth), QStringList());
        QCOMPARE(m_questions, 1);
        QCOMPARE(Read("target/a.txt"), QByteArray("old"));
        QCOMPARE(Read("target/a (2).txt"), QByteArray("new"));
        // The next one gets another name, and what it was called can be undone.
        FileTransfer again(Kind::Move, { Path("a.txt") }, Path("target"),
            { .resolve = [](QString const&, QString const&, bool) { return Answer::KeepBoth; }, .progress = [](QString const&, qint64, qint64) {}, .cancelled = [] { return false; } });
        again.Run();
        QCOMPARE(again.Results().size(), 1);
        QCOMPARE(again.Results().first().second, QFileInfo(Path("target")).canonicalFilePath() + QStringLiteral("/a (3).txt"));
        QVERIFY(!QFile::exists(Path("a.txt")));
        // Within a folder that is merged
        FileTransfer merge(Kind::Copy, { Path("folder") }, Path("target"),
            { .resolve = [](QString const&, QString const&, bool directories) { return directories ? Answer::Replace : Answer::KeepBoth; }, .progress = [](QString const&, qint64, qint64) {}, .cancelled = [] { return false; } });
        merge.Run();
        QCOMPARE(merge.Errors(), QStringList());
        QCOMPARE(Read("target/folder/b.txt"), QByteArray("old"));
        QCOMPARE(Read("target/folder/b (2).txt"), QByteArray("new"));
        QVERIFY(merge.Results().isEmpty());
    }

    void CountsItems()
    {
        Write("many/a", "1");
        Write("many/deep/b", "22");
        Write("c", "333");
        qint64 done = 0;
        qint64 total = 0;
        qint64 bytes = 0;
        FileTransfer transfer(Kind::Copy, { Path("many"), Path("c") }, Path("target"),
            { .resolve = [](QString const&, QString const&, bool) { return Answer::Cancel; }, .progress = [&](QString const&, qint64, qint64 all) { bytes = all; }, .cancelled = [] { return false; },
                .items = [&](FileTransfer::Items const& now) { done = now.done; total = now.total; } });
        transfer.Run();
        QCOMPARE(transfer.Errors(), QStringList());
        QCOMPARE(total, 5); // two folders and three files
        QCOMPARE(done, 5);
        QCOMPARE(bytes, 6);
    }

    void RemovesWithoutFollowingLinks()
    {
        Write("outside/kept", "1");
        Write("rubbish/a", "1");
        Write("rubbish/deep/b", "2");
        QVERIFY(QFile::link(Path("outside"), Path("rubbish/link")));
        QVERIFY(QFile::link(Path("nowhere"), Path("rubbish/broken")));
        QStringList seen;
        auto const all = [&](QString const& file) {
            seen << file;
            return true;
        };
        int stops = 2;
        QCOMPARE(FileTransfer::Remove(Path("rubbish"), [&](QString const&) { return stops-- > 0; }), QString());
        QVERIFY(QFile::exists(Path("rubbish"))); // it was told to stop
        QCOMPARE(FileTransfer::Remove(Path("rubbish"), all), QString());
        QVERIFY(seen.size() >= 5 && !QFile::exists(Path("rubbish")));
        QVERIFY(QFile::exists(Path("outside/kept")));
        QVERIFY(QFile::link(Path("outside"), Path("link")));
        QCOMPARE(FileTransfer::Remove(Path("link"), all), QString());
        QVERIFY(QFile::exists(Path("outside/kept")) && !QFileInfo(Path("link")).isSymLink());
        QCOMPARE(FileTransfer::Remove(Path("gone"), all), QString());
        QVERIFY(!FileTransfer::Remove(Path("gone/too"), all).isEmpty());
    }

    void CountsConflicts()
    {
        Write("from/a", "1");
        Write("from/b", "2");
        Write("from/deep/c", "3");
        Write("target/from/a", "x");
        Write("target/from/deep/c", "x");
        Write("single", "4");
        Write("target/single", "x");
        FileTransfer::Items items;
        qint64 conflicts = -1;
        FileTransfer transfer(Kind::Copy, { Path("from"), Path("single") }, Path("target"),
            { .resolve = [&](QString const&, QString const&, bool directories) {
                 conflicts = conflicts < 0 ? items.conflicts : conflicts; // known before the first question
                 return directories ? Answer::Replace : Answer::Skip; },
                .progress = [](QString const&, qint64, qint64) {}, .cancelled = [] { return false; }, .items = [&](FileTransfer::Items const& now) { items = now; } });
        transfer.Run();
        QCOMPARE(conflicts, 3);
        QCOMPARE(items.bytes, 4);
        QCOMPARE(Read("target/from/b"), QByteArray("2"));
        QCOMPARE(Read("target/from/a"), QByteArray("x"));
    }

    // Made up here, as the real ones belong to Microsoft: a red square that a sprite moves
    // to the right, and that is gone in the third frame.
    void PlaysFilms()
    {
        QByteArray film;
        QDataStream out(&film, QIODevice::WriteOnly);
        out.setByteOrder(QDataStream::LittleEndian);
        out.setFloatingPointPrecision(QDataStream::SinglePrecision);
        auto const u8 = [&](auto... values) { (void(out << quint8(values)), ...); };
        auto const u16 = [&](auto... values) { (void(out << quint16(values)), ...); };
        auto const u32 = [&](auto... values) { (void(out << quint32(values)), ...); };
        auto const f = [&](auto... values) { (void(out << float(values)), ...); };
        u32(0, 0, 8000, 800);
        double const rate = 24;
        film.append(reinterpret_cast<char const*>(&rate), 8);
        out.device()->seek(film.size());
        u32(8); // tags
        u32(9, 0xff000000u);
        u32(32); // a shape: a square of 20 pixels with one color
        u16(1);
        u32(0, 1, 0);
        u8(255, 0, 0, 255);
        u32(1, 5);
        for (auto const& [x, y, type] : { std::tuple { 0, 0, 0 }, { 400, 0, 1 }, { 400, 400, 1 }, { 0, 400, 1 }, { 0, 0, 1 } }) {
            f(x, y);
            u8(type);
        }
        u32(3, 1, 0, 0, 0xffffffffu, 2, 0);
        u32(39); // a sprite of two frames
        u16(2);
        u32(3);
        auto const place = [&](bool isNew, int id, int x) {
            u32(26);
            u8(0, 0, 1, isNew, !isNew);
            u16(1, isNew ? id : 0xffff, 0xffff);
            f(1, 0, 0, 1, x, 0);
        };
        place(true, 1, 0);
        u32(1);
        place(false, 0, 2000);
        place(true, 2, 1000);
        u32(1, 1, 28);
        u16(1);
        u32(1);
        auto const good = HeaderFilm::Parse(film);
        QVERIFY(good);
        QCOMPARE(good->Frames(), 3);
        FilmPlayer player(good);
        auto const redAt = [&](qint64 frame) {
            player.GoTo(frame);
            QImage image(400, 40, QImage::Format_RGB32);
            image.fill(Qt::black);
            QPainter painter(&image);
            player.Paint(painter);
            painter.end();
            for (int x = 0; x < 400; ++x) {
                if (image.pixelColor(x, 10) == QColor(255, 0, 0))
                    return x;
            }
            return -1;
        };
        QCOMPARE(redAt(0), 50);
        QCOMPARE(redAt(1), 150);
        QCOMPARE(redAt(2), -1);
        QCOMPARE(redAt(3), 50); // again
        // Whatever is cut off or changed, it neither crashes nor takes forever.
        for (qsizetype size = 0; size < film.size(); ++size)
            QVERIFY(!HeaderFilm::Parse(film.left(size)));
        for (qsizetype at = 24; at < film.size(); ++at) {
            for (char const value : { '\xff', '\x7f', '\x01' }) {
                auto broken = film;
                broken[at] = value;
                if (auto const parsed = HeaderFilm::Parse(broken)) {
                    FilmPlayer other(parsed);
                    QImage image(400, 40, QImage::Format_RGB32);
                    QPainter painter(&image);
                    other.GoTo(5);
                    other.Paint(painter);
                }
            }
        }
    }

    void TellsTheTime()
    {
        QCOMPARE(TransferDialog::Duration(1), QStringLiteral("1 Second"));
        QCOMPARE(TransferDialog::Duration(5), QStringLiteral("5 Seconds"));
        QCOMPARE(TransferDialog::Duration(43), QStringLiteral("45 Seconds"));
        QCOMPARE(TransferDialog::Duration(59), QStringLiteral("1 Minute and 0 Seconds"));
        QCOMPARE(TransferDialog::Duration(100), QStringLiteral("1 Minute and 40 Seconds"));
        QCOMPARE(TransferDialog::Duration(600), QStringLiteral("10 Minutes and 0 Seconds"));
        QCOMPARE(TransferDialog::Duration(2 * 3600 + 20 * 60), QStringLiteral("2 Hours and 20 Minutes"));
    }

    void AsksAboutConflicts()
    {
        Write("a.txt", "new");
        Write("target/a.txt", "old");
        auto const press = [&](QList<Qt::Key> const& keys) {
            ConflictDialog dialog(Kind::Copy, Path("a.txt"), Path("target/a.txt"), 2);
            dialog.show();
            dialog.grab(); // must be able to paint without a visual style
            for (auto const key : keys)
                QTest::keyClick(&dialog, key);
            return dialog.Answer();
        };
        QCOMPARE(press({ Qt::Key_Escape }), Answer::Cancel);
        QCOMPARE(press({ Qt::Key_Down, Qt::Key_Return }), Answer::Replace);
        QCOMPARE(press({ Qt::Key_Down, Qt::Key_Down, Qt::Key_Return }), Answer::Skip);
        QCOMPARE(press({ Qt::Key_Up, Qt::Key_Up, Qt::Key_Return }), Answer::KeepBoth);
    }

    void ShowsControlPages()
    {
        Launcher launcher;
        ControlPages pages(launcher);
        pages.resize(784, 500);
        pages.show();
        QSignalSpy chosen(&pages, &ControlPages::Chosen);
        QStringList all { {}, QStringLiteral("Personalization"), QStringLiteral("SystemInformation"), QStringLiteral("NetworkCenter") };
        for (auto const& category : ControlPages::Categories())
            all << category.id;
        for (auto const& page : all) {
            QVERIFY(ControlPages::Exists(page));
            pages.SetPage(page);
            QVERIFY(!pages.grab().isNull());
        }
        QVERIFY(!ControlPages::Exists(QStringLiteral("nonsense")));
        // The first category of the home
        pages.SetPage({});
        QTest::mouseClick(pages.viewport(), Qt::LeftButton, {}, { 300, 32 });
        QCOMPARE(chosen.size(), 1);
        QCOMPARE(chosen.first().first().toString(), QStringLiteral("system"));
    }

    void VistaWindow()
    {
        if (!HasVistaExplorer()) {
            QVERIFY(!qEnvironmentVariableIsSet("VITRE_TEST_IMPORT") || XdgPaths::Edition() == "XP"); // that would skip all of it, unnoticed
            QSKIP("only with a style of Windows Vista");
        }
        Write("place/inner/file.txt", "1");
        MainWindow window(Path("place"));
        window.setAttribute(Qt::WA_DeleteOnClose, false);
        window.show();
        QVERIFY(QTest::qWaitForWindowActive(&window));
        auto* address = window.findChild<BreadcrumbBar*>();
        auto* commands = window.findChild<CommandBar*>();
        QVERIFY(address && commands && window.findChild<DetailsPane*>()->isVisible());
        QVERIFY(!window.grab().isNull());
        // A folder of the address
        Q_EMIT address->Chosen(Path("place/inner"));
        QCOMPARE(window.windowTitle(), QStringLiteral("inner"));
        QTest::keyClick(&window, Qt::Key_Up, Qt::AltModifier);
        QCOMPARE(window.windowTitle(), QStringLiteral("place"));
        // Alt alone shows the menu bar, and hides it again.
        auto const isMenuShown = [&] {
            auto const bars = window.findChildren<QMenuBar*>();
            return std::any_of(bars.begin(), bars.end(), [](auto const* bar) { return bar->isVisible(); });
        };
        QVERIFY(!isMenuShown());
        QTest::keyClick(&window, Qt::Key_Alt);
        QVERIFY(isMenuShown());
        QTest::keyClick(&window, Qt::Key_Alt);
        QVERIFY(!isMenuShown());
        QTest::keyClick(&window, Qt::Key_Alt);
        QTest::keyClick(&window, Qt::Key_Escape);
        QVERIFY(!isMenuShown());
        // Everything moves at once: nothing may be drawn with a gap where the menu was.
        struct Watcher final : QObject {
            QWidget* below { nullptr };
            QList<int> places;
            bool eventFilter(QObject* object, QEvent* event) override
            {
                if (object == below->window() && event->type() == QEvent::UpdateRequest)
                    places << below->mapTo(below->window(), QPoint()).y();
                return false;
            }
        } watcher;
        watcher.below = commands;
        QCoreApplication::processEvents();
        int const usual = commands->mapTo(&window, QPoint()).y();
        QTest::keyClick(&window, Qt::Key_Alt);
        QCoreApplication::processEvents();
        QVERIFY(commands->mapTo(&window, QPoint()).y() > usual);
        window.installEventFilter(&watcher);
        QTest::keyClick(&window, Qt::Key_Alt);
        QTRY_VERIFY(!watcher.places.isEmpty());
        QCOMPARE(watcher.places, QList<int>(watcher.places.size(), usual));
        window.removeEventFilter(&watcher);
        // The Control Panel has neither commands nor folders, and going back leads
        // through its pages.
        Q_EMIT address->Chosen(ControlPlace);
        QVERIFY(!commands->isVisible());
        Q_EMIT window.findChild<ControlPages*>()->Chosen(QStringLiteral("SystemInformation"));
        QCOMPARE(window.windowTitle(), QStringLiteral("System"));
        QTest::keyClick(&window, Qt::Key_Left, Qt::AltModifier);
        QCOMPARE(window.windowTitle(), QStringLiteral("Control Panel"));
        QTest::keyClick(&window, Qt::Key_Left, Qt::AltModifier);
        QCOMPARE(window.windowTitle(), QStringLiteral("place"));
        QVERIFY(commands->isVisible());
        // The classic view has the programs themselves.
        Q_EMIT window.findChild<ControlPages*>()->ClassicViewWanted();
        auto const views = window.findChildren<VistaIcons*>();
        QVERIFY(std::any_of(views.begin(), views.end(), [](auto const* view) { return view->isVisible(); }));
        Q_EMIT address->Chosen(Path("place"));
        for (auto const& place : { ComputerPlace, TrashPlace }) {
            Q_EMIT address->Chosen(place);
            QVERIFY(!window.grab().isNull());
        }
    }

    // What the Search Companion of Windows XP asks for
    void SearchByCriteria()
    {
        Write("place/Holiday.jpg", "12345678");
        Write("place/deep/holiday two.PNG", "1");
        Write("place/deep/notes.txt", "Buy a Bone for the dog");
        Write("place/.hidden/holiday.jpg", "1");
        auto const find = [&](SearchCriteria criteria) {
            criteria.directories = { Path("place") };
            SearchResults results;
            results.Start(criteria);
            if (!QTest::qWaitFor([&] { return !results.IsRunning(); }, 10000))
                return QStringList { "it goes on" };
            QCoreApplication::processEvents();
            QStringList names;
            for (int i = 0; i < results.topLevelItemCount(); ++i)
                names << results.topLevelItem(i)->text(0);
            names.sort();
            return names;
        };
        QCOMPARE(find({ .name = "holiday" }), (QStringList { "Holiday.jpg", "holiday two.PNG" }));
        QCOMPARE(find({ .name = "holiday", .isCaseSensitive = true }), QStringList("holiday two.PNG"));
        QCOMPARE(find({ .name = "holiday", .withFoldersBelow = false }), QStringList("Holiday.jpg"));
        QCOMPARE(find({ .endings = { ".jpg" }, .withHidden = true }), (QStringList { "Holiday.jpg", "holiday.jpg" }));
        QCOMPARE(find({ .text = "bone" }), QStringList("notes.txt"));
        QCOMPARE(find({ .text = "bone", .isCaseSensitive = true }), QStringList());
        QCOMPARE(find({ .atLeast = 5, .atMost = 10 }), QStringList("Holiday.jpg"));
        QCOMPARE(find({ .name = "holiday", .to = QDateTime::currentDateTime().addDays(-2) }), QStringList());
    }

    void VistaSearch()
    {
        if (!HasVistaExplorer()) {
            QVERIFY(!qEnvironmentVariableIsSet("VITRE_TEST_IMPORT") || XdgPaths::Edition() == "XP"); // that would skip all of it, unnoticed
            QSKIP("only with a style of Windows Vista");
        }
        Write("place/needle.txt", "1");
        Write("place/deep/er/Needle two", "2");
        Write("place/hay", "3");
        MainWindow window(Path("place"));
        window.setAttribute(Qt::WA_DeleteOnClose, false);
        window.show();
        auto* results = window.findChild<SearchResults*>();
        auto* field = window.findChild<SearchField*>()->findChild<QLineEdit*>();
        QTest::keyClicks(field, QStringLiteral("needle"));
        QTRY_COMPARE(results->topLevelItemCount(), 2);
        QTRY_VERIFY(!results->IsRunning());
        QVERIFY(results->isVisible());
        // The files are those of the window.
        results->topLevelItem(0)->setSelected(true);
        QCOMPARE(results->Selection(), QStringList { Path("place/needle.txt") });
        QTest::keyClick(field, Qt::Key_Escape);
        QTRY_VERIFY(!results->isVisible());
    }

    void VistaCopies()
    {
        if (!HasVistaExplorer()) {
            QVERIFY(!qEnvironmentVariableIsSet("VITRE_TEST_IMPORT") || XdgPaths::Edition() == "XP"); // that would skip all of it, unnoticed
            QSKIP("only with a style of Windows Vista");
        }
        // Undoing it needs a trash, but not the user's.
        auto const before = qgetenv("XDG_DATA_HOME");
        auto const restore = qScopeGuard([&] { qputenv("XDG_DATA_HOME", before); });
        QDir().mkpath(Path("data"));
        qputenv("XDG_DATA_HOME", Path("data").toUtf8());
        Write("a.txt", "new");
        Write("target/a.txt", "old");
        FileOperation::Start(Kind::Copy, { Path("a.txt") }, Path("target"));
        // The question has an event loop of its own.
        QTimer answer;
        connect(&answer, &QTimer::timeout, this, [&answer] {
            auto* dialog = qobject_cast<ConflictDialog*>(QApplication::activeModalWidget());
            if (!dialog)
                return;
            answer.stop();
            QTest::keyClick(dialog, Qt::Key_Up);
            QTest::keyClick(dialog, Qt::Key_Up);
            QTest::keyClick(dialog, Qt::Key_Return);
        });
        answer.start(20);
        QTRY_COMPARE(Read("target/a (2).txt"), QByteArray("new"));
        QCOMPARE(Read("target/a.txt"), QByteArray("old"));
        QTRY_VERIFY(UndoHistory::Instance().CanUndo());
        QCOMPARE(UndoHistory::Instance().Undo(), QStringList());
        QVERIFY(!QFile::exists(Path("target/a (2).txt")));

        // Folders are asked about once, and not those within them.
        Write("folder/deep/new", "1");
        Write("target/folder/deep/old", "1");
        int questions = 0;
        QTimer yes;
        connect(&yes, &QTimer::timeout, this, [&questions] {
            if (auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                ++questions;
                dialog->grab();
                dialog->accept();
            }
        });
        yes.start(20);
        FileOperation::Start(Kind::Copy, { Path("folder") }, Path("target"));
        QTRY_VERIFY(QFile::exists(Path("target/folder/deep/new")));
        QCOMPARE(questions, 1);
        QVERIFY(ConfirmDelete(nullptr, { Path("a.txt") }, false));
        QVERIFY(ConfirmDelete(nullptr, { Path("a.txt"), Path("folder") }, true));
        QVERIFY(ConfirmDelete(nullptr, { Path("folder") }, true, QStringLiteral("Its name")));
        QCOMPARE(questions, 4);
    }

    void CutFilesArePale()
    {
        Write("cut/a", "1");
        Write("cut/b", "2");
        FileModel model;
        model.setRootPath(Path("cut"));
        auto const pale = [&](char const* name) { return model.index(Path(name)).data(IconDelegate::PaleRole).toBool(); };
        QVERIFY(!pale("cut/a"));
        QVERIFY(model.SetCut({ Path("cut/a") }));
        QVERIFY(!model.SetCut({ Path("cut/a") }));
        QVERIFY(pale("cut/a") && !pale("cut/b"));
        QVERIFY(model.SetCut({}));
        QVERIFY(!pale("cut/a"));

        // The window takes them from the clipboard, whoever cut them.
        MainWindow window(Path("cut"));
        window.setAttribute(Qt::WA_DeleteOnClose, false);
        window.show();
        auto* view = window.findChild<IconView*>(QStringLiteral("files"));
        QTRY_COMPARE(view->model()->rowCount(view->rootIndex()), 2);
        auto const isPale = [&] { return view->model()->index(0, 0, view->rootIndex()).data(IconDelegate::PaleRole).toBool(); };
        auto* data = new QMimeData;
        data->setUrls({ QUrl::fromLocalFile(Path("cut/a")) });
        data->setData(QStringLiteral("application/x-kde-cutselection"), "1");
        QApplication::clipboard()->setMimeData(data);
        QTRY_VERIFY(isPale());
        QApplication::clipboard()->setText(QStringLiteral("x"));
        QTRY_VERIFY(!isPale());
    }

    void FolderOptionsApply()
    {
        Write("options/sub/a", "1");
        auto const save = [&](char const* key, char const* value) {
            auto settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
            settings.Set("FileManager", key, value);
            QVERIFY(settings.Save(XdgPaths::SettingsFile()));
        };
        auto const open = [&] {
            auto window = std::make_unique<MainWindow>(Path("options"));
            window->setAttribute(Qt::WA_DeleteOnClose, false);
            window->show();
            return window;
        };
        auto window = open();
        // Windows XP has its tasks there instead.
        auto const panel = [&]() -> QWidget* { return XdgPaths::Edition() == "XP" ? static_cast<QWidget*>(window->findChild<TaskPane*>()) : window->findChild<InfoPanel*>(); };
        auto* info = panel();
        QVERIFY(info);
        QTRY_VERIFY(info->isVisible());
        save("WebView", "false");
        save("OwnWindow", "true");
        save("SingleClick", "true");
        window = open();
        info = panel();
        QVERIFY(!info->isVisible());

        auto* view = window->findChild<IconView*>(QStringLiteral("files"));
        QTRY_COMPARE(view->model()->rowCount(view->rootIndex()), 1);
        auto const windows = [] {
            int count = 0;
            for (auto* widget : QApplication::topLevelWidgets())
                count += qobject_cast<MainWindow*>(widget) && widget->isVisible();
            return count;
        };
        int const before = windows();
        QTest::mouseClick(view->viewport(), Qt::LeftButton, {}, view->visualRect(view->model()->index(0, 0, view->rootIndex())).center() - QPoint(0, 15));
        QTRY_COMPARE(windows(), before + 1);
        QCOMPARE(window->windowTitle(), QStringLiteral("options"));
        for (auto* widget : QApplication::topLevelWidgets()) {
            if (widget != window.get() && qobject_cast<MainWindow*>(widget))
                widget->close();
        }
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

    void undoesAndRedoes()
    {
        using Change = UndoHistory::Change;
        QVERIFY(QDir().mkpath(Path("data")));
        // For the trash, which Qt only uses for files on the disk of the home
        // directory.
        QList<std::pair<char const*, QByteArray>> before;
        for (auto const& [name, value] : { std::pair { "XDG_DATA_HOME", Path("data") }, { "HOME", m_dir->path() } }) {
            before.append({ name, qgetenv(name) });
            qputenv(name, value.toUtf8());
        }
        auto const restore = qScopeGuard([&] {
            for (auto const& [name, value] : before)
                value.isNull() ? void(qunsetenv(name)) : void(qputenv(name, value));
        });
        auto& history = UndoHistory::Instance();
        auto const steps = [&](auto method) { return (history.*method)(); };

        // Moving and copying, in the background as the windows do it
        Write("a", "1");
        Write("b/c", "2");
        FileOperation::Start(Kind::Move, { Path("a"), Path("b") }, Path("target"));
        QTRY_COMPARE(history.UndoName(), QStringLiteral("Move"));
        QCOMPARE(steps(&UndoHistory::Undo), QStringList());
        QCOMPARE(Read("a"), "1");
        QCOMPARE(Read("b/c"), "2");
        QVERIFY(QDir(Path("target")).isEmpty());
        QCOMPARE(steps(&UndoHistory::Redo), QStringList());
        QCOMPARE(Read("target/b/c"), "2");
        QVERIFY(!QFile::exists(Path("a")));
        QVERIFY(!history.CanRedo());

        FileOperation::Start(Kind::Copy, { Path("target/a") }, m_dir->path());
        QTRY_COMPARE(history.UndoName(), QStringLiteral("Copy"));
        Write("a", "edited"); // must not be lost
        QCOMPARE(steps(&UndoHistory::Undo), QStringList());
        QVERIFY(!QFile::exists(Path("a")));
        QCOMPARE(Read("target/a"), "1");
        QCOMPARE(steps(&UndoHistory::Redo), QStringList());
        QCOMPARE(Read("a"), "edited");

        // Deleting, with another file in the way
        QString inTrash;
        QVERIFY(QFile::moveToTrash(Path("a"), &inTrash));
        history.Record(QStringLiteral("Delete"), { { Change::Kind::Trashed, Path("a"), inTrash } });
        Write("a", "other");
        QCOMPARE(steps(&UndoHistory::Undo).size(), 1);
        QCOMPARE(Read("a"), "other");
        QCOMPARE(history.UndoName(), QStringLiteral("Delete")); // for another try
        QVERIFY(QFile::remove(Path("a")));
        QCOMPARE(steps(&UndoHistory::Undo), QStringList());
        QCOMPARE(Read("a"), "edited");

        // What replaces something is no step, as it can't be undone.
        FileTransfer replacing(Kind::Copy, { Path("a") }, Path("target"),
            { .resolve = [](QString const&, QString const&, bool) { return Answer::Replace; }, .progress = [](QString const&, qint64, qint64) {}, .cancelled = [] { return false; } });
        replacing.Run();
        QVERIFY(replacing.Results().isEmpty());

        // Something new makes what was undone unreachable.
        QVERIFY(history.CanRedo());
        history.Record(QStringLiteral("Rename"), { { Change::Kind::Moved, Path("x"), Path("a") } });
        QVERIFY(!history.CanRedo());
        QCOMPARE(steps(&UndoHistory::Undo), QStringList());
        QCOMPARE(Read("x"), "edited");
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
        auto* view = window.findChild<IconView*>(QStringLiteral("files"));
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

    // For pens: a tap on the box adds a file to those that are selected.
    void CheckBoxesSelect()
    {
        if (!XdgPaths::IsSince("Vista"))
            QSKIP("only since Windows Vista");
        auto settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
        settings.Set("FileManager", "CheckBoxes", "true");
        QVERIFY(settings.Save(XdgPaths::SettingsFile()));
        Q_EMIT ThemeWatcher::Instance().Changed();
        QStandardItemModel model;
        for (auto const* name : { "one", "two", "three" })
            model.appendRow(new QStandardItem(QString::fromLatin1(name)));
        FileTable table;
        VistaIcons icons;
        icons.SetSize(VistaIcons::Size::Large);
        for (auto* view : { static_cast<QAbstractItemView*>(&table), static_cast<QAbstractItemView*>(&icons) }) {
            view->setModel(&model);
            view->setSelectionMode(QAbstractItemView::ExtendedSelection);
            view->resize(600, 400);
            view->show();
            QVERIFY(QTest::qWaitForWindowExposed(view));
            auto const tap = [&](int row) { QTest::mouseClick(view->viewport(), Qt::LeftButton, {}, view->visualRect(model.index(row, 0)).topLeft() + QPoint(9, 9)); };
            tap(0);
            tap(2);
            QCOMPARE(view->selectionModel()->selectedRows().size(), 2);
            tap(0);
            QCOMPARE(view->selectionModel()->selectedRows(), QModelIndexList { model.index(2, 0) });
            // Beside the box, a click is one as always.
            QTest::mouseClick(view->viewport(), Qt::LeftButton, {}, view->visualRect(model.index(1, 0)).topLeft() + QPoint(40, 9));
            QCOMPARE(view->selectionModel()->selectedRows(), QModelIndexList { model.index(1, 0) });
        }
        settings.Remove("FileManager", "CheckBoxes");
        QVERIFY(settings.Save(XdgPaths::SettingsFile()));
        Q_EMIT ThemeWatcher::Instance().Changed();
    }

    void showsDetails()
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
        QCOMPARE(titles.join(QLatin1Char(' ')), QStringLiteral("Name Size Type Modified"));
        auto const text = [&](char const* name, int column) {
            for (int row = 0; row < 3; ++row) {
                if (auto const index = table->model()->index(row, 0, table->rootIndex()); index.data().toString() == QLatin1String(name))
                    return index.siblingAtColumn(column).data().toString();
            }
            return QString();
        };
        QCOMPARE(text(".hidden", FileModel::Size), QStringLiteral("1 KB"));
        QCOMPARE(text("file", FileModel::Size), QStringLiteral("10 KB"));
        QVERIFY(!text("file", FileModel::Type).isEmpty());
        QCOMPARE(text("file", FileModel::Modified), QLocale().toString(QFileInfo(Path("details/file")).lastModified(), QLocale::ShortFormat));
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

    void addressCanBeTyped()
    {
        AddressBar bar;
        bar.SetPath(QStringLiteral("/usr/share"));
        auto* edit = bar.findChild<QLineEdit*>();
        QCOMPARE(edit->text(), QStringLiteral("/usr/share"));
        bar.SetPath(QStringLiteral("/usr"));
        QSignalSpy spy(&bar, &AddressBar::Chosen);
        edit->setText(QStringLiteral("share"));
        QTest::keyClick(edit, Qt::Key_Return);
        QTRY_COMPARE(spy.size(), 1);
        QCOMPARE(spy.value(0).value(0).toString(), QStringLiteral("/usr/share"));
        // The special places go by their names.
        edit->setText(QStringLiteral("my computer"));
        QTest::keyClick(edit, Qt::Key_Return);
        QTRY_COMPARE(spy.size(), 2);
        QCOMPARE(spy.value(1).value(0).toString(), ComputerPlace);
        bar.SetPath(ComputerPlace);
        QCOMPARE(edit->text(), QStringLiteral("My Computer"));
    }

    void treeShowsFolders()
    {
        Write("tree/a/deep/f", "x");
        Write("tree/b/f", "x");
        Write("tree/.c/f", "x");
        FolderTree tree;
        auto const desktop = tree.index(0, 0);
        QCOMPARE(desktop.data().toString(), QStringLiteral("Desktop"));
        QCOMPARE(tree.rowCount(), 1);
        QVERIFY(tree.IndexOf(ComputerPlace).isValid());
        QVERIFY(tree.IndexOf(TrashPlace).isValid());
        auto const folder = QPersistentModelIndex(tree.IndexOf(Path("tree")));
        QVERIFY(folder.isValid());
        QVERIFY(tree.IndexOf(Path("tree/a/deep")).isValid());
        QCOMPARE(tree.PathOf(tree.IndexOf(Path("tree/a/deep"))), Path("tree/a/deep"));
        QCOMPARE(tree.rowCount(folder), 2);
        QVERIFY(!tree.IndexOf(Path("tree/.c")).isValid());
        QVERIFY(!tree.hasChildren(tree.IndexOf(Path("tree/b")))); // only a file
        tree.SetShowHidden(true);
        QVERIFY(tree.IndexOf(Path("tree/.c")).isValid());
        tree.SetShowHidden(false);
        // It follows changes, and keeps what was open.
        auto const deep = QPersistentModelIndex(tree.IndexOf(Path("tree/a/deep")));
        QVERIFY(QDir().mkpath(Path("tree/aa")));
        QTRY_COMPARE(tree.rowCount(folder), 3);
        QCOMPARE(tree.index(1, 0, folder).data().toString(), QStringLiteral("aa"));
        QVERIFY(deep.isValid());
        QVERIFY(QDir(Path("tree/aa")).removeRecursively());
        QTRY_COMPARE(tree.rowCount(folder), 2);
    }

    // Whatever is saved to the settings makes Qt ask for the margins of toolbars again.
    void BarsStayInPlace()
    {
        MainWindow window(Path("target"));
        window.setAttribute(Qt::WA_DeleteOnClose, false);
        window.show();
        auto const bars = window.findChildren<QToolBar*>();
        QCOMPARE(bars.isEmpty(), HasVistaExplorer());
        for (auto* bar : bars) {
            auto const before = bar->layout()->contentsMargins();
            int const spacing = bar->layout()->spacing();
            QEvent change(QEvent::StyleChange);
            QCoreApplication::sendEvent(bar, &change);
            QCOMPARE(before, QMargins());
            QCOMPARE(bar->layout()->contentsMargins(), before);
            QCOMPARE(bar->layout()->spacing(), spacing);
        }
    }

    void showsTheComputer()
    {
        auto* window = new MainWindow(ComputerPlace);
        window->show();
        QCOMPARE(window->windowTitle(), QStringLiteral("My Computer"));
        auto* disks = window->findChild<QListView*>(QStringLiteral("computer"));
        QVERIFY(disks->isVisible());
        // The Control Panel is a place in it.
        for (auto* action : window->findChildren<QAction*>()) {
            if (action->text() == QLatin1String("Control &Panel"))
                action->trigger();
        }
        QCOMPARE(window->windowTitle(), QStringLiteral("Control Panel"));
        QVERIFY(!disks->isVisible());
        for (auto* action : window->findChildren<QAction*>()) {
            if (action->text() == QLatin1String("&Up"))
                action->trigger();
        }
        QCOMPARE(window->windowTitle(), QStringLiteral("My Computer"));
        window->close();

        // So is the drive of Wine, if there is one.
        qputenv("WINEPREFIX", Path("prefix").toUtf8());
        auto const cleanup = qScopeGuard([] { qunsetenv("WINEPREFIX"); });
        QCOMPARE(WineDrive(), QString());
        Write("prefix/drive_c/windows/win.ini", "");
        QCOMPARE(Volumes().last().name, QStringLiteral("Wine (C:)"));
        window = new MainWindow(Path("prefix/drive_c"));
        window->show();
        QCOMPARE(window->windowTitle(), QStringLiteral("Wine (C:)"));
        for (auto* action : window->findChildren<QAction*>()) {
            if (action->text() == QLatin1String("&Up"))
                action->trigger();
        }
        QCOMPARE(window->windowTitle(), QStringLiteral("My Computer"));
        window->close();
    }

    void extractsArchives()
    {
        QVERIFY(ArchiveOperation::BaseName(QFileInfo("/x/photos.tar.gz")) == "photos" && ArchiveOperation::BaseName(QFileInfo("/x/a.b.zip")) == "a.b");
        if (QStandardPaths::findExecutable("7z").isEmpty())
            QSKIP("7-Zip is not installed");
        auto const dataHome = qgetenv("XDG_DATA_HOME");
        qputenv("XDG_DATA_HOME", Path("bin").toUtf8()); // never the user's own trash
        auto const cleanup = qScopeGuard([&] {
            qputenv("XDG_DATA_HOME", dataHome);
            qunsetenv("VITRE_NO_SOUNDS");
        });
        qputenv("VITRE_NO_SOUNDS", "1"); // of the message boxes
        QVERIFY(QDir().mkpath(Path("bin")));
        Write("arc/one/file", "text");
        Write("arc/@two", "more");
        QDir const dir(Path("arc"));
        QFile::setPermissions(dir.filePath("one/file"), QFile::permissions(dir.filePath("one/file")) | QFile::ExeOwner);
        auto const list = [](QString const& path) { return QDir(path).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden, QDir::Name); };

        ArchiveOperation::Compress({ dir.filePath("one"), dir.filePath("@two") }, "zip");
        QTRY_COMPARE(list(dir.path()), (QStringList { "@two", "arc.zip", "one" }));
        QVERIFY(ArchiveOperation::IsArchive(QFileInfo(dir.filePath("arc.zip"))) && !ArchiveOperation::IsArchive(QFileInfo(dir.filePath("@two"))));
        ArchiveOperation::Extract(dir.filePath("arc.zip"), dir.path(), "arc");
        QTRY_COMPARE(list(dir.filePath("arc")), (QStringList { "@two", "one" }));
        // Nothing is replaced, and it can be undone.
        ArchiveOperation::Extract(dir.filePath("arc.zip"), dir.path());
        QTRY_COMPARE(list(dir.path()).size(), 6);
        QCOMPARE(UndoHistory::Instance().UndoName(), "Extract");
        QVERIFY(UndoHistory::Instance().Undo().isEmpty());
        QCOMPARE(list(dir.path()), (QStringList { "@two", "arc", "arc.zip", "one" }));
        ArchiveOperation::Extract(dir.filePath("arc.zip"), dir.filePath("arc/one"), {}, ArchiveOperation::Then::MoveToTrash);
        QTRY_COMPARE(list(dir.filePath("arc/one")), (QStringList { "@two", "file", "one" }));
        QTRY_VERIFY(!QFile::exists(dir.filePath("arc.zip")));

        // tar keeps which file is a program.
        QCOMPARE(QProcess::execute("tar", { "-C", dir.path(), "-czf", dir.filePath("t.tar.gz"), "one" }), 0);
        ArchiveOperation::Extract(dir.filePath("t.tar.gz"), dir.path(), "t");
        QTRY_VERIFY(QFileInfo(dir.filePath("t/one/file")).isExecutable());

        // With a password: first none, then a wrong one, then the right one
        QCOMPARE(QProcess::execute("sh", { "-c", "cd \"$1\" && 7z a -psecret -mhe=on s.7z one > /dev/null", "sh", dir.path() }), 0);
        QStringList answers { "wrong", "secret" };
        QTimer timer;
        connect(&timer, &QTimer::timeout, this, [&] {
            if (auto* dialog = qobject_cast<QInputDialog*>(QApplication::activeModalWidget()); dialog && !answers.isEmpty()) {
                dialog->setTextValue(answers.takeFirst());
                dialog->accept();
            }
        });
        timer.start(50);
        ArchiveOperation::Extract(dir.filePath("s.7z"), dir.path(), "s");
        QTRY_COMPARE(list(dir.filePath("s/one")), QStringList { "file" });
        QVERIFY(answers.isEmpty());
        // A broken one leaves nothing behind.
        Write("arc/broken.zip", "PK, but not really");
        auto const before = list(dir.path());
        bool wasTold = false;
        connect(&timer, &QTimer::timeout, this, [&] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                wasTold = true;
                box->accept();
            }
        });
        ArchiveOperation::Extract(dir.filePath("broken.zip"), dir.path());
        QTRY_VERIFY(wasTold);
        QTRY_COMPARE(list(dir.path()), before);
    }

    // With programs that pretend, as this needs an administrator.
    void mountsImages()
    {
        QVERIFY(DiscImage::IsImage(QFileInfo("/proc/self/exe")) == false);
        QVERIFY(QDir().mkpath(Path("fake")));
        auto const program = [&](char const* name, QByteArray const& text) {
            auto const path = QByteArray("fake/") + name;
            Write(path.constData(), "#!/bin/sh\n" + text);
            QFile::setPermissions(Path(path.constData()), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        };
        auto const log = Path("fake/log").toUtf8();
        program("udisksctl", "echo \"udisksctl $*\" >> '" + log + "'\necho \"Mapped file as /dev/loop12.\"\n");
        // The first attempt comes too early.
        program("gdbus", "echo \"gdbus $*\" >> '" + log + "'\ncase \"$*\" in *Mount*) [ -e '" + log + ".once' ] || { : > '" + log + ".once'; exit 1; } ;; esac\n");
        auto const run = [&] {
            QProcess process;
            auto environment = QProcessEnvironment::systemEnvironment();
            environment.insert("PATH", Path("fake") + ":" + environment.value("PATH"));
            process.setProcessEnvironment(environment);
            auto command = DiscImage::MountCommand("/tmp/it's a \"disk\".iso", "someone");
            process.start(command.takeFirst(), command);
            return process.waitForFinished() ? process.exitCode() : -1;
        };
        QCOMPARE(run(), 0);
        QFile file(log);
        QVERIFY(file.open(QIODevice::ReadOnly));
        auto const lines = file.readAll().split('\n');
        QCOMPARE(lines.size(), 5); // with an empty one
        QVERIFY(lines[0].endsWith("--file /tmp/it's a \"disk\".iso"));
        QCOMPARE(lines[2], "gdbus call --system --dest org.freedesktop.UDisks2 --object-path /org/freedesktop/UDisks2/block_devices/loop12 --method org.freedesktop.UDisks2.Filesystem.Mount {'as-user': <'someone'>, 'options': <'ro'>}");
        QVERIFY(lines[3].endsWith("Loop.SetAutoclear true {}"));
        // Nothing stays if it can't be mounted.
        program("gdbus", "exit 1\n");
        QCOMPARE(run(), 1);
        QVERIFY(file.readAll().contains("loop-delete --no-user-interaction --block-device /dev/loop12"));
    }

    void opensTabs()
    {
        QTemporaryDir home;
        QDir const top(home.path());
        QVERIFY(top.mkpath("One/Inner") && top.mkpath("Two"));
        for (auto const* name : { "One/a.txt", "One/b.txt" }) {
            QFile file(top.filePath(name));
            QVERIFY(file.open(QIODevice::WriteOnly));
        }
        auto* window = new MainWindow(top.filePath("One"));
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        auto* tabs = window->findChild<QTabBar*>("tabs");
        auto* icons = window->findChild<QListView*>("files");
        QVERIFY(!tabs->isVisible()); // as in Windows 2000
        auto* model = qobject_cast<QFileSystemModel*>(icons->model());
        auto const indexOf = [&](char const* name) { return model->index(top.filePath(name)); };
        QTRY_COMPARE(model->rowCount(icons->rootIndex()), 3);
        icons->selectionModel()->select(indexOf("One/b.txt"), QItemSelectionModel::ClearAndSelect);

        // A middle click opens a folder behind this one.
        QTest::mouseClick(icons->viewport(), Qt::MiddleButton, {}, icons->visualRect(indexOf("One/Inner")).center());
        QCOMPARE(tabs->count(), 2);
        QVERIFY(tabs->isVisible());
        QCOMPARE(tabs->currentIndex(), 0);
        QCOMPARE(window->windowTitle(), "One");
        QCOMPARE(tabs->tabText(1), "Inner");
        // Not a file.
        QTest::mouseClick(icons->viewport(), Qt::MiddleButton, {}, icons->visualRect(indexOf("One/a.txt")).center());
        QCOMPARE(tabs->count(), 2);

        // Each has its own place, history and selection.
        tabs->setCurrentIndex(1);
        QCOMPARE(window->windowTitle(), "Inner");
        QVERIFY(icons->selectionModel()->selectedIndexes().isEmpty());
        QTest::keyClick(window, Qt::Key_Up, Qt::AltModifier);
        QCOMPARE(tabs->tabText(1), "One");
        QTest::keyClick(window, Qt::Key_Left, Qt::AltModifier);
        QCOMPARE(tabs->tabText(1), "Inner");
        tabs->setCurrentIndex(0);
        QCOMPARE(window->windowTitle(), "One");
        QTRY_VERIFY(icons->selectionModel()->isSelected(indexOf("One/b.txt")));
        QTest::keyClick(window, Qt::Key_Left, Qt::AltModifier); // it has been nowhere else
        QCOMPARE(window->windowTitle(), "One");

        // Moving them keeps them apart.
        tabs->moveTab(0, 1);
        QCOMPARE(tabs->currentIndex(), 1);
        QCOMPARE(tabs->tabText(0), "Inner");
        QTest::keyClick(window, Qt::Key_T, Qt::ControlModifier);
        QCOMPARE(tabs->count(), 3);
        QCOMPARE(tabs->tabText(tabs->currentIndex()), "One");

        // A folder that was deleted in the meantime
        QVERIFY(top.rmdir("One/Inner"));
        tabs->setCurrentIndex(0);
        QTRY_COMPARE(window->windowTitle(), "One");

        QTest::keyClick(window, Qt::Key_W, Qt::ControlModifier);
        QCOMPARE(tabs->count(), 2);
        QTest::mouseClick(tabs, Qt::MiddleButton, {}, tabs->tabRect(1).center());
        QCOMPARE(tabs->count(), 1);
        QVERIFY(!tabs->isVisible());
        QPointer<MainWindow> const guard(window);
        QTest::keyClick(window, Qt::Key_W, Qt::ControlModifier); // the last one takes the window with it
        QTRY_VERIFY(!guard);
    }

    void changesProperties()
    {
        Write("notes.txt", "text");
        QFile::setPermissions(Path("notes.txt"), QFile::ReadOwner | QFile::WriteOwner | QFile::ReadGroup);
        auto* dialog = new PropertiesDialog(QFileInfo(Path("notes.txt")));
        dialog->show();
        auto const box = [&](char const* text) -> QCheckBox* {
            for (auto* other : dialog->findChildren<QCheckBox*>()) {
                if (other->text().remove(QLatin1Char('&')) == QLatin1String(text))
                    return other;
            }
            return nullptr;
        };
        auto const press = [&](char const* text) {
            for (auto* button : dialog->findChildren<QPushButton*>()) {
                if (button->text().remove(QLatin1Char('&')) == QLatin1String(text))
                    button->click();
            }
        };
        QVERIFY(!box("Read-only")->isChecked() && !box("Hidden")->isChecked() && !box("Executable")->isChecked());
        box("Read-only")->click();
        box("Executable")->click();
        press("Apply");
        struct stat info {};
        QCOMPARE(::stat(QFile::encodeName(Path("notes.txt")).constData(), &info), 0);
        QCOMPARE(info.st_mode & 0777u, 0550u);

        // Hiding it changes its name, which can be undone.
        box("Hidden")->click();
        press("Apply");
        QVERIFY(!QFileInfo::exists(Path("notes.txt")));
        QCOMPARE(Read(".notes.txt"), "text");
        QCOMPARE(dialog->windowTitle(), QStringLiteral(".notes.txt Properties"));
        QCOMPARE(UndoHistory::Instance().Undo(), QStringList());
        QCOMPARE(Read("notes.txt"), "text");
        dialog->close();
    }

    void namesPrograms()
    {
        // As systemd-escape does it, and as xdg-desktop-portal reads it
        QCOMPARE(Launcher::ScopeFor("org.example.Editor.desktop", 42), "app-vitre32-org.example.Editor-42.scope");
        QCOMPARE(Launcher::ScopeFor("discord-phoenix.desktop", 7), "app-vitre32-discord\\x2dphoenix-7.scope");
        QCOMPARE(Launcher::ScopeFor(".hidden \u00e9", 1), "app-vitre32-\\x2ehidden\\x20\\xc3\\xa9-1.scope");
    }

    void knowsPrograms()
    {
        Write("setup.EXE", "MZ");
        Write("script.sh", "echo");
        Write("tool", "#!/bin/sh");
        Write("page.html", "<p>");
        QCOMPARE(ProgramTypeOf(QFileInfo(Path("setup.EXE"))), ProgramType::Windows);
        QCOMPARE(ProgramTypeOf(QFileInfo(Path("script.sh"))), ProgramType::Script);
        QCOMPARE(ProgramTypeOf(QFileInfo(Path("page.html"))), ProgramType::None);
        QCOMPARE(ProgramTypeOf(QFileInfo(m_dir->path())), ProgramType::None);
        // Without an ending, its first line says it. With another one, it
        // depends on whether it may be run.
        QCOMPARE(ProgramTypeOf(QFileInfo(Path("tool"))), ProgramType::Script);
        Write("tool.py", "#!/usr/bin/python3");
        QCOMPARE(ProgramTypeOf(QFileInfo(Path("tool.py"))), ProgramType::None);
        QFile::setPermissions(Path("tool.py"), QFile::ReadOwner | QFile::ExeOwner);
        QCOMPARE(ProgramTypeOf(QFileInfo(Path("tool.py"))), ProgramType::Script);
        Write("text", "no program");
        QCOMPARE(ProgramTypeOf(QFileInfo(Path("text"))), ProgramType::None);
        QCOMPARE(ProgramTypeOf(QFileInfo(QCoreApplication::applicationFilePath())), ProgramType::Unix);
        QVERIFY(ReadProgramIcon(QFileInfo(Path("setup.EXE"))).isNull());
    }

    void offersMissingParts()
    {
        qputenv("VITRE_TEST_MISSING", "wine,portal");
        auto const cleanup = qScopeGuard([] { qunsetenv("VITRE_TEST_MISSING"); });
        QVERIFY(!MissingParts::IsInstalled(QStringLiteral("wine")));
        QVERIFY(MissingParts::AtStart().contains(QStringLiteral("portal")));
        QVERIFY(!MissingParts::AtStart().contains(QStringLiteral("wine"))); // only when it is needed
        MissingPartsDialog dialog({ QStringLiteral("wine") });
        QCOMPARE(dialog.windowTitle(), QStringLiteral("Wine Is Not Installed"));
        // Where the package manager is known, the command names the package.
        if (auto const command = MissingParts::InstallCommand({ QStringLiteral("wine") }); !command.isEmpty())
            QVERIFY(command.last().endsWith(QLatin1String("wine")));
        // Only whoever has a wallet of KDE hears of what opens it.
        QTemporaryDir data;
        auto const before = qgetenv("XDG_DATA_HOME"), path = qgetenv("PATH");
        qputenv("XDG_DATA_HOME", data.path().toLocal8Bit());
        qputenv("PATH", (data.path() + QStringLiteral(":/usr/bin:/bin")).toLocal8Bit());
        auto const restore = qScopeGuard([&] {
            qputenv("XDG_DATA_HOME", before);
            qputenv("PATH", path);
        });
        QVERIFY(MissingParts::IsInstalled(QStringLiteral("wallet")));
        qputenv("VITRE_TEST_MISSING", "wallet");
        QVERIFY(MissingParts::AtStart().contains(QStringLiteral("wallet")));
    }

    // Only what the frame of Windows Vista and 7 adds
    void DialogOfVista()
    {
        if (!HasVistaExplorer())
            QSKIP("only with a style of Windows Vista");
        Write("in/below/deep.txt", "x");
        Write("in/a.txt", "x");
        FileDialog dialog(FileDialog::Mode::Save);
        dialog.SetDirectory(Path("in"));
        dialog.SetName(QStringLiteral("new.txt"));
        dialog.show();
        auto* address = dialog.findChild<BreadcrumbBar*>();
        auto* links = dialog.findChild<LinksPane*>();
        QVERIFY(address && links);
        QAbstractButton* fold = nullptr;
        for (auto* button : dialog.findChildren<QAbstractButton*>()) {
            if (button->accessibleName().endsWith(QLatin1String("Folders")))
                fold = button;
        }
        QVERIFY(fold);
        // Windows Vista begins without the files, and 7 with them.
        QCOMPARE(links->isVisible(), XdgPaths::IsSince("7"));
        if (!links->isVisible())
            fold->click();
        QVERIFY(links->isVisible());
        int const high = dialog.height();
        fold->click();
        QVERIFY(!links->isVisible() && dialog.height() < high);
        fold->click();
        QCOMPARE(dialog.height(), high);

        Q_EMIT address->Chosen(Path("in/below"));
        QCOMPARE(dialog.Directory(), Path("in/below"));
        QCOMPARE(dialog.Files(), QStringList { Path("in/below/new.txt") });
        // Computer is no folder: new files still go where the user was.
        Q_EMIT links->Chosen(ComputerPlace);
        QCOMPARE(dialog.Directory(), Path("in/below"));
        auto* view = dialog.findChild<QTreeView*>();
        QVERIFY(view->model()->rowCount(view->rootIndex()) >= 1);
        QTest::mouseClick(view->viewport(), Qt::BackButton);
        QTRY_COMPARE(view->model()->rowCount(view->rootIndex()), 1);
        // The title is drawn above the address.
        QVERIFY(dialog.windowTitle().startsWith(QChar(0x2060)) && dialog.windowTitle().endsWith(QLatin1String("Save As")));
        QVERIFY(!dialog.grab().isNull());

        FileDialog folder(FileDialog::Mode::Directory);
        folder.SetDirectory(Path("in"));
        folder.show();
        QCOMPARE(folder.Files(), QStringList { Path("in") });
        QVERIFY(folder.windowTitle().endsWith(QLatin1String("Select Folder")));
        if (!XdgPaths::IsSince("7"))
            return;
        // A library with several folders shows the files of all, and saves to the first.
        auto library = Library::MakeNew({ Path("in"), Path("in/below") }, QStringLiteral("Both"));
        Library::Save(library);
        FileDialog open(FileDialog::Mode::Open);
        open.SetDirectory(Path("target"));
        open.show();
        Q_EMIT open.findChild<LinksPane*>()->Chosen(ControlPlace + library.Page());
        auto* files = open.findChild<QTreeView*>();
        QTRY_COMPARE(files->model()->rowCount(files->rootIndex()), 3);
        QCOMPARE(open.Directory(), Path("in"));
        QVERIFY(open.findChild<LibraryBar*>()->isVisible());
        Library::Remove(library.key);
    }

    void LongNamesStayNarrow()
    {
        Write("long/" + QByteArray(180, 'w') + ".txt", "x");
        FileModel model;
        FileTable table;
        table.setModel(&model);
        table.setRootIndex(model.setRootPath(Path("long")));
        QTRY_COMPARE(model.rowCount(table.rootIndex()), 1);
        table.FitColumns();
        QVERIFY(table.columnWidth(0) <= 400);
        // The user can still make it wider, which stays.
        table.show();
        table.header()->setAttribute(Qt::WA_UnderMouse);
        table.header()->resizeSection(0, 700);
        QTest::qWait(600);
        table.FitColumns();
        QCOMPARE(table.columnWidth(0), 700);
    }

    void FindsUnmountedDrives()
    {
        using Objects = UnmountedDrives::Objects;
        auto const block = QStringLiteral("org.freedesktop.UDisks2.Block");
        auto const files = QStringLiteral("org.freedesktop.UDisks2.Filesystem");
        Objects objects;
        objects[QDBusObjectPath("/drives/stick")] = { { QStringLiteral("org.freedesktop.UDisks2.Drive"), { { "ConnectionBus", "usb" } } } };
        auto const add = [&](char const* name, QVariantMap properties, QByteArrayList const& mounted, QString const& type = {}) {
            properties["Device"] = QByteArray("/dev/") + name + '\0';
            objects[QDBusObjectPath(QStringLiteral("/block/") + QLatin1String(name))] = { { block, properties }, { files, { { "MountPoints", QVariant::fromValue(mounted) } } }, { QStringLiteral("org.freedesktop.UDisks2.Partition"), { { "Type", type } } } };
        };
        QVariantMap const stick { { "Drive", QVariant::fromValue(QDBusObjectPath("/drives/stick")) }, { "IdLabel", "HOLIDAY" }, { "Size", 8000000000LL } };
        add("sdb1", stick, {});
        add("sdb2", stick, { "/run/media/me/OTHER" });
        add("sda1", {}, {}, QStringLiteral("c12a7328-f81f-11d2-ba4b-00a0c93ec93b"));
        add("sda2", { { "HintIgnore", true } }, {});
        add("sda3", {}, {});
        add("loop0", {}, {});
        auto const found = UnmountedDrives::Parse(objects);
        QCOMPARE(found.size(), 2);
        QCOMPARE(found[0].name, QStringLiteral("Local Disk (/dev/sda3)"));
        QVERIFY(!found[0].isRemovable);
        QCOMPARE(found[1].name, QStringLiteral("HOLIDAY"));
        QVERIFY(found[1].isRemovable && found[1].size == 8000000000LL && UnmountedDrives::IsPlace(UnmountedDrives::PlaceOf(found[1])));
        // A drive for discs is there without one, too, but a card reader isn't.
        Objects empty;
        auto const drive = QStringLiteral("org.freedesktop.UDisks2.Drive");
        empty[QDBusObjectPath("/drives/disc")] = { { drive, { { "MediaAvailable", false }, { "MediaCompatibility", QStringList { "optical_cd", "optical_dvd" } } } } };
        empty[QDBusObjectPath("/drives/cards")] = { { drive, { { "MediaAvailable", false }, { "MediaCompatibility", QStringList { "flash_sd" } } } } };
        for (auto const& [name, of] : { std::pair { "sr0", "/drives/disc" }, { "sdc", "/drives/cards" } })
            empty[QDBusObjectPath(QStringLiteral("/block/") + QLatin1String(name))] = { { block, { { "Device", QByteArray("/dev/") + name + '\0' }, { "Drive", QVariant::fromValue(QDBusObjectPath(QLatin1String(of))) } } } };
        auto const drives = UnmountedDrives::Parse(empty);
        QCOMPARE(drives.size(), 1);
        QVERIFY(drives[0].isEmpty && drives[0].isOptical && drives[0].device == "/dev/sr0" && drives[0].name.endsWith("(/dev/sr0)"));
        // Nor does it disappear with an audio CD or an empty disc, which have no files.
        auto const only = [&] {
            auto const all = UnmountedDrives::Parse(empty);
            return all.size() == 1 ? all[0] : UnmountedDrives::Drive {};
        };
        auto& disc = empty[QDBusObjectPath("/drives/disc")][drive];
        disc["MediaAvailable"] = true;
        QVERIFY(only().device == "/dev/sr0" && !only().isEmpty && !only().isAudio && only().fileSystem.isEmpty());
        disc["OpticalNumAudioTracks"] = 12u;
        QVERIFY(only().isAudio && only().name.contains("/dev/sr0"));
        // udisks may not know what a drive can read, or not even that there is one.
        disc = { { "MediaAvailable", false } };
        QVERIFY(only().isEmpty && only().isOptical);
        empty.remove(QDBusObjectPath("/drives/disc"));
        QVERIFY(only().isEmpty && only().isOptical);
    }

    void FindsPermanentMounts()
    {
        auto const resolve = [](QString const& spec) { return spec == "UUID=1" ? QStringLiteral("/dev/sda1") : spec == "LABEL=My Files" ? QStringLiteral("/dev/sdb1") : spec; };
        auto const fstab = QStringLiteral("# UUID=1 /old ext4\nUUID=1 / ext4 rw 0 1\nLABEL=My\\040Files\t/mnt/My\\040Files  ext4 nofail 0 2\n/dev/sdc1 none swap sw 0 0\nbroken\n");
        QCOMPARE(PermanentMounts::FindIn(fstab, "/dev/sdb1", resolve).place, QStringLiteral("/mnt/My Files"));
        QVERIFY(!PermanentMounts::FindIn(fstab, "/dev/sdb1", resolve).isOfSystem);
        QVERIFY(PermanentMounts::FindIn(fstab, "/dev/sda1", resolve).isOfSystem);
        QVERIFY(PermanentMounts::FindIn(fstab, "/dev/sdc1", resolve).isOfSystem);
        QVERIFY(PermanentMounts::FindIn(fstab, "/dev/sdd1", resolve).place.isEmpty());
        QCOMPARE(PermanentMounts::Suggest(QStringLiteral("../a/b\n")), QStringLiteral("/mnt/ab"));
    }

    void KnowsTheNamesOfWindows()
    {
        auto const before = qgetenv("XDG_DATA_DIRS");
        auto const restore = qScopeGuard([&] { before.isNull() ? void(qunsetenv("XDG_DATA_DIRS")) : void(qputenv("XDG_DATA_DIRS", before)); });
        qputenv("XDG_DATA_DIRS", Path("data").toUtf8());
        Write("data/applications/org.vitre32.Terminal.desktop", "[Desktop Entry]\nType=Application\nName=Command Prompt\nExec=true\n");
        Write("data/applications/org.vitre32.DisplaySettings.desktop", "[Desktop Entry]\nType=Application\nName=Display\nExec=true\n");
        Launcher launcher;
        auto const names = [&](char const* text) {
            QStringList ids;
            for (auto const& alias : FindAliases(launcher, QString::fromLatin1(text)))
                ids << alias.id;
            return ids;
        };
        QStringList const terminal { QStringLiteral("org.vitre32.Terminal.desktop") };
        for (auto const* text : { "cmd", "CMD.EXE", "cmd.exe", "C:\\Windows\\System32\\cmd.exe", "powersh", "Comman" })
            QCOMPARE(names(text), terminal);
        QCOMPARE(names("desk.cpl"), QStringList { QStringLiteral("org.vitre32.DisplaySettings.desktop") });
        // Neither what isn't there nor what one can't mean yet
        QVERIFY(names("notepad").isEmpty() && names("c").isEmpty() && names("cm").isEmpty() && names("nothing.exe").isEmpty());
        QVERIFY(!RunAlias(launcher, QStringLiteral("ls -l")) && !RunAlias(launcher, QStringLiteral("/usr/bin/cmd")) && !RunAlias(launcher, QString()));
        QCOMPARE(ExpandVariables(QStringLiteral("%UserProfile%/Music")), QDir::homePath() + QStringLiteral("/Music"));
        QCOMPARE(ExpandVariables(QStringLiteral("100% of %nothing% http://a")), QStringLiteral("100% of %nothing% http://a"));
    }

    void ForgetsPrograms()
    {
        auto const id = QStringLiteral("some.program.desktop");
        CountUse(id);
        CountUse(id);
        QVERIFY(MostUsed().contains(id) && !IsForgotten(id));
        ForgetUse(id);
        QVERIFY(!MostUsed().contains(id) && IsForgotten(id));
        CountUse(id);
        QVERIFY(!IsForgotten(id));
    }

    void fileDialogOpens()
    {
        for (auto const* name : { "in/file 10.txt", "in/file 2.txt", "in/picture.png", "in/.hidden.txt", "in/below/deep file.txt" })
            Write(name, "x");
        FileDialog dialog(FileDialog::Mode::OpenSeveral);
        dialog.SetFilters({ FileDialog::ParseFilter(QStringLiteral("Texts (*.txt *.md)")), FileDialog::ParseFilter(QStringLiteral("All files (*)")) });
        dialog.SetDirectory(Path("in"));
        dialog.show();
        auto* view = qobject_cast<QAbstractItemView*>(dialog.findChild<QStackedWidget*>()->currentWidget());
        QVERIFY(view);
        auto const names = [&] {
            QStringList list;
            for (int row = 0; row < view->model()->rowCount(view->rootIndex()); ++row)
                list << view->model()->index(row, 0, view->rootIndex()).data().toString();
            return list;
        };
        // Directories first, and numbers by their value.
        QTRY_COMPARE(names(), (QStringList { "below", "file 2.txt", "file 10.txt" }));
        dialog.SetFilter(1);
        QTRY_COMPARE(names(), (QStringList { "below", "file 2.txt", "file 10.txt", "picture.png" }));

        view->selectionModel()->select(view->model()->index(1, 0, view->rootIndex()), QItemSelectionModel::Select | QItemSelectionModel::Rows);
        view->selectionModel()->select(view->model()->index(2, 0, view->rootIndex()), QItemSelectionModel::Select | QItemSelectionModel::Rows);
        QCOMPARE(dialog.Files(), (QStringList { Path("in/file 2.txt"), Path("in/file 10.txt") }));

        // The side buttons of the mouse
        dialog.SetDirectory(Path("in/below"));
        QTRY_COMPARE(names(), QStringList { "deep file.txt" });
        QTest::mouseClick(view->viewport(), Qt::BackButton);
        QCOMPARE(dialog.Directory(), Path("in"));
        QTest::mouseClick(&dialog, Qt::ForwardButton, {}, QPoint(2, 2));
        QCOMPARE(dialog.Directory(), Path("in/below"));
        QTest::mouseClick(view->viewport(), Qt::BackButton);
        QTRY_COMPARE(names().size(), 4);

        // Search looks below, too.
        for (auto* edit : dialog.findChildren<QLineEdit*>()) {
            if (edit->accessibleName() == QLatin1String("Search"))
                edit->setText(QStringLiteral("FILE deep"));
        }
        QTRY_COMPARE(names(), QStringList { "deep file.txt" });
        view->setCurrentIndex(view->model()->index(0, 0));
        QSignalSpy const accepted(&dialog, &QDialog::accepted);
        QTest::keyClick(view, Qt::Key_Return);
        QCOMPARE(accepted.count(), 1);
        QCOMPARE(dialog.Files(), QStringList { Path("in/below/deep file.txt") });
    }

    void fileDialogSaves()
    {
        Write("in/old.png", "x");
        FileDialog dialog(FileDialog::Mode::Save);
        dialog.SetFilters({ FileDialog::ParseFilter(QStringLiteral("PNG (*.png)")), FileDialog::ParseFilter(QStringLiteral("JPEG (*.jpg *.jpeg)")) });
        dialog.SetDirectory(m_dir->path());
        dialog.SetName(QStringLiteral("new.png"));
        dialog.show();
        dialog.SetFilter(1); // changes the ending
        QCOMPARE(dialog.Files(), QStringList { Path("new.jpg") });
        auto* name = [&]() -> QLineEdit* {
            for (auto* edit : dialog.findChildren<QLineEdit*>()) {
                if (edit->text() == QLatin1String("new.jpg"))
                    return edit;
            }
            return nullptr;
        }();
        QVERIFY(name);
        // The name of a directory opens it.
        QSignalSpy const accepted(&dialog, &QDialog::accepted);
        name->setText(QStringLiteral("in"));
        QTest::keyClick(name, Qt::Key_Return);
        QCOMPARE(dialog.Directory(), Path("in"));
        QCOMPARE(accepted.count(), 0);
        // One that exists is only replaced after a question.
        dialog.SetFilter(0);
        name->setText(QStringLiteral("old"));
        bool asked = false;
        QTimer::singleShot(100, &dialog, [&] {
            if (auto* question = QApplication::activeModalWidget()) {
                asked = question != &dialog;
                question->close();
            }
        });
        QTest::keyClick(name, Qt::Key_Return);
        name->setText(QStringLiteral("old.png"));
        QTimer::singleShot(100, &dialog, [&] {
            if (auto* question = QApplication::activeModalWidget(); question && question != &dialog) {
                asked = true;
                question->close();
            }
        });
        QTest::keyClick(name, Qt::Key_Return);
        QVERIFY(asked);
        QCOMPARE(accepted.count(), 0);
        name->setText(QStringLiteral("other"));
        QTest::keyClick(name, Qt::Key_Return);
        QCOMPARE(accepted.count(), 1);
        QCOMPARE(dialog.Files(), QStringList { Path("in/other.png") });
    }

    void searches()
    {
        Write("search/one/Report.txt", "Hello World");
        Write("search/two/report2.txt", "something else");
        Write("search/two/other.md", "hello there");
        auto* window = new SearchWindow(Path("search"));
        window->show();
        auto const edits = window->findChildren<QLineEdit*>();
        auto* results = window->findChild<QTreeWidget*>();
        auto const search = [&](char const* name, char const* text) {
            edits[0]->setText(QLatin1String(name));
            edits[1]->setText(QLatin1String(text));
            QTest::keyClick(edits[0], Qt::Key_Return);
            for (int i = 0; i < 200 && window->statusBar()->findChild<QLabel*>()->text().startsWith(QLatin1String("Searching")); ++i)
                QTest::qWait(10);
            return results->topLevelItemCount();
        };
        QCOMPARE(search("report", ""), 2);
        QCOMPARE(search("report?.txt", ""), 1);
        QCOMPARE(search("*.txt", "hello"), 1);
        QCOMPARE(results->topLevelItem(0)->text(0), QStringLiteral("Report.txt"));
        QCOMPARE(search("", "hello"), 2);
        window->close();
    }

    void beepsWithoutAskingForMuch()
    {
        // Stands in for the sound system's player.
        Write("bin/pw-play", "#!/bin/sh\necho \"$@\" >> \"$BEEPS\"\n");
        QVERIFY(QFile::setPermissions(Path("bin/pw-play"), QFileDevice::ReadOwner | QFileDevice::ExeOwner));
        auto const restore = qScopeGuard([before = qgetenv("PATH")] { qputenv("PATH", before); });
        qputenv("PATH", Path("bin").toUtf8());
        qputenv("BEEPS", Path("beeps").toUtf8());
        for (int i = 0; i < 5; ++i)
            Sound::Play("SystemDefault"); // too many at once
        QTRY_VERIFY(Read("beeps").endsWith("Beep.wav\n"));
        QTest::qWait(100);
        QCOMPARE(Read("beeps").count('\n'), 1);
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

    void trashIsAnExplorerWindow()
    {
        qputenv("XDG_DATA_HOME", Path("bin").toUtf8()); // never the user's own trash
        auto const cleanup = qScopeGuard([] { qunsetenv("XDG_DATA_HOME"); });
        QVERIFY(QDir().mkpath(Path("bin")));
        Write("thrown/away.txt", "text");
        Write("thrown/another.txt", "text");
        for (auto const* name : { "thrown/away.txt", "thrown/another.txt" })
            QVERIFY(QFile::moveToTrash(Path(name)));

        auto* window = new MainWindow(TrashPlace);
        auto const closing = qScopeGuard([&] { delete window; });
        window->show();
        QCOMPARE(window->windowTitle(), "Recycle Bin");
        auto* view = window->findChild<QTreeWidget*>("trash");
        QVERIFY(view && view->isVisible());
        auto const row = [&]() -> QTreeWidgetItem* {
            auto const found = view->findItems("away.txt", Qt::MatchExactly);
            return found.isEmpty() ? nullptr : found.first();
        };
        QVERIFY(row());
        QCOMPARE(row()->text(1), Path("thrown"));
        auto const button = [&](char const* text) -> QAbstractButton* {
            for (auto* candidate : window->findChildren<QAbstractButton*>()) {
                if (candidate->text() == QLatin1String(text) && !candidate->isHidden())
                    return candidate;
            }
            return nullptr;
        };
        QVERIFY(button("Empty Recycle Bin") && button("Restore All"));
        row()->setSelected(true);
        QVERIFY(!button("Restore All"));
        QVERIFY(button("Restore"));
        button("Restore")->click();
        QCOMPARE(Read("thrown/away.txt"), "text");
        QVERIFY(!QFile::exists(Path("thrown/another.txt")));
        QVERIFY(!row());
        // Its own entries of the menu are gone elsewhere.
        window->findChildren<QAction*>();
        auto const isShown = [&](char const* text) {
            for (auto const* action : window->actions()) {
                if (action->text().remove('&') == QLatin1String(text))
                    return action->isVisible();
            }
            return false;
        };
        QVERIFY(isShown("Restore") && isShown("Empty Recycle Bin") && !isShown("Open"));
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
        QCOMPARE(dialog.Chosen(), QStringLiteral("other.desktop"));

        // Any executable file can be made known, once.
        Write("my \"tool\" 100%", "#!/bin/sh\ncp \"$1\" \"$(dirname \"$0\")/opened\"\n");
        QFileInfo const tool(Path("my \"tool\" 100%"));
        QVERIFY(!Launcher::AddProgram(tool));
        QFile::setPermissions(tool.filePath(), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        auto const added = Launcher::AddProgram(QFileInfo(tool.filePath()));
        QVERIFY(added);
        QCOMPARE(Launcher::AddProgram(QFileInfo(tool.filePath()))->id, added->id);
        launcher.Launch(*added, { file.filePath() });
        QTRY_COMPARE(Read("opened"), Read("picture.png"));
        for (auto const* name : { "XDG_DATA_HOME", "XDG_DATA_DIRS", "XDG_CONFIG_DIRS" })
            qunsetenv(name);
    }

    void SideButtonsGoBackAndForward()
    {
        Write("s/one/two/f", "x");
        auto* window = new MainWindow(Path("s"));
        window->show();
        auto const isAt = [&](char const* end) { return window->windowTitle().compare(QLatin1String(end + 1)) == 0; };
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

    // With a sudo that only pretends, but whose programs may really do more: they
    // are root in a namespace of their own.
    void changesProtectedFolders()
    {
        if (::geteuid() == 0 || QProcess::execute("unshare", { "-r", "true" }) != 0)
            QSKIP("no user namespaces here");
        Write("bin/sudo", "#!/bin/sh\nIFS= read -r word\n[ \"$word\" = secret ] || exit 1\nwhile [ \"$1\" != -- ]; do shift; done\nshift\nexec unshare -r \"$@\"\n");
        QVERIFY(QFile::setPermissions(Path("bin/sudo"), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        auto const before = qgetenv("PATH");
        qputenv("PATH", Path("bin").toLocal8Bit() + ':' + before);
        auto const putBack = qScopeGuard([&] {
            qputenv("PATH", before);
            for (auto const* name : { "p", "p/sub" })
                ::chmod(QFile::encodeName(Path(name)).constData(), 0755);
        });
        Write("p/file", "protected");
        Write("p/sub/inner", "inner");
        Write("mine/new", "new");
        for (auto const* name : { "p/sub", "p" })
            QCOMPARE(::chmod(QFile::encodeName(Path(name)).constData(), 0555), 0);
        QVERIFY(RootFiles::IsNeededIn(Path("p")) && RootFiles::IsNeededFor(Path("p/file")) && !RootFiles::IsNeededFor(Path("mine/new")));

        // Types this into every dialog that asks for a password.
        QString password = "guess";
        int asked = 0;
        QTimer answers;
        connect(&answers, &QTimer::timeout, this, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            auto* line = dialog ? dialog->findChild<QLineEdit*>() : nullptr;
            if (!line || !line->isEnabled() || line->echoMode() != QLineEdit::Password)
                return;
            ++asked;
            if (password.isEmpty()) {
                dialog->reject();
                return;
            }
            line->setText(std::exchange(password, "secret"));
            QTest::keyClick(line, Qt::Key_Return);
        });
        answers.start(20);

        // Nothing happens without it.
        password.clear();
        RootFiles nobody(nullptr, "test");
        QCOMPARE(nobody.Make(Path("p/none"), true), " ");
        QCOMPARE(nobody.Make(Path("p/none"), true), " "); // and it isn't asked again
        QCOMPARE(asked, 1);
        QVERIFY(!QFileInfo::exists(Path("p/none")));

        // A wrong one, then the right one, and only once for several things
        password = "guess";
        {
            RootFiles root(nullptr, "test");
            QCOMPARE(root.Make(Path("p/folder"), true), "");
            QCOMPARE(root.Make(Path("p/empty"), false), "");
            QVERIFY(!root.Make(Path("p/empty"), false).isEmpty());
            QCOMPARE(root.Move(Path("p/empty"), Path("p/moved")), "");
            QVERIFY(!root.Move(Path("p/moved"), Path("p/file")).isEmpty()); // replaces nothing
            QCOMPARE(root.Write(Path("p/moved"), "text"), "");
            QCOMPARE(root.SetPermissions(Path("p/moved"), 0600), "");
            QCOMPARE(Read("p/file"), "protected");
            QCOMPARE(Read("p/moved"), "text");
        }
        QCOMPARE(asked, 3);

        // As from the window
        auto& history = UndoHistory::Instance();
        FileOperation::Start(Kind::Copy, { Path("mine/new") }, Path("p"));
        QTRY_COMPARE(Read("p/new"), "new");
        QTRY_COMPARE(history.UndoName(), "Copy");
        QTRY_VERIFY(!QApplication::activeModalWidget());
        QCOMPARE(history.Undo(), {});
        QVERIFY(!QFileInfo::exists(Path("p/new")));
        QCOMPARE(history.Redo(), {});
        QCOMPARE(Read("p/new"), "new");
        FileOperation::Start(Kind::Move, { Path("p/sub") }, Path("mine"));
        QTRY_COMPARE(Read("mine/sub/inner"), "inner");
        QTRY_VERIFY(!QFileInfo::exists(Path("p/sub")));
        ::chmod(QFile::encodeName(Path("mine/sub")).constData(), 0755);
        FileOperation::Start(Kind::Delete, { Path("p/new") });
        QTRY_VERIFY(!QFileInfo::exists(Path("p/new")));

        // The window offers everything.
        auto* window = new MainWindow(Path("p"));
        window->show();
        auto* icons = window->findChild<QListView*>();
        QVERIFY(icons);
        auto* model = window->findChild<FileModel*>();
        QTRY_VERIFY(model->index(Path("p/file")).isValid());
        QVERIFY(model->flags(model->index(Path("p/file"))) & Qt::ItemIsEditable);
        for (auto* action : window->findChildren<QAction*>()) {
            if (action->text() == QLatin1String("&Folder"))
                QVERIFY(action->isEnabled());
        }
        QVERIFY(!model->setData(model->index(Path("p/file")), "renamed", Qt::EditRole));
        QTRY_COMPARE(Read("p/renamed"), "protected");
        QTRY_VERIFY(!QApplication::activeModalWidget());
        window->close();
    }

    void treeHasMenu()
    {
        Write("t/a/f", "1");
        Write("t/b/f", "1");
        auto* window = new MainWindow(Path("t/a"), true);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        auto* tree = window->findChild<QTreeView*>();
        for (auto* view : window->findChildren<QTreeView*>()) {
            if (qobject_cast<FolderTree*>(view->model()))
                tree = view;
        }
        auto* folders = qobject_cast<FolderTree*>(tree->model());
        QVERIFY(folders);
        auto const other = folders->IndexOf(Path("t/b"));
        QVERIFY(other.isValid());
        tree->scrollTo(other);
        QTest::qWait(200);
        auto const at = tree->visualRect(other).center();
        QTest::mouseClick(tree->viewport(), Qt::RightButton, {}, at);
        QCOMPARE(window->windowTitle(), "a"); // still there
        Q_EMIT tree->customContextMenuRequested(at);
        auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
        QVERIFY(menu);
        QCOMPARE(folders->PathOf(tree->currentIndex()), Path("t/b"));
        QVERIFY(menu->defaultAction() && menu->defaultAction()->text() == "E&xplore");
        menu->close();
        QTRY_COMPARE(folders->PathOf(tree->currentIndex()), Path("t/a"));
        QCOMPARE(window->windowTitle(), "a");
        // A new name for the folder that is shown
        folders->setData(folders->IndexOf(Path("t/a")), "c", Qt::EditRole);
        QTRY_COMPARE(window->windowTitle(), "c");
        QVERIFY(folders->IsFixed(folders->IndexOf("/")));
        window->close();
    }

    void GroupsFiles()
    {
        QDate const today(2026, 12, 23); // a Wednesday
        auto const name = [&](GroupBy by, QString const& file, qint64 size, QDate day, bool isFolder = false) { return GroupOf(by, file, isFolder, size, day.startOfDay(), QStringLiteral("Text"), today).name; };
        auto const old = [&](QDate day) { return name(GroupBy::Modified, {}, 0, day); };
        QCOMPARE(old(today), QStringLiteral("Today"));
        QCOMPARE(old(today.addDays(-1)), QStringLiteral("Yesterday"));
        QCOMPARE(old({ 2026, 12, 20 }), QStringLiteral("Earlier this week")); // Sunday
        QCOMPARE(old({ 2026, 12, 19 }), QStringLiteral("Last week"));
        QCOMPARE(old({ 2026, 12, 12 }), QStringLiteral("Earlier this month"));
        QCOMPARE(old({ 2026, 11, 30 }), QStringLiteral("Last month"));
        QCOMPARE(old({ 2026, 1, 1 }), QStringLiteral("Earlier this year"));
        QCOMPARE(old({ 2025, 12, 31 }), QStringLiteral("A long time ago"));
        QCOMPARE(name(GroupBy::Name, QStringLiteral("hello"), 0, today), QStringLiteral("A \u2013 H"));
        QCOMPARE(name(GroupBy::Name, QStringLiteral("7up"), 0, today), QStringLiteral("0 \u2013 9"));
        QCOMPARE(name(GroupBy::Name, QStringLiteral(".hidden"), 0, today), QStringLiteral("Other"));
        QCOMPARE(name(GroupBy::Size, {}, 0, today), QStringLiteral("Empty (0 KB)"));
        QCOMPARE(name(GroupBy::Size, {}, 10 * 1024, today), QStringLiteral("Tiny (0 \u2013 10 KB)"));
        QCOMPARE(name(GroupBy::Size, {}, 10 * 1024 + 1, today), QStringLiteral("Small (10 \u2013 100 KB)"));
        QCOMPARE(name(GroupBy::Size, {}, 0, today, true), QStringLiteral("Unspecified"));
        QCOMPARE(name(GroupBy::Type, {}, 0, today), QStringLiteral("Text"));
    }

    void FindsSettings()
    {
        auto const names = [](QString const& text) {
            QStringList found;
            for (auto const& task : FindSettings(text))
                found << task.name;
            return found;
        };
        QVERIFY(names(QStringLiteral("adjust the appearance")).contains(QStringLiteral("Adjust the appearance and performance of Windows")));
        QVERIFY(names(QStringLiteral("PERFORMANCE appear")).contains(QStringLiteral("Adjust the appearance and performance of Windows"))); // in any order
        QVERIFY(names(QStringLiteral("no such setting anywhere")).isEmpty());
        QVERIFY(names({}).isEmpty());
        for (auto const& task : SettingsTasks())
            QVERIFY2(!task.name.isEmpty() && !task.command.isEmpty(), qPrintable(task.name));
    }

    void KeepsLibraries()
    {
        QVERIFY(!Library::All().isEmpty() || Library::Usual().isEmpty());
        QDir().mkpath(Path("library/one, two%"));
        QDir().mkpath(Path("library/three"));
        auto library = Library::MakeNew({ Path("library/one, two%") });
        QCOMPARE(library.name, QStringLiteral("New Library"));
        QVERIFY(Library::Save(library));
        auto const second = Library::MakeNew();
        QCOMPARE(second.name, QStringLiteral("New Library (2)"));
        QVERIFY(second.key != library.key);
        library.folders << Path("library/three") << Path("library/gone");
        library.name = QStringLiteral("Projects");
        library.kind = Library::Kind::Music;
        library.isShown = false;
        QVERIFY(Library::Save(library));
        auto const read = Library::FindPage(library.Page());
        QVERIFY(read);
        QCOMPARE(read->folders, library.folders);
        QCOMPARE(read->Existing(), QStringList({ Path("library/one, two%"), Path("library/three") }));
        QCOMPARE(read->SaveFolder(), Path("library/one, two%"));
        QVERIFY(read->kind == Library::Kind::Music && !read->isShown);
        // Without the folder where new files go, another one takes its place.
        QDir(Path("library/one, two%")).removeRecursively();
        QCOMPARE(read->SaveFolder(), Path("library/three"));
        QVERIFY(Library::Remove(library.key));
        QVERIFY(!Library::Find(library.key));
        QVERIFY(QFileInfo::exists(Path("library/three"))); // only the library goes
    }

    // Types come from the names, or a large folder would take seconds.
    void NeverReadsFilesForTheirType()
    {
        // Wine may have given other names to the types of the user. Qt looks for changes only
        // every five seconds.
        auto const name = QMimeDatabase().mimeTypeForName(QStringLiteral("text/plain")).comment();
        QDir().mkpath(Path("types"));
        QVERIFY(::mkfifo(QFile::encodeName(Path("types/pipe.txt")).constData(), 0600) == 0); // reading it would never end
        Write("types/a.txt", "1");
        FileModel model;
        auto const root = model.setRootPath(Path("types"));
        QTRY_COMPARE(model.rowCount(root), 1); // pipes are no files
        model.sort(FileModel::Type, Qt::AscendingOrder);
        QCOMPARE(model.type(model.index(Path("types/a.txt"))), name);
    }

    // All of this needs Windows 7: see TestFileManagerSeven.
    void LibraryWindow()
    {
        if (!XdgPaths::IsSince("7"))
            QSKIP("only in Windows 7");
        QVERIFY(HasVistaExplorer());
        Write("mine/b.txt", "1");
        Write("mine/inner/x.txt", "1");
        Write("other/a.txt", "1");
        auto library = Library::MakeNew({ Path("mine"), Path("other") }, QStringLiteral("Both"));
        Library::Save(library);
        MainWindow window(ControlPlace + library.Page());
        window.setAttribute(Qt::WA_DeleteOnClose, false);
        window.show();
        QVERIFY(QTest::qWaitForWindowActive(&window));
        QCOMPARE(window.windowTitle(), QStringLiteral("Both"));
        auto* files = window.findChild<GroupedFiles*>();
        QVERIFY(files && files->isVisible() && files->HasFolders());
        // Each folder has a heading, and the files are below it.
        auto const listed = [&] {
            QStringList names;
            for (int y = 0; y < 400; ++y) {
                if (auto const index = files->indexAt({ 40, y }); index.isValid() && (names.isEmpty() || names.last() != index.siblingAtColumn(0).data().toString()))
                    names << index.siblingAtColumn(0).data().toString();
            }
            return names;
        };
        QStringList const all { QStringLiteral("inner"), QStringLiteral("b.txt"), QStringLiteral("a.txt") };
        QTRY_COMPARE(listed(), all);
        QCOMPARE(files->Groups(), GroupBy::Location);
        // A click on a heading selects what is below it, but only once it can't become a
        // double click any more, which folds it up without selecting anything.
        QTest::mouseClick(files->viewport(), Qt::LeftButton, {}, { 60, 16 });
        QVERIFY(!files->selectionModel()->hasSelection());
        QTRY_COMPARE(files->selectionModel()->selectedRows().size(), 2);
        files->selectionModel()->clearSelection();
        QTest::mouseClick(files->viewport(), Qt::LeftButton, {}, { 60, 16 });
        QTest::mouseDClick(files->viewport(), Qt::LeftButton, {}, { 60, 16 });
        QTRY_COMPARE(listed(), QStringList { QStringLiteral("a.txt") });
        QTest::qWait(QApplication::doubleClickInterval() + 100);
        QVERIFY(!files->selectionModel()->hasSelection());
        QTest::mouseClick(files->viewport(), Qt::LeftButton, {}, { 10, 16 }); // the arrow
        QTRY_COMPARE(listed(), all);
        // Any other arrangement shows the files of all folders, also those further below.
        auto const arrange = [&](QString const& text) {
            QMenu menu;
            window.findChild<LibraryBar*>()->arrange(menu);
            for (auto* action : menu.actions()) {
                if (action->text() == text)
                    action->trigger();
            }
        };
        arrange(QStringLiteral("Name"));
        QTRY_COMPARE(listed(), QStringList({ QStringLiteral("a.txt"), QStringLiteral("b.txt"), QStringLiteral("x.txt") }));
        arrange(QStringLiteral("Folder"));
        QTRY_COMPARE(listed(), all);
        // Also after it was read again
        auto* bar = window.findChild<LibraryBar*>();
        QVERIFY(bar && bar->isVisible());
        QTest::keyClick(&window, Qt::Key_F5);
        QCOMPARE(window.windowTitle(), QStringLiteral("Both"));
        QVERIFY(bar->isVisible() && files->isVisible());
        // A folder in it stays a part of it.
        auto* address = window.findChild<BreadcrumbBar*>();
        Q_EMIT address->Chosen(Path("mine/inner"));
        QCOMPARE(window.windowTitle(), QStringLiteral("inner"));
        QVERIFY(!files->isVisible());
        QTest::keyClick(&window, Qt::Key_Up, Qt::AltModifier);
        QCOMPARE(window.windowTitle(), QStringLiteral("Both"));
        QTest::keyClick(&window, Qt::Key_Up, Qt::AltModifier);
        QCOMPARE(window.windowTitle(), QStringLiteral("Libraries"));
        QTest::keyClick(&window, Qt::Key_Left, Qt::AltModifier);
        QCOMPARE(window.windowTitle(), QStringLiteral("Both"));
        // One without a folder has a page that says so.
        auto const empty = Library::MakeNew({}, QStringLiteral("Nothing"));
        Library::Save(empty);
        Q_EMIT address->Chosen(ControlPlace + empty.Page());
        QCOMPARE(window.windowTitle(), QStringLiteral("Nothing"));
        QVERIFY(!files->isVisible());
    }

    // The views of Windows XP, and its tasks at the left also with a classic scheme
    void XpHasTilesAndTasks()
    {
        if (XdgPaths::Edition() != "XP")
            QSKIP("only in Windows XP");
        QVERIFY(QDir().mkpath(Path("xp/folder")));
        Write("config/Vitre32/Settings.ini", "[Shell]\nEdition=XP\n");
        Write("xp/file.txt", "1");
        MainWindow window(Path("xp"));
        window.setAttribute(Qt::WA_DeleteOnClose, false);
        window.resize(700, 500);
        window.show();
        auto* tiles = window.findChild<FileTiles*>();
        QVERIFY(tiles);
        QTRY_VERIFY(tiles->isVisible() && tiles->model()->rowCount(tiles->rootIndex()) == 2);
        QCOMPARE(tiles->Now(), FileTiles::Look::Tiles); // as long as nobody chose another one
        QVERIFY(window.findChild<TaskPane*>()->isVisible());
        auto const choose = [&](QString const& name) {
            for (auto* action : window.findChildren<QAction*>()) {
                if (action->text().remove(QLatin1Char('&')) == name)
                    action->trigger();
            }
        };
        choose(QStringLiteral("Thumbnails"));
        QVERIFY(tiles->isVisible());
        QCOMPARE(tiles->Now(), FileTiles::Look::Thumbnails);
        choose(QStringLiteral("Details"));
        QVERIFY(!tiles->isVisible());
        // Each folder remembers its own.
        choose(QStringLiteral("Tiles"));
        MainWindow again(Path("xp"));
        again.setAttribute(Qt::WA_DeleteOnClose, false);
        again.show();
        QCOMPARE(again.findChild<FileTiles*>()->Now(), FileTiles::Look::Tiles);
        QVERIFY(again.findChild<FileTiles*>()->isVisible());
        QVERIFY(!again.grab().isNull());
    }

    void KeepsFavorites()
    {
        if (!HasVistaExplorer())
            QSKIP("only with a style of Windows Vista");
        for (auto const* name : { "favorites/one", "favorites/two" })
            QVERIFY(QDir().mkpath(Path(name)));
        auto const one = Path("favorites/one");
        auto const two = Path("favorites/two");
        auto const places = [] {
            QStringList all;
            for (auto const& entry : Favorites::All())
                all << entry.place;
            return all;
        };
        auto const standard = places();
        QVERIFY(!standard.isEmpty() && !Favorites::Has(one));
        Favorites::Add({ one, two, Path("favorites/gone") }); // which isn't there
        QCOMPARE(places(), standard + (QStringList { one, two }));
        Favorites::Add({ two }, one); // it only moves
        QCOMPARE(places(), standard + (QStringList { two, one }));
        Favorites::Rename(two, QStringLiteral("Another"));
        QCOMPARE(Favorites::All()[standard.size()].Name(), QStringLiteral("Another"));
        Favorites::Remove(standard.first());
        QVERIFY(!Favorites::Has(standard.first()));
        Favorites::Restore();
        QCOMPARE(places(), standard + (QStringList { two, one }));
        // A library and all of them can be one, but no file.
        auto const library = Library::MakeNew({ one }, QStringLiteral("Mine"));
        Library::Save(library);
        std::unique_ptr<QMimeData> const drag(Favorites::MakeDrag({ ControlPlace + library.Page() }));
        QCOMPARE(Favorites::PlacesOf(drag.get()), QStringList { ControlPlace + library.Page() });
        QVERIFY(!drag->hasUrls());
        Write("favorites/file.txt", "1");
        QMimeData files;
        files.setUrls({ QUrl::fromLocalFile(one), QUrl::fromLocalFile(Path("favorites/file.txt")) });
        QVERIFY(Favorites::PlacesOf(&files).isEmpty());
        // Shortcuts can: one of a program starts it, and one of a folder is that folder.
        auto const program = Path("favorites/Program.desktop");
        auto const folder = Path("favorites/Bin.desktop");
        Write("favorites/Program.desktop", "[Desktop Entry]\nType=Application\nName=A Program\nExec=true\n");
        Write("favorites/Bin.desktop", "[Desktop Entry]\nType=Application\nName=Bin - Shortcut\nExec=\"/usr/lib/Vitre32/FileManager\" \"trash:/\"\n");
        files.setUrls({ QUrl::fromLocalFile(program), QUrl::fromLocalFile(folder) });
        QCOMPARE(Favorites::PlacesOf(&files), (QStringList { program, TrashPlace }));
        Favorites::Add({ program });
        QCOMPARE(Favorites::All().last().Name(), QStringLiteral("A Program"));
        Favorites::Remove(program);

        // What is dropped above the first one comes before it, and the menu can remove one.
        MainWindow window(Path("favorites"));
        window.setAttribute(Qt::WA_DeleteOnClose, false);
        window.show();
        auto* pane = window.findChild<LinksPane*>();
        QVERIFY(pane);
        QPointF const at(60, XdgPaths::IsSince("7") ? 10 + 21 + 1 : 34 + 1);
        // The constructors with QPointF are too new for some systems.
        QT_WARNING_PUSH
        QT_WARNING_DISABLE_DEPRECATED
        QDragEnterEvent enter(at.toPoint(), Qt::CopyAction, drag.get(), Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(pane, &enter);
        QVERIFY(enter.isAccepted());
        QDragMoveEvent move(at.toPoint(), Qt::CopyAction, drag.get(), Qt::LeftButton, Qt::NoModifier);
        QT_WARNING_POP
        QCoreApplication::sendEvent(pane, &move);
        QVERIFY(move.isAccepted());
        QDropEvent drop(at, Qt::CopyAction, drag.get(), Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(pane, &drop);
        // Those whose folder is missing, as in a new home directory, stay in the list unseen,
        // and so does Recent Places, which only the file dialog shows.
        auto shown = places();
        shown.removeIf([](QString const& place) { return !Favorites::CanBe(place); });
        QCOMPARE(shown.first(), ControlPlace + library.Page());
        QTest::qWait(50); // the pane shows it a moment later
        QTimer::singleShot(0, this, [] {
            auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
            QVERIFY(menu);
            for (auto* action : menu->actions()) {
                if (action->text().startsWith(QLatin1String("Remove")))
                    action->trigger();
            }
            menu->close();
        });
        QContextMenuEvent ask(QContextMenuEvent::Mouse, at.toPoint(), pane->mapToGlobal(at.toPoint()));
        QCoreApplication::sendEvent(pane, &ask);
        QTRY_VERIFY(!Favorites::Has(ControlPlace + library.Page()));
    }

    void PagesOpenOnce()
    {
        if (!XdgPaths::IsSince("7"))
            QSKIP("only in Windows 7");
        auto const page = ControlPlace + QStringLiteral("Personalization");
        QVERIFY(!MainWindow::IsShown(page));
        {
            MainWindow window(page);
            window.setAttribute(Qt::WA_DeleteOnClose, false);
            window.show();
            // The question comes from another program.
            std::atomic<int> isShown = -1;
            std::thread other([&] { isShown = !OnlyOne(QStringLiteral("ControlPanelPersonalization")).Start(); });
            QTRY_VERIFY(isShown >= 0);
            other.join();
            QCOMPARE(isShown.load(), 1);
        }
        QVERIFY(!MainWindow::IsShown(page));
    }

    void RemembersItsSize()
    {
        Write("sized/a.txt", "1");
        {
            MainWindow window(Path("sized"));
            window.setAttribute(Qt::WA_DeleteOnClose, false);
            window.show();
            QVERIFY(QTest::qWaitForWindowExposed(&window));
            window.resize(711, 522);
            QTest::qWait(50);
            window.close();
        }
        MainWindow window(Path("sized"));
        window.setAttribute(Qt::WA_DeleteOnClose, false);
        QCOMPARE(window.size(), QSize(711, 522));
    }

    void WindowShowsAndCreatesFiles()
    {
        Write("w/sub/f", "x");
        Write("w/b", "12345");
        auto* window = new MainWindow(Path("w"));
        window->show();
        auto* status = window->statusBar()->findChild<QLabel*>();
        QTRY_VERIFY(status->text().startsWith(QStringLiteral("2 object(s) (")));
        QCOMPARE(window->windowTitle(), QStringLiteral("w"));

        for (auto* action : window->findChildren<QAction*>()) {
            if (action->text() == QLatin1String("&Folder"))
                action->trigger();
        }
        // Its name can be typed at once.
        QTRY_VERIFY(QFileInfo(Path("w/New Folder")).isDir());
        QTRY_VERIFY(QApplication::focusWidget() && QApplication::focusWidget()->inherits("QLineEdit"));
        QTest::keyClicks(QApplication::focusWidget(), QStringLiteral("Mine"));
        QTest::keyClick(QApplication::focusWidget(), Qt::Key_Return);
        QTRY_VERIFY(QFileInfo(Path("w/Mine")).isDir());

        // If the directory goes away, the window goes to the one above.
        QVERIFY(QDir(Path("w")).removeRecursively());
        QTRY_VERIFY(window->windowTitle() != QLatin1String("w"));
        window->close();
    }
};

QTEST_MAIN(TestFileManager)
#include "TestFileManager.moc"
