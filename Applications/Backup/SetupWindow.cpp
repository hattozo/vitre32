// SPDX-License-Identifier: BSD-2-Clause
#include "Places.h"
#include "Runner.h"
#include "Windows.h"
#include "WizardFrame.h"

#include <LibVitreBackup/Progress.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreExplorer/DialogFrame.h>
#include <LibVitreShell/FileDialog.h>
#include <LibVitreShell/Libraries.h>

#include <QApplication>
#include <QAbstractButton>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QEventLoop>
#include <QFileInfo>
#include <QHeaderView>
#include <QLabel>
#include <QLocale>
#include <QMessageBox>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QRadioButton>
#include <QStorageInfo>
#include <QTimer>
#include <QTreeWidget>

#include <algorithm>
#include <csignal>
#include <unistd.h>

namespace Vitre {

static auto const Tr = BackupText;
using Backup::Plan;
using Often = Backup::Schedule::Often;

namespace {

constexpr QSize s_page(615, 436);

QTreeWidget* AddList(QWidget* page, QStringList const& titles, QList<int> const& widths, QRect const& place)
{
    auto* list = new QTreeWidget(page);
    list->setGeometry(place);
    list->setHeaderLabels(titles);
    list->setRootIsDecorated(false);
    list->setUniformRowHeights(true);
    for (int i = 0; i < widths.size(); ++i)
        list->setColumnWidth(i, widths[i]);
    return list;
}

// "How often do you want to back up?"
class ScheduleWindow final : public WizardFrame {
public:
    ScheduleWindow(Backup::Schedule schedule, QWidget* parent)
        : WizardFrame(Tr("Set up backup"), "vitre32-backup", s_page, parent)
        , m_schedule(schedule)
    {
        auto* page = AddPage(Tr("How often do you want to back up?"));
        Text(page, Tr("Files that have changed and new files that have been created since your last backup will be added to your backup according to the schedule you set below."), 38, 62, 540);
        m_runs = new QCheckBox(Tr("Run backup on a &schedule (recommended)"), page);
        m_runs->setGeometry(38, 118, 500, 18);
        m_runs->setChecked(schedule.often != Often::Off);
        auto const add = [&](QString const& text, int y) {
            auto* label = Text(page, text, 38, y + 4, 84);
            auto* box = new QComboBox(page);
            box->setGeometry(126, y, 219, 23);
            label->setBuddy(box);
            box->setAccessibleName(text);
            label->setTextFormat(Qt::AutoText);
            return box;
        };
        m_often = add(Tr("&How often:"), 152);
        m_day = add(Tr("&What day:"), 193);
        m_hour = add(Tr("What &time:"), 238);
        m_often->addItem(Tr("Daily"), int(Often::Daily));
        m_often->addItem(Tr("Weekly"), int(Often::Weekly));
        m_often->addItem(Tr("Monthly"), int(Often::Monthly));
        m_often->setCurrentIndex(m_often->findData(int(schedule.often == Often::Off ? Often::Weekly : schedule.often)));
        for (int hour = 0; hour < 24; ++hour)
            m_hour->addItem(HourText(hour), hour);
        m_hour->setCurrentIndex(schedule.hour);
        auto const fill = [this] {
            auto const often = Often(m_often->currentData().toInt());
            m_day->clear();
            Backup::Schedule one { often, 0, 0 };
            for (one.day = often == Often::Monthly ? 1 : 0; often != Often::Daily && one.day <= (often == Often::Monthly ? 28 : 6); ++one.day)
                m_day->addItem(DayText(one), one.day);
            m_day->setCurrentIndex(std::max(0, m_day->findData(m_schedule.day)));
        };
        auto const enable = [this] {
            m_often->setEnabled(m_runs->isChecked());
            m_day->setEnabled(m_runs->isChecked() && m_day->count());
            m_hour->setEnabled(m_runs->isChecked());
        };
        connect(m_often, &QComboBox::currentIndexChanged, this, [fill, enable] { fill(), enable(); });
        connect(m_runs, &QCheckBox::toggled, this, enable);
        fill();
        enable();
        SetBackEnabled(false);
        SetNext(Tr("OK"));
        connect(this, &WizardFrame::NextClicked, this, &QDialog::accept);
    }
    Backup::Schedule Schedule() const { return { m_runs->isChecked() ? Often(m_often->currentData().toInt()) : Often::Off, m_day->currentData().toInt(), m_hour->currentData().toInt() }; }

private:
    Backup::Schedule m_schedule;
    QCheckBox* m_runs;
    QComboBox* m_often;
    QComboBox* m_day;
    QComboBox* m_hour;
};

class SetupWindow final : public WizardFrame {
public:
    explicit SetupWindow(QWidget* parent)
        : WizardFrame(Tr("Set up backup"), "vitre32-backup", s_page, parent)
        , m_plan(Plan::Load())
        , m_before(m_plan)
    {
        if (!m_before.IsSet()) {
            m_plan.hasImage = false;
            m_plan.schedule = {};
        }
        m_drives = SystemDrives(&m_imageProblem);
        MakePlaces();
        MakeKinds();
        MakeItems();
        MakeReview();
        connect(this, &WizardFrame::Entered, this, &SetupWindow::Enter);
        connect(this, &WizardFrame::NextClicked, this, &SetupWindow::Next);
        Replace(Place);
        Refresh();
    }
    bool RunsNow() const { return !m_before.IsSet(); }

private:
    enum Page { Place, Kind, Items, Review };

