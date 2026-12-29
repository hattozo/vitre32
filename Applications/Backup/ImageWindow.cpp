// SPDX-License-Identifier: BSD-2-Clause
#include "Places.h"
#include "Runner.h"
#include "Windows.h"
#include "WizardFrame.h"

#include <LibVitreBackup/Plan.h>
#include <LibVitreExplorer/DialogFrame.h>
#include <LibVitreShell/FileDialog.h>

#include <QAbstractButton>
#include <QComboBox>
#include <QCoreApplication>
#include <QFileInfo>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QRadioButton>
#include <QStorageInfo>

namespace Vitre {

static auto const Tr = BackupText;

namespace {

class ImageWindow final : public WizardFrame {
public:
    ImageWindow()
        : WizardFrame(Tr("Create a system image"), "vitre32-system-image", { 633, 480 })
    {
        m_drives = SystemDrives(&m_problem);
        MakeWhere();
        MakeWhich();
        MakeConfirm();
        MakeWork();
        connect(this, &WizardFrame::Entered, this, &ImageWindow::Enter);
        connect(this, &WizardFrame::NextClicked, this, &ImageWindow::Next);
        Replace(Where);
    }
    QString const& Problem() const { return m_problem; }

private:
    enum Page { Where, Which, Confirm, Work };

    void MakeWhere()
    {
        auto* page = AddPage(Tr("Where do you want to save the backup?"));
        Text(page, Tr("A system image is a copy of the drives required for Windows to run. It can also include additional drives. A system image can be used to restore your computer if your hard drive or computer ever stops working; however, you can't choose individual items to restore."), 36, 68, 560);
        m_onDisk = new QRadioButton(Tr("On a &hard disk"), page);
        m_onDisk->setGeometry(36, 152, 400, 18);
        m_disk = new QComboBox(page);
        m_disk->setGeometry(56, 173, 320, 23);
        m_disk->setAccessibleName(Tr("Selected hard disk"));
        m_recent = Text(page, {}, 56, 203, 500);
        m_inFolder = new QRadioButton(Tr("In a &folder, such as one of the network"), page);
        m_inFolder->setGeometry(36, 240, 400, 18);
        m_folder = new QLineEdit(page);
        m_folder->setGeometry(56, 262, 320, 23);
        m_folder->setAccessibleName(Tr("Folder"));
        m_select = Button(page, Tr("&Select..."), 382, 262, 86);
        m_note = Note(page, 36, 330, 560, 56);
        connect(m_select, &QPushButton::clicked, this, [this] {
            UseExplorerDialogs();
            FileDialog dialog(FileDialog::Mode::Directory, this);
            if (dialog.exec() == QDialog::Accepted && !dialog.Files().isEmpty())
                m_folder->setText(dialog.Files().first());
        });
        m_places = Destinations();
        auto const plan = Backup::Plan::Load();
        for (auto const& place : m_places) {
            m_disk->addItem(place.icon, Tr("%1  %2 free").arg(place.name, SizeText(place.free)), place.root);
            if (place.Location() == plan.location)
                m_disk->setCurrentIndex(m_disk->count() - 1);
        }
        (m_places.empty() ? m_inFolder : m_onDisk)->setChecked(true);
        m_onDisk->setEnabled(!m_places.empty());
        for (auto* button : { m_onDisk, m_inFolder })
            connect(button, &QRadioButton::toggled, this, &ImageWindow::Look);
        connect(m_disk, &QComboBox::currentIndexChanged, this, &ImageWindow::Look);
        connect(m_folder, &QLineEdit::textChanged, this, &ImageWindow::Look);
        Look();
    }
    QString Target() const { return m_onDisk->isChecked() ? m_disk->currentData().toString() : m_folder->text(); }
    void Look()
    {
        m_disk->setEnabled(m_onDisk->isChecked());
        m_folder->setEnabled(m_inFolder->isChecked());
        m_select->setEnabled(m_inFolder->isChecked());
        QString recent;
        QString note;
        if (auto const target = Target(); QFileInfo(target).isDir()) {
            QProcess process;
            process.start(ImageTools(), { QStringLiteral("images"), target });
            process.waitForFinished(5000);
            auto const line = ToolLine::Parse(process.readAllStandardOutput().split('\n').first());
            if (line.kind == QLatin1String("found") && line.words.size() > 1)
                recent = line.words[1];
            qint64 used = 0;
            for (auto const& drive : m_drives)
                used += drive.isRequired ? drive.used << 20 : 0;
            QStorageInfo const volume(target);
            if (volume.device() == QStorageInfo::root().device())
                note = Tr("This drive is part of the system itself, so it can't hold a system image. Choose another one.");
            else if (volume.bytesAvailable() < used * 6 / 10)
                note = Tr("There might not be enough free space on this drive to save a backup. Delete unnecessary files or select another drive.");
            m_isPossible = volume.device() != QStorageInfo::root().device();
        } else {
            m_isPossible = false;
        }
        m_recent->setText(Tr("Most recent backup on drive:") + QStringLiteral("  ") + (recent.isEmpty() ? Tr("None") : recent));
        m_note->setText(note);
        m_note->update();
        if (Current() == Where)
            SetNextEnabled(m_isPossible);
    }

