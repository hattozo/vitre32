// SPDX-License-Identifier: BSD-2-Clause
// Disk Cleanup, with what takes space on a system like this one
#include "Widgets.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/Launcher.h>
#include <LibVitreShell/Places.h>
#include <LibVitreShell/RootDialog.h>
#include <LibVitreShell/TrashCan.h>
#include <LibVitreWayland/ShellClient.h>

#include <QApplication>
#include <QDateTime>
#include <QDialog>
#include <QDir>
#include <QDirIterator>
#include <QGroupBox>
#include <QHeaderView>
#include <QLocale>
#include <QMessageBox>
#include <QPointer>
#include <QStandardPaths>
#include <QTabWidget>
#include <QThreadPool>
#include <QTreeWidget>

#include <functional>

namespace Vitre {

namespace {

QString Tr(char const* text) { return QCoreApplication::translate("Vitre::Cleanup", text); }

QString Size(qint64 bytes)
{
    if (bytes < 1024)
        return Tr("%1 bytes").arg(bytes);
    return QLocale().formattedDataSize(bytes, 2, QLocale::DataSizeTraditionalFormat).replace(QLatin1String("kB"), QLatin1String("KB"));
}

struct Kind {
    QString name;
    char const* icon;
    QString text;
    QStringList directories; // whose content goes
    bool byDefault;
    int olderThan; // days since a file was last used, or 0 for all
    enum { Plain, Trash, Packages } way { Plain };
};

QList<Kind> Kinds()
{
    auto const cache = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation);
    auto const state = QDir::homePath() + QStringLiteral("/.local/state/Vitre32");
    QList<Kind> kinds {
        { Tr("Temporary Internet Files"), "text-html", Tr("Web browsers keep pages and pictures on your disk, to show them faster the next time. Your personalized settings are left intact. Close the browsers first."),
            { cache + QStringLiteral("/mozilla"), cache + QStringLiteral("/chromium"), cache + QStringLiteral("/google-chrome"), cache + QStringLiteral("/BraveSoftware") }, true, 0 },
        { Tr("Recycle Bin"), "user-trash", Tr("The Recycle Bin contains files you have deleted from your computer. These files are not permanently removed until you empty the Recycle Bin."), {}, false, 0, Kind::Trash },
        { Tr("Temporary files"), "text-x-generic", Tr("Programs sometimes store temporary information. Disk Cleanup deletes what has not been used for more than a week."), { cache }, false, 7 },
        { Tr("Thumbnails"), "image-x-generic", Tr("Small copies of your pictures and videos, to show them quickly when you open a folder. They are made again as needed."), { cache + QStringLiteral("/thumbnails") }, true, 0 },
        { Tr("Crash reports and old logs"), "text-x-generic", Tr("What programs wrote about themselves and about their crashes more than a week ago."), { QDir::homePath() + QStringLiteral("/.cache/abrt"), state }, true, 7 },
    };
    if (QDir(QStringLiteral("/var/cache/pacman/pkg")).exists() || QDir(QStringLiteral("/var/cache/apt/archives")).exists() || QDir(QStringLiteral("/var/cache/dnf")).exists())
        kinds << Kind { Tr("Downloaded packages"), "package-x-generic", Tr("Packages of programs that are already installed. You only need them to go back to an earlier version without the Internet. Deleting them needs the password of an administrator."),
            { QStringLiteral("/var/cache/pacman/pkg"), QStringLiteral("/var/cache/apt/archives"), QStringLiteral("/var/cache/dnf") }, false, 0, Kind::Packages };
    return kinds;
}

// Files that count, without following links
void ForEachFile(Kind const& kind, std::function<void(QFileInfo const&)> const& found)
{
    auto const limit = QDateTime::currentDateTime().addDays(-kind.olderThan);
    for (auto const& directory : kind.directories) {
        if (QFileInfo(directory).isSymLink())
            continue;
        QDirIterator it(directory, QDir::Files | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            it.next();
            auto const file = it.fileInfo();
            if (kind.olderThan > 0 && std::max(file.lastModified(), file.lastRead()) > limit)
                continue;
            found(file);
        }
    }
}

qint64 SizeOf(Kind const& kind)
{
    qint64 size = 0;
    if (kind.way == Kind::Trash) {
        for (auto const& item : TrashCan::Items()) {
            QFileInfo const file(item.path);
            if (!file.isDir() || file.isSymLink()) {
                size += file.size();
                continue;
            }
            QDirIterator it(item.path, QDir::Files | QDir::Hidden | QDir::System, QDirIterator::Subdirectories);
            while (it.hasNext()) {
                it.next();
                size += it.fileInfo().size();
            }
        }
        return size;
    }
    ForEachFile(kind, [&](QFileInfo const& file) { size += file.isSymLink() ? 0 : file.size(); });
    return size;
}

class CleanupWindow final : public QDialog {
public:
    CleanupWindow()
        : m_kinds(Kinds())
    {
        setWindowTitle(Tr("Disk Cleanup"));
        setWindowIcon(QIcon::fromTheme(QStringLiteral("disk-cleanup"), QIcon::fromTheme(QStringLiteral("drive-harddisk"))));
        setFixedSize(374, 440);
        auto* tabs = new QTabWidget(this);
        tabs->setGeometry(6, 7, 362, 397);
        tabs->addTab(MakeMainPage(), Tr("Disk Cleanup"));
        tabs->addTab(MakeMorePage(), Tr("More Options"));
        auto* ok = Button(this, Tr("OK"), 212, 411);
        auto* cancel = Button(this, Tr("Cancel"), 293, 411);
        ok->setDefault(true);
        QObject::connect(ok, &QPushButton::clicked, this, &CleanupWindow::Clean);
        QObject::connect(cancel, &QPushButton::clicked, this, &QDialog::close);
        MarkAsDialog(*this);
    }

private:
    QWidget* MakeMainPage()
    {
        auto* page = new QWidget;
        Picture(page, "drive-harddisk", 13, 10);
        m_intro = Text(page, Tr("Disk Cleanup is calculating how much space you will be able to free."), 55, 13, 286, 32);
        auto* title = Text(page, Tr("&Files to delete:"), 13, 51, 200);
        m_list = new QTreeWidget(page);
        title->setBuddy(m_list);
        m_list->setGeometry(13, 69, 332, 96);
        m_list->setHeaderHidden(true);
        m_list->setRootIsDecorated(false);
        m_list->setColumnCount(2);
        m_list->setIconSize({ 16, 16 });
        m_list->header()->setStretchLastSection(false);
        m_list->header()->setSectionResizeMode(0, QHeaderView::Stretch);
        m_list->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
        m_list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        for (auto const& kind : std::as_const(m_kinds)) {
            auto* item = new QTreeWidgetItem(m_list, { kind.name, Tr("...") });
            item->setIcon(0, QIcon::fromTheme(QLatin1String(kind.icon)));
            item->setCheckState(0, kind.byDefault ? Qt::Checked : Qt::Unchecked);
            item->setTextAlignment(1, Qt::AlignRight | Qt::AlignVCenter);
        }
        Text(page, Tr("Total amount of disk space you gain:"), 13, 172, 230);
        m_gain = Text(page, {}, 235, 172, 100);
        m_gain->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        auto* box = new QGroupBox(Tr("Description"), page);
        box->setGeometry(13, 192, 332, 146);
        m_text = Text(box, {}, 9, 19, 314, 84);
        m_view = Button(box, Tr("&View Files"), 232, 114, 88);
        QObject::connect(m_view, &QPushButton::clicked, this, [this] {
            auto const& kind = m_kinds[std::max(0, m_list->indexOfTopLevelItem(m_list->currentItem()))];
            auto const program = QCoreApplication::applicationDirPath() + QStringLiteral("/FileManager");
            if (kind.way == Kind::Trash) {
                Launcher::Run({ program, TrashPlace });
                return;
            }
            for (auto const& directory : kind.directories) {
                if (QDir(directory).exists()) {
                    Launcher::Run({ program, directory });
                    return;
                }
            }
        });
        QObject::connect(m_list, &QTreeWidget::currentItemChanged, this, [this] { m_text->setText(m_kinds[std::max(0, m_list->indexOfTopLevelItem(m_list->currentItem()))].text); });
        QObject::connect(m_list, &QTreeWidget::itemChanged, this, [this] { ShowGain(); });
        m_list->setCurrentItem(m_list->topLevelItem(0));
        // Counting takes a while.
        for (int i = 0; i < m_kinds.size(); ++i) {
            QThreadPool::globalInstance()->start([self = QPointer(this), kind = m_kinds[i], i] {
                auto const size = SizeOf(kind);
                QMetaObject::invokeMethod(qApp, [self, size, i] {
                    if (self)
                        self->SetSize(i, size);
                });
            });
        }
        return page;
    }
    QWidget* MakeMorePage()
    {
        auto* page = new QWidget;
        (new QGroupBox(Tr("Programs and Features"), page))->setGeometry(13, 12, 332, 92);
        Picture(page, "add-remove-programs", 24, 36);
        Text(page, Tr("You can free more disk space by removing programs that you do not use."), 66, 34, 268, 32);
        auto* clean = Button(page, Tr("&Clean up..."), 250, 72, 84);
        QObject::connect(clean, &QPushButton::clicked, this, [] { Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/PackageManager") }); });
        return page;
    }
    void SetSize(int number, qint64 size)
    {
        auto* item = m_list->topLevelItem(number);
        QSignalBlocker const blocker(m_list);
        item->setText(1, Size(size));
        item->setData(1, Qt::UserRole, size);
        ++m_known;
        ShowGain();
        if (m_known < m_kinds.size())
            return;
        qint64 all = 0;
        for (int i = 0; i < m_kinds.size(); ++i)
            all += m_list->topLevelItem(i)->data(1, Qt::UserRole).toLongLong();
        m_intro->setText(Tr("You can use Disk Cleanup to free up to %1 of disk space on (%2).").arg(Size(all), QStringLiteral("/")));
    }
    void ShowGain()
    {
        qint64 gain = 0;
        for (int i = 0; i < m_kinds.size(); ++i) {
            if (m_list->topLevelItem(i)->checkState(0) == Qt::Checked)
                gain += m_list->topLevelItem(i)->data(1, Qt::UserRole).toLongLong();
        }
        m_gain->setText(Size(gain));
    }
    void Clean()
    {
        QList<Kind> chosen;
        for (int i = 0; i < m_kinds.size(); ++i) {
            if (m_list->topLevelItem(i)->checkState(0) == Qt::Checked)
                chosen << m_kinds[i];
        }
        if (chosen.isEmpty()) {
            close();
            return;
        }
        QMessageBox question(QMessageBox::Question, windowTitle(), Tr("Are you sure you want to permanently delete these files?"), QMessageBox::NoButton, this);
        auto* yes = question.addButton(Tr("Delete Files"), QMessageBox::AcceptRole);
        question.setDefaultButton(question.addButton(QMessageBox::Cancel));
        question.exec();
        if (question.clickedButton() != yes)
            return;
        QApplication::setOverrideCursor(Qt::WaitCursor);
        bool hasPackages = false;
        for (auto const& kind : std::as_const(chosen)) {
            if (kind.way == Kind::Trash) {
                for (auto const& item : TrashCan::Items())
                    TrashCan::Delete(item);
            } else if (kind.way == Kind::Packages) {
                hasPackages = true;
            } else {
                QStringList files;
                ForEachFile(kind, [&](QFileInfo const& file) { files << file.filePath(); });
                for (auto const& file : std::as_const(files))
                    QFile::remove(file);
            }
        }
        QApplication::restoreOverrideCursor();
        if (hasPackages) {
            // Each only deletes what it can fetch again.
            auto const script = QStringLiteral("if command -v pacman >/dev/null; then yes | pacman -Scc; elif command -v apt-get >/dev/null; then apt-get clean; elif command -v dnf >/dev/null; then dnf clean packages; fi");
            RootDialog::Run(this, windowTitle(), Tr("delete downloaded packages"), { QStringLiteral("sh"), QStringLiteral("-c"), script });
        }
        close();
    }

    QList<Kind> m_kinds;
    QLabel* m_intro;
    QTreeWidget* m_list;
    QLabel* m_gain;
    QLabel* m_text;
    QPushButton* m_view;
    int m_known { 0 };
};

}

void ShowCleanup()
{
    auto* window = new CleanupWindow;
    window->setAttribute(Qt::WA_DeleteOnClose);
    window->show();
}

}