    void MakePlaces()
    {
        auto* page = AddPage(Tr("Select where you want to save your backup"));
        Text(page, Tr("We recommend that you save your backup on an external hard drive."), 36, 58, 545);
        Text(page, Tr("Save &backup on:").remove(QLatin1Char('&')), 36, 104, 300);
        m_places = AddList(page, { Tr("Backup Destination"), Tr("Free Space"), Tr("Total Size") }, { 350, 81, 81 }, { 36, 122, 543, 168 });
        m_places->setIconSize({ 24, 24 });
        auto* refresh = Button(page, Tr("&Refresh"), 36, 305, 86);
        connect(refresh, &QPushButton::clicked, this, &SetupWindow::Refresh);
        auto* other = Button(page, Tr("Sa&ve in a folder..."), 423, 305, 156);
        connect(other, &QPushButton::clicked, this, &SetupWindow::ChooseFolder);
        m_note = Note(page, 36, 332, 539, 56);
        connect(m_places, &QTreeWidget::itemSelectionChanged, this, &SetupWindow::Look);
        connect(m_places, &QTreeWidget::itemDoubleClicked, this, [this] { Next(Place); });
    }

    void MakeKinds()
    {
        auto* page = AddPage(Tr("What do you want to back up?"));
        m_usual = new QRadioButton(Tr("Let Windows choose (recommended)"), page);
        m_usual->setGeometry(38, 63, 500, 18);
        Text(page, m_imageProblem.isEmpty() ? Tr("Windows will back up data files saved in libraries, on the desktop, and in all other folders of your own. Windows will also create a system image, which can be used to restore your computer if it stops working. These items will be backed up on a regular schedule.") : Tr("Windows will back up data files saved in libraries, on the desktop, and in all other folders of your own. These items will be backed up on a regular schedule."), 56, 87, 525);
        auto* why = Link(page, Tr("How does Windows choose what files to back up?"), 56, 150);
        connect(why, &QAbstractButton::clicked, this, &SetupWindow::Explain);
        m_mine = new QRadioButton(Tr("Let me choose"), page);
        m_mine->setGeometry(38, 185, 500, 18);
        Text(page, Tr("You can select libraries and folders and whether to include a system image in the backup. The items you choose will be backed up on a regular schedule."), 56, 209, 510);
        bool const isUsual = !m_before.IsSet() || (m_plan.items.empty() && m_plan.hasImage == m_imageProblem.isEmpty());
        (isUsual ? m_usual : m_mine)->setChecked(true);
    }