    void MakeWhich()
    {
        auto* page = AddPage(Tr("Which drives do you want to include in the backup?"));
        Text(page, Tr("The drives that are required for Windows to run will be included by default. You cannot include the drive that you are saving the backup to."), 36, 62, 560);
        m_list = new QListWidget(page);
        m_list->setGeometry(36, 108, 560, 230);
        m_list->setIconSize({ 24, 24 });
        for (auto const& drive : m_drives) {
            auto* item = new QListWidgetItem(QIcon::fromTheme(QStringLiteral("drive-harddisk")), Tr("%1  %2 used").arg(drive.Name(), SizeText(drive.used << 20)), m_list);
            item->setData(Qt::UserRole, drive.mount);
            item->setCheckState(drive.isRequired ? Qt::Checked : Qt::Unchecked);
            if (drive.isRequired)
                item->setFlags(item->flags() & ~Qt::ItemIsUserCheckable);
        }
        m_needed = Text(page, {}, 36, 350, 560);
        connect(m_list, &QListWidget::itemChanged, this, &ImageWindow::Count);
        Count();
    }
    qint64 Used() const
    {
        qint64 used = 0;
        for (std::size_t i = 0; i < m_drives.size(); ++i)
            used += m_list->item(int(i))->checkState() == Qt::Checked ? m_drives[i].used << 20 : 0;
        return used;
    }
    void Count() { m_needed->setText(Tr("Space required to save a backup of the selected drives:") + QStringLiteral("  ") + SizeText(Used())); }

    void MakeConfirm()
    {
        auto* page = AddPage(Tr("Confirm your backup settings"));
        Text(page, Tr("Backup location:"), 36, 60, 300);
        auto* icon = new QLabel(page);
        icon->setPixmap(QIcon::fromTheme(QStringLiteral("drive-harddisk")).pixmap(32, 32));
        icon->setGeometry(56, 82, 32, 32);
        m_where = Text(page, {}, 94, 90, 480);
        m_size = Text(page, {}, 36, 122, 560);
        Text(page, Tr("The following drives will be backed up:"), 36, 212, 400);
        m_chosen = new QListWidget(page);
        m_chosen->setGeometry(36, 232, 543, 113);
        m_chosen->setIconSize({ 24, 24 });
        m_chosen->setSelectionMode(QAbstractItemView::NoSelection);
        Text(page, Tr("The backup is not encrypted and should be stored in a secure location. Whoever has it can read all files of this computer."), 36, 358, 543);
    }
    void MakeWork()
    {
        auto* page = AddPage(Tr("Windows is saving the backup..."));
        m_what = Text(page, {}, 36, 66, 560);
        m_bar = new QProgressBar(page);
        m_bar->setTextVisible(false);
        m_bar->setGeometry(36, 96, 560, 16);
        m_result = Text(page, {}, 36, 132, 560);
        m_disc = Link(page, Tr("Create a system repair disc"), 36, 200);
        connect(m_disc, &QAbstractButton::clicked, this, [this] {
            accept();
            QProcess::startDetached(QCoreApplication::applicationFilePath(), { QStringLiteral("repair-disc") });
        });
        m_disc->hide();
    }

