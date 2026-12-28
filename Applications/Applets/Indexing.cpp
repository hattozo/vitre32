// SPDX-License-Identifier: BSD-2-Clause
// "Indexing Options" (srchadmin.dll), since Windows Vista: the list of all files that the
// start menu, Explorer and Search Everything look into
#include "Widgets.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/FileIndex.h>
#include <LibVitreShell/Places.h>
#include <LibVitreWayland/ShellClient.h>

#include <QCoreApplication>
#include <QDialog>
#include <QDir>
#include <QHeaderView>
#include <QLocale>
#include <QMessageBox>
#include <QStorageInfo>
#include <QTreeWidget>

namespace Vitre {

namespace {

QString Tr(char const* text) { return QCoreApplication::translate("Vitre::Indexing", text); }

class IndexingWindow final : public QDialog {
public:
    IndexingWindow()
    {
        setAttribute(Qt::WA_DeleteOnClose);
        setWindowTitle(Tr("Indexing Options"));
        MarkAsDialog(*this);
        // The places are those of the original.
        Picture(this, "indexing-options", 23, 29);
        m_count = Text(this, {}, 88, 32, 380, 17);
        m_state = Text(this, {}, 88, 52, 380, 17);
        Text(this, Tr("Index these locations:"), 11, 101, 300, 17);
        m_places = new QTreeWidget(this);
        m_places->setGeometry(11, 124, 465, 268);
        m_places->setHeaderLabels({ Tr("Included Locations"), Tr("Free Space") });
        m_places->setRootIsDecorated(false);
        m_places->setColumnWidth(0, 300);
        m_places->setAccessibleName(Tr("Included Locations"));
        for (auto const& volume : QStorageInfo::mountedVolumes()) {
            auto const type = volume.fileSystemType();
            if (!volume.isReady() || !volume.device().startsWith("/dev/") || type == "squashfs" || volume.rootPath().startsWith(QLatin1String("/boot")))
                continue;
            // The parts of one disk, such as of Btrfs, count once.
            if (!m_places->findItems(volume.rootPath(), Qt::MatchExactly).isEmpty())
                continue;
            auto* item = new QTreeWidgetItem(m_places, { volume.rootPath() == QLatin1String("/") ? Tr("Local Disk (/)") : volume.rootPath(), Tr("%1 GB").arg(QLocale().toString(double(volume.bytesAvailable()) / (1 << 30), 'f', 1)) });
            item->setIcon(0, IconOfDisk(volume.rootPath()));
        }
        m_switch = Button(this, {}, 11, 404, 120);
        m_again = Button(this, Tr("&Rebuild"), 139, 404, 110);
        auto* close = Button(this, Tr("Close"), 366, 470, 110);
        Text(this, Tr("Only the names, sizes and dates of files are kept, in a folder that only you can read."), 11, 434, 465, 32);
        close->setDefault(true);
        connect(close, &QPushButton::clicked, this, &QDialog::close);
        connect(m_switch, &QPushButton::clicked, this, [this] {
            auto settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
            settings.Set("Search", "Index", IsOn() ? "false" : "true");
            settings.Save(XdgPaths::SettingsFile());
            Start();
        });
        connect(m_again, &QPushButton::clicked, this, [this] {
            if (QMessageBox::question(this, windowTitle(), Tr("Rebuilding the index might take a while. Until it is done, searches may be incomplete. Do you want to go on?")) != QMessageBox::Yes)
                return;
            // Without what it remembers, the service reads all disks when it starts again.
            m_index->Rebuild();
        });
        setFixedSize(487, 505);
        Start();
    }

private:
    static bool IsOn() { return ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}).GetBool("Search", "Index").value_or(true); }

    void Start()
    {
        delete m_index;
        m_index = new FileIndex(this);
        connect(m_index, &FileIndex::StatusChanged, this, &IndexingWindow::ShowState);
        connect(m_index, &FileIndex::Failed, this, &IndexingWindow::ShowState);
        if (IsOn() && FileIndex::IsPossible())
            m_index->Connect();
        ShowState();
    }

    void ShowState()
    {
        bool const isOn = IsOn();
        m_switch->setText(isOn ? Tr("&Turn Off") : Tr("&Turn On"));
        m_again->setEnabled(isOn && m_index->IsReady());
        m_places->setEnabled(isOn);
        if (!isOn || !m_index->IsConnected()) {
            m_count->setText(Tr("Indexing is not running."));
            m_state->setText(isOn ? QString() : Tr("Searches look through the folders instead, which takes longer."));
            return;
        }
        m_count->setText(Tr("%1 items indexed").arg(QLocale().toString(m_index->Files() + m_index->Folders())));
        m_state->setText(m_index->IsReady() ? Tr("Indexing complete.") : Tr("Indexing in progress. Searches might not find everything yet."));
    }

    FileIndex* m_index { nullptr };
    QLabel* m_count;
    QLabel* m_state;
    QTreeWidget* m_places;
    QPushButton* m_switch;
    QPushButton* m_again;
};

}

void ShowIndexing() { (new IndexingWindow)->show(); }

}