    void MakeItems()
    {
        auto* page = AddPage(Tr("What do you want to back up?"));
        Text(page, Tr("Select the check box of the items that you want to include in the backup."), 36, 62, 545);
        auto* why = Link(page, Tr("What files are excluded by default from the backup?"), 36, 80);
        connect(why, &QAbstractButton::clicked, this, &SetupWindow::Explain);
        m_items = new QTreeWidget(page);
        m_items->setGeometry(36, 114, 543, 205);
        m_items->setHeaderHidden(true);
        auto* data = new QTreeWidgetItem(m_items, { Tr("Data Files") });
        data->setIcon(0, QIcon::fromTheme(QStringLiteral("system-users")));
        auto* own = Add(data, Tr("All of my files"), QDir::homePath(), QStringLiteral("user-home"));
        for (auto const& library : Library::All()) {
            auto* item = new QTreeWidgetItem(data, { Tr("%1 library").arg(library.name) });
            item->setIcon(0, library.Icon());
            for (auto const& folder : library.folders)
                Add(item, QFileInfo(folder).fileName(), folder, QStringLiteral("folder"));
            item->setFlags(item->flags() | Qt::ItemIsUserCheckable | Qt::ItemIsAutoTristate);
        }
        auto* computer = new QTreeWidgetItem(m_items, { Tr("Computer") });
        computer->setIcon(0, QIcon::fromTheme(QStringLiteral("computer")));
        Add(computer, Tr("Local Disk (/)"), QStringLiteral("/"), QStringLiteral("drive-harddisk"));
        // What was chosen before may lie deeper.
        for (auto const& item : m_plan.items) {
            auto const path = QString::fromStdString(item.string());
            if (!Find(path))
                Add(computer, path, path, QStringLiteral("folder"));
        }
        data->setExpanded(true);
        computer->setExpanded(true);
        m_isFilling = true;
        for (QTreeWidgetItemIterator it(m_items); *it; ++it) {
            if (auto const path = (*it)->data(0, Qt::UserRole).toString(); !path.isEmpty())
                (*it)->setCheckState(0, std::ranges::find(m_plan.items, std::filesystem::path(path.toStdString())) != m_plan.items.end() ? Qt::Checked : Qt::Unchecked);
        }
        if (m_plan.items.empty())
            own->setCheckState(0, Qt::Checked);
        m_isFilling = false;
        connect(m_items, &QTreeWidget::itemExpanded, this, &SetupWindow::Fill);
        connect(m_items, &QTreeWidget::itemChanged, this, [this] {
            if (!m_isFilling && Current() == Items)
                SetNextEnabled(!Chosen().empty() || m_image->isChecked());
        });
        QStringList names;
        for (auto const& drive : m_drives) {
            if (drive.isRequired)
                names << drive.Name();
        }
        m_image = new QCheckBox(Tr("Include a &system image of drives: %1").arg(names.join(QStringLiteral(", "))), page);
        m_image->setGeometry(36, 331, 545, 20);
        m_image->setEnabled(m_imageProblem.isEmpty());
        m_image->setChecked(m_plan.hasImage && m_imageProblem.isEmpty());
        connect(m_image, &QCheckBox::clicked, this, [this] { SetNextEnabled(!Chosen().empty() || m_image->isChecked()); });
        Text(page, m_imageProblem.isEmpty() ? Tr("A system image is a copy of the drives required for Windows to run. You can use it to restore your computer if it stops working.") : m_imageProblem, 54, 354, 520);
    }

    void MakeReview()
    {
        auto* page = AddPage(Tr("Review your backup settings"));
        Text(page, Tr("Backup Location:"), 38, 65, 140);
        m_where = Text(page, {}, 187, 65, 400);
        Text(page, Tr("Backup Summary:"), 38, 93, 140);
        m_summary = AddList(page, { Tr("Items"), Tr("Included in backup") }, { 322, 187 }, { 38, 121, 539, 158 });
        Text(page, Tr("Schedule:"), 38, 299, 140);
        m_when = Text(page, {}, 187, 299, 280);
        m_change = Link(page, Tr("Change schedule"), 0, 299);
        connect(m_change, &QAbstractButton::clicked, this, [this] {
            ScheduleWindow window(m_plan.schedule, this);
            if (window.exec() == QDialog::Accepted) {
                m_plan.schedule = window.Schedule();
                m_plan.isPaused = false;
                ShowReview();
            }
        });
        m_warning = Note(page, 38, 334, 539, 56);
    }