    void Enter(int page)
    {
        if (page == Where) {
            SetNextEnabled(m_isPossible);
        } else if (page == Confirm) {
            m_where->setText(m_onDisk->isChecked() ? m_disk->currentText() : Target());
            m_size->setText(Tr("The backup could take up to %1 of disk space.").arg(SizeText(Used())));
            m_chosen->clear();
            for (int i = 0; i < m_list->count(); ++i) {
                if (m_list->item(i)->checkState() == Qt::Checked)
                    m_chosen->addItem(new QListWidgetItem(m_list->item(i)->icon(), m_drives[std::size_t(i)].Name()));
            }
            SetNext(Tr("&Start backup"));
        }
    }
    void Next(int page)
    {
        if (page == Where) {
            bool const canChoose = std::any_of(m_drives.begin(), m_drives.end(), [](SystemDrive const& drive) { return !drive.isRequired; });
            Go(canChoose ? Which : Confirm);
        } else if (page == Which) {
            Go(Confirm);
        } else if (page == Confirm) {
            QStringList arguments { QStringLiteral("create"), Target() };
            for (int i = 0; i < m_list->count(); ++i) {
                if (m_list->item(i)->checkState() == Qt::Checked)
                    arguments << m_list->item(i)->data(Qt::UserRole).toString();
            }
            m_tool = RootTool::Start(this, windowTitle(), Tr("create a system image"), arguments);
            if (!m_tool)
                return;
            Go(Work);
            SetBackEnabled(false);
            SetNext({});
            SetCancel(Tr("&Stop backup"));
            connect(m_tool.get(), &RootTool::Said, this, [this](QString const& what) { m_what->setText(Said(what.toStdString())); });
            connect(m_tool.get(), &RootTool::Progressed, m_bar, &QProgressBar::setValue);
            connect(m_tool.get(), &RootTool::Finished, this, &ImageWindow::End);
        } else {
            accept();
        }
    }
    void End(bool isGood)
    {
        m_isDone = true;
        m_bar->setValue(isGood ? 100 : 0);
        m_what->setText(isGood ? Tr("The backup completed successfully.") : m_wasStopped ? Tr("The backup was cancelled.") : Tr("The backup failed."));
        m_result->setText(isGood ? Tr("To restore this computer with it, choose System Image Recovery in System Recovery Options. If this computer can't start any more, a system repair disc opens them.") : Said(m_tool->Error().toStdString()));
        m_result->setFixedHeight(60);
        m_disc->setVisible(isGood);
        SetNext(Tr("Close"));
        SetCancel({});
    }
    void reject() override
    {
        if (Current() == Work && !m_isDone) {
            if (QMessageBox::question(this, windowTitle(), Tr("Are you sure you want to stop the backup?\n\nAn incomplete backup cannot be used to restore your system, and you will need to start a new backup.")) == QMessageBox::Yes && !m_isDone) {
                m_wasStopped = true;
                m_tool->Cancel();
            }
            return;
        }
        WizardFrame::reject();
    }

    std::vector<SystemDrive> m_drives;
    std::vector<Destination> m_places;
    QString m_problem;
    std::unique_ptr<RootTool> m_tool;
    bool m_isPossible { false };
    bool m_isDone { false };
    bool m_wasStopped { false };
    QRadioButton* m_onDisk;
    QRadioButton* m_inFolder;
    QComboBox* m_disk;
    QLineEdit* m_folder;
    QPushButton* m_select;
    QLabel* m_recent;
    QLabel* m_note;
    QListWidget* m_list;
    QLabel* m_needed;
    QLabel* m_where;
    QLabel* m_size;
    QListWidget* m_chosen;
    QLabel* m_what;
    QProgressBar* m_bar;
    QLabel* m_result;
    QAbstractButton* m_disc;
};

}

void MakeSystemImage()
{
    ImageWindow window;
    if (!window.Problem().isEmpty()) {
        QMessageBox::warning(nullptr, Tr("Create a system image"), window.Problem());
        return;
    }
    window.exec();
}

}
