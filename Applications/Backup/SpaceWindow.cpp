// SPDX-License-Identifier: BSD-2-Clause
#include "Places.h"
#include "Runner.h"
#include "Windows.h"
#include "WizardFrame.h"

#include <LibVitreBackup/Progress.h>
#include <LibVitreBackup/Store.h>
#include <LibVitreShell/Launcher.h>
#include <LibVitreShell/RootDialog.h>

#include <QAbstractButton>
#include <QCoreApplication>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QProcess>
#include <QPushButton>
#include <QRadioButton>
#include <QStorageInfo>
#include <QTreeWidget>

namespace Vitre {

static auto const Tr = BackupText;

namespace {

class SpaceWindow final : public WizardFrame {
public:
    SpaceWindow()
        : WizardFrame(Tr("Manage Windows Backup disk space"), "vitre32-backup-restore", { 627, 427 })
        , m_plan(Backup::Plan::Load())
    {
        auto* page = AddPage(Tr("Select how disk space is used by Windows Backup"));
        Text(page, Tr("Backup location:"), 36, 58, 200);
        auto* icon = new QLabel(page);
        icon->setPixmap(QIcon::fromTheme(QStringLiteral("drive-harddisk")).pixmap(32, 32));
        icon->setGeometry(72, 92, 32, 32);
        auto const name = QString::fromStdString(m_plan.location.name);
        auto* where = Text(page, {}, 116, 86, 200);
        where->setText(where->fontMetrics().elidedText(name, Qt::ElideMiddle, 160));
        where->setToolTip(name);
        connect(Link(page, Tr("Browse"), 116, 105), &QAbstractButton::clicked, this, [this] {
            Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/FileManager"), QString::fromStdString(m_plan.location.Root().string()) });
        });
        Text(page, Tr("Space usage summary:"), 352, 58, 150);
        connect(Link(page, Tr("Refresh"), 549, 58), &QAbstractButton::clicked, this, &SpaceWindow::Refresh);
        int y = 86;
        for (auto const& [name, label] : { std::pair { Tr("Data file backup:"), &m_files }, { Tr("System image:"), &m_images }, { Tr("Other Files:"), &m_other }, { Tr("Free space:"), &m_free }, { Tr("Total size:"), &m_all } }) {
            Text(page, name, 352, y, 130);
            *label = Text(page, {}, 480, y, 108);
            (*label)->setAlignment(Qt::AlignRight | Qt::AlignTop);
            y += 15;
        }
        Heading(page, Tr("Data file backup"), 36, 180, 551);
        Text(page, Tr("You can free up disk space by deleting older data file backups."), 62, 208, 380);
        m_view = Button(page, Tr("&View backups..."), 468, 212, 120);
        connect(m_view, &QPushButton::clicked, this, &SpaceWindow::ShowSets);
        Heading(page, Tr("System image"), 36, 246, 551);
        Text(page, Tr("You can free up disk space by changing how Windows retains older system images."), 62, 274, 380);
        connect(Button(page, Tr("&Change settings..."), 468, 278, 120), &QPushButton::clicked, this, &SpaceWindow::ChangeImages);
        Replace(0);
        SetNext({});
        SetCancel(Tr("Close"));
        Refresh();
    }

private:
    void Refresh()
    {
        auto const root = m_plan.location.Root();
        qint64 files = 0;
        for (auto const& set : Backup::Store(root).Sets())
            files += qint64(set.bytes);
        qint64 images = 0;
        QProcess process;
        process.start(ImageTools(), { QStringLiteral("images"), QString::fromStdString(root.string()) });
        process.waitForFinished(5000);
        for (auto const& line : process.readAllStandardOutput().split('\n')) {
            if (auto const parsed = ToolLine::Parse(line); parsed.kind == QLatin1String("found") && parsed.words.size() > 4)
                images += parsed.words[4].toLongLong();
        }
        QStorageInfo const volume(QString::fromStdString(root.string()));
        auto const all = std::max<qint64>(0, volume.bytesTotal()), free = std::max<qint64>(0, volume.bytesAvailable());
        m_files->setText(SizeText(files));
        m_images->setText(SizeText(images));
        m_other->setText(SizeText(std::max<qint64>(0, all - free - files - images)));
        m_free->setText(SizeText(free));
        m_all->setText(SizeText(all));
        m_view->setEnabled(files > 0);
    }