    QTreeWidgetItem* Add(QTreeWidgetItem* parent, QString const& name, QString const& path, QString const& icon)
    {
        auto* item = new QTreeWidgetItem(parent, { name });
        item->setIcon(0, QIcon::fromTheme(icon));
        item->setData(0, Qt::UserRole, path);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(0, Qt::Unchecked);
        if (!QDir(path).entryList(QDir::Dirs | QDir::NoDotAndDotDot).isEmpty())
            item->setChildIndicatorPolicy(QTreeWidgetItem::ShowIndicator);
        return item;
    }
    QTreeWidgetItem* Find(QString const& path) const
    {
        for (QTreeWidgetItemIterator it(m_items); *it; ++it) {
            if ((*it)->data(0, Qt::UserRole).toString() == path)
                return *it;
        }
        return nullptr;
    }
    // The folders in one that is opened
    void Fill(QTreeWidgetItem* item)
    {
        QDir const folder(item->data(0, Qt::UserRole).toString());
        if (item->childCount() || item->data(0, Qt::UserRole).toString().isEmpty())
            return;
        m_isFilling = true;
        for (auto const& name : folder.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::IgnoreCase))
            Add(item, name, folder.filePath(name), QStringLiteral("folder"));
        if (!item->childCount())
            item->setChildIndicatorPolicy(QTreeWidgetItem::DontShowIndicatorWhenChildless);
        m_isFilling = false;
    }
    std::vector<std::filesystem::path> Chosen() const
    {
        std::vector<std::filesystem::path> chosen;
        for (QTreeWidgetItemIterator it(m_items); *it; ++it) {
            std::filesystem::path const path = (*it)->data(0, Qt::UserRole).toString().toStdString();
            if (!path.empty() && (*it)->checkState(0) == Qt::Checked && std::ranges::find(chosen, path) == chosen.end())
                chosen.push_back(path);
        }
        return chosen;
    }

    void Refresh()
    {
        m_places->clear();
        m_found = Destinations();
        if (m_folder)
            m_found.push_back(*m_folder);
        bool isFirst = true;
        for (auto const& place : m_found) {
            auto* item = new QTreeWidgetItem(m_places, { place.name + (isFirst && place.isRemovable ? QLatin1Char(' ') + Tr("[Recommended]") : QString()), SizeText(place.free), SizeText(place.all) });
            item->setIcon(0, place.icon);
            item->setSizeHint(0, { 0, 32 });
            if (place.Location() == m_plan.location || (isFirst && !m_plan.IsSet()))
                m_places->setCurrentItem(item);
            isFirst = false;
        }
        if (!m_places->currentItem() && m_places->topLevelItemCount())
            m_places->setCurrentItem(m_places->topLevelItem(m_folder ? m_places->topLevelItemCount() - 1 : 0));
        Look();
    }
    Destination const* Place_() const
    {
        int const index = m_places->indexOfTopLevelItem(m_places->currentItem());
        return index >= 0 && std::size_t(index) < m_found.size() ? &m_found[std::size_t(index)] : nullptr;
    }
    void Look()
    {
        auto const* place = Place_();
        m_note->setText(m_found.empty() ? Tr("Windows Backup could not find any drives to save backups on. Connect one and click Refresh, or choose a folder.")
                : place && place == (m_folder ? &m_found.back() : nullptr) && QStorageInfo(place->root).device() == QStorageInfo(QDir::homePath()).device() ? Tr("The drive selected is on the same physical disk that is being backed up. If this disk fails, you will lose your backups.")
                                                                                                                                                        : QString());
        m_note->update();
        if (Current() == Place)
            SetNextEnabled(place);
    }
    void ChooseFolder()
    {
        UseExplorerDialogs();
        FileDialog dialog(FileDialog::Mode::Directory, this);
        if (dialog.exec() != QDialog::Accepted || dialog.Files().isEmpty())
            return;
        auto const path = dialog.Files().first();
        if (::access(QFile::encodeName(path).constData(), W_OK) != 0) {
            QMessageBox::warning(this, windowTitle(), Tr("The backup location cannot be written to."));
            return;
        }
        QStorageInfo const volume(path);
        m_folder = Destination { path, QIcon::fromTheme(QStringLiteral("folder")), path, QString::fromLocal8Bit(volume.fileSystemType()), volume.bytesAvailable(), volume.bytesTotal(), false };
        m_plan.location = m_folder->Location();
        Refresh();
    }

    void Explain()
    {
        QMessageBox::information(this, windowTitle(), Tr("All files in your home folder are saved, also hidden ones with your settings.\n\nThese are left out, as programs can make or fetch them again: caches, the Recycle Bin, Steam, Flatpak and other installed programs, containers, and folders named node_modules and __pycache__. If you choose such a folder yourself, it is saved."));
    }

    void Enter(int page)
    {
        if (page == Place)
            SetNextEnabled(Place_());
        else if (page == Items)
            SetNextEnabled(!Chosen().empty() || m_image->isChecked());
        else if (page == Review)
            ShowReview();
    }
    void ShowReview()
    {
        m_where->setText(QString::fromStdString(m_plan.location.name));
        m_summary->clear();
        auto const add = [&](QString const& name, QString const& what, char const* icon) { (new QTreeWidgetItem(m_summary, { name, what }))->setIcon(0, QIcon::fromTheme(QLatin1String(icon))); };
        if (m_plan.items.empty())
            add(QDir::home().dirName(), Tr("All of my files"), "system-users");
        for (auto const& item : m_plan.items)
            add(QString::fromStdString(item.string()), Tr("Included"), "folder");
        if (m_plan.hasImage)
            add(Tr("System image"), Tr("Included"), "vitre32-system-image");
        m_when->setText(ScheduleText(m_plan.schedule));
        m_change->move(187 + std::min(280, m_when->fontMetrics().horizontalAdvance(m_when->text()) + 6), 299);
        m_warning->setText(m_plan.hasImage ? Tr("A system repair disc might be required to restore a system image.") : QString());
        m_warning->update();
        SetNext(m_before.IsSet() ? Tr("&Save settings and exit") : Tr("&Save settings and run backup"));
    }

    void Next(int page)
    {
        if (page == Place) {
            if (auto const* place = Place_()) {
                m_plan.location = place->Location();
                Go(Kind);
            }
        } else if (page == Kind) {
            if (m_mine->isChecked()) {
                Go(Items);
                return;
            }
            m_plan.items.clear();
            m_plan.hasImage = m_imageProblem.isEmpty();
            Go(Review);
        } else if (page == Items) {
            m_plan.items = Chosen();
            if (m_plan.items == std::vector<std::filesystem::path> { QDir::homePath().toStdString() })
                m_plan.items.clear();
            m_plan.hasImage = m_image->isChecked();
            Go(Review);
        } else if (Save()) {
            accept();
        }
    }
    bool Save()
    {
        if (auto const program = Backup::MissingProgram(); !program.empty()) {
            QMessageBox::warning(this, windowTitle(), Tr("The program %1 is needed for this, which is not installed.").arg(QString::fromStdString(program)));
            return false;
        }
        if (!ScheduleImage(this, m_plan, m_before))
            return false;
        if (!m_plan.Save()) {
            QMessageBox::warning(this, windowTitle(), Tr("The settings could not be saved."));
            return false;
        }
        if (auto const problem = Schedule(m_plan); !problem.isEmpty())
            QMessageBox::warning(this, windowTitle(), problem);
        return true;
    }