    void ShowSets()
    {
        QDialog dialog(this);
        dialog.setWindowTitle(Tr("Delete Backups"));
        dialog.setFixedSize(470, 320);
        Text(&dialog, Tr("Deleting previous backups will free up space on your backup location. All files backed up during the selected period will be deleted."), 16, 14, 438);
        auto* list = new QTreeWidget(&dialog);
        list->setGeometry(16, 54, 438, 210);
        list->setRootIsDecorated(false);
        list->setHeaderLabels({ Tr("Backup Period"), Tr("Size") });
        list->setColumnWidth(0, 330);
        auto const fill = [&] {
            list->clear();
            auto sets = Backup::Store(m_plan.location.Root()).Sets();
            std::reverse(sets.begin(), sets.end());
            for (auto const& set : sets) {
                auto* item = new QTreeWidgetItem(list, { Tr("%1 to %2").arg(DateText(set.first), DateText(set.last)), SizeText(qint64(set.bytes)) });
                item->setData(0, Qt::UserRole, QString::fromStdString(set.name));
            }
        };
        fill();
        auto* remove = Button(&dialog, Tr("&Delete"), 278, 280, 84);
        remove->setEnabled(false);
        connect(list, &QTreeWidget::itemSelectionChanged, &dialog, [&] { remove->setEnabled(list->currentItem() && list->currentItem()->isSelected()); });
        connect(remove, &QPushButton::clicked, &dialog, [&] {
            if (QMessageBox::warning(&dialog, dialog.windowTitle(), Tr("Are you sure you want to delete the backup from this period? This can't be undone.\n\n%1").arg(list->currentItem()->text(0)), QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
                return;
            // Not while one is written
            Backup::OnlyOneRun const only;
            if (!only || !Backup::Store(m_plan.location.Root()).Remove(list->currentItem()->data(0, Qt::UserRole).toString().toStdString()))
                QMessageBox::warning(&dialog, dialog.windowTitle(), only ? Tr("Windows could not delete some files or directories.") : Tr("Windows Backup is currently busy doing a backup, restore or deletion.  Please wait or close the other window."));
            fill();
            Refresh();
        });
        connect(Button(&dialog, Tr("Close"), 370, 280, 84), &QPushButton::clicked, &dialog, &QDialog::accept);
        dialog.exec();
    }

    void ChangeImages()
    {
        QDialog dialog(this);
        dialog.setWindowTitle(Tr("Windows Backup"));
        dialog.setFixedSize(470, 190);
        Text(&dialog, Tr("Select how Windows retains older system images"), 16, 14, 438);
        auto* several = new QRadioButton(Tr("Keep the three latest system images"), &dialog);
        several->setGeometry(16, 48, 440, 18);
        auto* one = new QRadioButton(Tr("Keep only the latest system image and minimize space used by backup"), &dialog);
        one->setGeometry(16, 74, 440, 18);
        (m_plan.keepsOneImage ? one : several)->setChecked(true);
        Text(&dialog, Tr("Older ones are deleted now, and after each system image that is made by the schedule."), 16, 104, 438, true);
        connect(Button(&dialog, Tr("OK"), 278, 150, 84), &QPushButton::clicked, &dialog, &QDialog::accept);
        connect(Button(&dialog, Tr("Cancel"), 370, 150, 84), &QPushButton::clicked, &dialog, &QDialog::reject);
        if (dialog.exec() != QDialog::Accepted)
            return;
        auto next = m_plan;
        next.keepsOneImage = one->isChecked();
        if (!RootDialog::Run(this, windowTitle(), Tr("delete older system images"), { ImageTools(), QStringLiteral("remove"), ImageTarget(m_plan.location), next.keepsOneImage ? QStringLiteral("1") : QStringLiteral("3") }))
            return;
        if (ScheduleImage(this, next, m_plan)) {
            next.Save();
            m_plan = next;
        }
        Refresh();
    }

    Backup::Plan m_plan;
    QLabel* m_files;
    QLabel* m_images;
    QLabel* m_other;
    QLabel* m_free;
    QLabel* m_all;
    QPushButton* m_view;
};

}

void ManageSpace()
{
    if (Backup::Plan::Load().location.Root().empty()) {
        QMessageBox::warning(nullptr, Tr("Windows Backup"), Tr("The backup location cannot be found."));
        return;
    }
    SpaceWindow window;
    window.exec();
}

}