    Plan m_plan;
    Plan const m_before;
    std::vector<SystemDrive> m_drives;
    QString m_imageProblem;
    std::vector<Destination> m_found;
    std::optional<Destination> m_folder;
    QTreeWidget* m_places;
    QLabel* m_note;
    QRadioButton* m_usual;
    QRadioButton* m_mine;
    QTreeWidget* m_items;
    QCheckBox* m_image;
    QLabel* m_where;
    QTreeWidget* m_summary;
    QLabel* m_when;
    QAbstractButton* m_change;
    QLabel* m_warning;
    bool m_isFilling { false };
};

// "Back Up Files"
class DetailsWindow final : public QDialog {
public:
    DetailsWindow()
    {
        setWindowTitle(Tr("Windows Backup"));
        setWindowIcon(QIcon::fromTheme(QStringLiteral("vitre32-backup")));
        setFixedSize(420, 150);
        m_what = WizardFrame::Text(this, {}, 20, 18, 380);
        m_bar = new QProgressBar(this);
        m_bar->setTextVisible(false);
        m_bar->setGeometry(20, 58, 380, 16);
        m_stop = WizardFrame::Button(this, Tr("&Stop backup"), 210, 108, 100);
        auto* close = WizardFrame::Button(this, Tr("Close"), 320, 108, 80);
        connect(close, &QPushButton::clicked, this, &QDialog::accept);
        connect(m_stop, &QPushButton::clicked, this, [this] {
            if (QMessageBox::question(this, windowTitle(), Tr("Are you sure you want to stop the backup?")) == QMessageBox::Yes) {
                Backup::Progress::Stop();
                m_stop->setEnabled(false);
            }
        });
        connect(&m_timer, &QTimer::timeout, this, &DetailsWindow::Look);
        m_timer.start(500);
        Look();
    }

private:
    void Look()
    {
        auto const now = Backup::Progress::Load();
        if (!now) {
            auto const last = Backup::Outcome::Load();
            m_timer.stop();
            m_stop->setEnabled(false);
            m_bar->setValue(last.result == Backup::Outcome::Result::Good || last.result == Backup::Outcome::Result::Skipped ? 100 : 0);
            m_what->setText(last.result == Backup::Outcome::Result::Failed ? Said(last.error) : last.result == Backup::Outcome::Result::Cancelled ? Tr("The backup was cancelled.") : Tr("The backup completed successfully."));
            m_what->setFixedHeight(38);
            return;
        }
        auto const what = Said(now->what);
        m_what->setText(m_what->fontMetrics().elidedText(what.startsWith(QLatin1Char('/')) ? Tr("Backing up %1...").arg(what) : what, Qt::ElideMiddle, m_what->width()));
        m_bar->setValue(now->percent);
    }

    QLabel* m_what;
    QProgressBar* m_bar;
    QPushButton* m_stop;
    QTimer m_timer;
};

}

bool SetUpBackup(QWidget* parent)
{
    SetupWindow window(parent);
    if (window.exec() != QDialog::Accepted)
        return false;
    if (window.RunsNow())
        BackUpNow();
    return true;
}

void PauseSchedule(bool isPaused)
{
    auto const before = Plan::Load();
    auto plan = before;
    plan.isPaused = isPaused;
    if (!plan.IsSet() || plan == before || !ScheduleImage(nullptr, plan, before))
        return;
    plan.Save();
    if (auto const problem = Schedule(plan); !problem.isEmpty())
        QMessageBox::warning(nullptr, Tr("Windows Backup"), problem);
}

void BackUpNow(QWidget* parent)
{
    auto const plan = Plan::Load();
    if (!plan.IsSet()) {
        SetUpBackup(parent);
        return;
    }
    Backup::OnlyOneRun const only;
    if (!only) {
        QMessageBox::information(parent, Tr("Windows Backup"), Tr("Another backup is already in progress. Try the backup again later."));
        return;
    }
    std::unique_ptr<RootTool> image;
    if (plan.hasImage) {
        auto const root = plan.location.Root();
        // It also takes what the user has chosen in "Create a system image"; here only what is needed
        image = RootTool::Start(parent, Tr("Windows Backup"), Tr("create a system image"), { QStringLiteral("create"), root.empty() ? ImageTarget(plan.location) : QString::fromStdString(root.string()) }, true);
        if (!image)
            return;
    }
    Runner runner(std::move(image));
    QEventLoop loop;
    QObject::connect(&runner, &Runner::Finished, &loop, &QEventLoop::quit, Qt::QueuedConnection);
    // Explorer and the window with the details tell how far it is, and can stop it.
    static Runner* s_runner;
    s_runner = &runner;
    static std::atomic<bool> s_wasAsked;
    s_wasAsked = false;
    auto* const before = std::signal(SIGTERM, [](int) { s_wasAsked = true; });
    QTimer look;
    QObject::connect(&look, &QTimer::timeout, &loop, [&look] {
        if (s_wasAsked) {
            look.stop();
            s_runner->Stop();
        }
    });
    look.start(500);
    runner.Start();
    loop.exec();
    std::signal(SIGTERM, before);
}

void ShowBackupDetails()
{
    DetailsWindow window;
    window.exec();
}

}
