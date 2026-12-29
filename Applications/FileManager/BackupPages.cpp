// SPDX-License-Identifier: BSD-2-Clause
// Backup and Restore, and Recovery. The program Backup does the work; these only show how
// it is, with the places of Windows 7.
#include "SettingsPages.h"

#include <LibVitreBackup/Progress.h>
#include <LibVitreBackup/Store.h>
#include <LibVitreShell/Launcher.h>
#include <LibVitreShell/Power.h>

#include <QAbstractButton>
#include <QCoreApplication>
#include <QDateTime>
#include <QFileSystemWatcher>
#include <QLabel>
#include <QLocale>
#include <QMessageBox>
#include <QPainter>
#include <QProgressBar>
#include <QPushButton>
#include <QStorageInfo>
#include <QTimer>

#include <algorithm>

namespace Vitre {

static void RunBackup(char const* what) { Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/Backup"), QString::fromLatin1(what) }); }
static QIcon Shield() { return QIcon::fromTheme(QStringLiteral("vitre32-shield"), QIcon::fromTheme(QStringLiteral("security-high"))); }

namespace {

// How full a drive is
class SpaceBar final : public QWidget {
public:
    explicit SpaceBar(QWidget* parent)
        : QWidget(parent)
    {
    }
    void Set(double part)
    {
        m_part = std::clamp(part, 0.0, 1.0);
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.fillRect(rect(), Qt::white);
        painter.fillRect(1, 1, int((width() - 2) * m_part), height() - 2, m_part > 0.9 ? QColor(218, 38, 38) : QColor(38, 160, 218));
        painter.setPen(QColor(112, 112, 112));
        painter.drawRect(rect().adjusted(0, 0, -1, -1));
    }

private:
    double m_part { 0 };
};

class BackupPage final : public SettingsPage {
public:
    explicit BackupPage(QWidget* parent)
        : SettingsPage(parent)
        , m_plan(Backup::Plan::Load())
    {
        AddTitle(tr("Back up or restore your files"), 27, 20);
        m_top = new QWidget(this);
        m_top->setGeometry(27, 52, 601, 66);
        auto* box = new QFrame(m_top);
        box->setGeometry(0, 0, 601, 66);
        box->setProperty("vitreAll", true);
        box->setFrameStyle(int(QFrame::Box) | int(QFrame::Plain));
        auto palette = box->palette();
        palette.setColor(QPalette::WindowText, QColor(204, 204, 204));
        box->setPalette(palette);
        m_state = new QLabel(m_top);
        auto* picture = new QLabel(m_top);
        picture->setPixmap(QIcon::fromTheme(QStringLiteral("vitre32-backup"), QIcon::fromTheme(QStringLiteral("drive-harddisk"))).pixmap(32, 32));
        picture->setGeometry(42, 16, 32, 32);
        m_strip = new QWidget(m_top);
        m_strip->setAutoFillBackground(true);
        m_strip->setGeometry(1, 1, 20, 64);
        m_state->setGeometry(95, 12, 370, 32);
        m_state->setWordWrap(true);
        m_state->setAlignment(Qt::AlignLeft | Qt::AlignTop);
        m_bar = new QProgressBar(m_top);
        m_bar->setTextVisible(false);
        m_bar->setGeometry(95, 34, 290, 17);
        m_details = new QPushButton(tr("&View Details"), m_top);
        m_details->setGeometry(476, 22, 108, 23);
        connect(m_details, &QPushButton::clicked, this, [this] {
            if (Backup::Progress::Load())
                RunBackup("details");
            else
                QMessageBox::information(this, tr("Windows Backup"), Problem());
        });

        m_rest = new QWidget(this);
        m_plan.IsSet() ? MakeUsual() : MakeEmpty();
        connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, &BackupPage::LookSoon);
        connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, &BackupPage::LookSoon);
        m_soon.setSingleShot(true);
        m_soon.setInterval(200);
        connect(&m_soon, &QTimer::timeout, this, &BackupPage::Look);
        // A backup that runs writes its file twice a second. Nothing else needs this.
        m_watcher.addPath(QString::fromStdString(Backup::Progress::File().parent_path().string()));
        m_watcher.addPath(QString::fromStdString(Backup::Plan::File().parent_path().string()));
        connect(&m_often, &QTimer::timeout, this, &BackupPage::Look);
        Look();
    }
    int ContentHeight(int) const override { return m_rest->y() + m_rest->height(); }

protected:
    // The lines and buttons go up to the right edge, but no farther than in a large window.
    void resizeEvent(QResizeEvent* event) override
    {
        SettingsPage::resizeEvent(event);
        int const right = std::clamp(width() - 26, 520, 628);
        m_top->resize(right - 27, 66);
        for (auto* child : m_top->findChildren<QFrame*>(Qt::FindDirectChildrenOnly)) {
            if (child->property("vitreAll").toBool())
                child->resize(m_top->size());
        }
        m_details->move(m_top->width() - 125, 22);
        for (auto* rule : m_rules)
            rule->resize(right - rule->x(), 1);
        for (auto* button : { m_now, m_restore }) {
            if (button)
                button->move(right - 124, button->y());
        }
        if (m_setUp)
            m_setUp->move(right - m_setUp->width(), m_setUp->y());
    }

private:
    QLabel* Text(QString const& text, int x, int y, int width)
    {
        auto* label = AddText(text, x, y, width);
        label->setParent(m_rest);
        return label;
    }
    void Heading(QString const& text, int y)
    {
        auto const before = findChildren<QWidget*>(Qt::FindDirectChildrenOnly);
        m_rules << AddHeading(text, 27, y, 601);
        for (auto* child : findChildren<QWidget*>(Qt::FindDirectChildrenOnly)) {
            if (!before.contains(child))
                child->setParent(m_rest);
        }
    }
    QAbstractButton* Link(QString const& text, int x, int y, char const* what, bool hasShield)
    {
        if (hasShield) {
            auto* shield = new QLabel(m_rest);
            shield->setPixmap(Shield().pixmap(16, 16));
            shield->setGeometry(x, y, 16, 16);
            x += 17;
        }
        auto* link = AddLink(text, x, y);
        link->setParent(m_rest);
        connect(link, &QAbstractButton::clicked, this, [what] { RunBackup(what); });
        return link;
    }

    void MakeEmpty()
    {
        Heading(tr("Backup"), 54);
        Text(tr("Windows Backup has not been set up."), 48, 80, 300);
        m_setUp = Link(tr("Set up backup"), 460, 80, "setup", false);
        Heading(tr("Restore"), 116);
        Text(tr("Windows could not find a backup for this computer."), 48, 141, 500);
        Link(tr("Select another backup to restore files from"), 48, 165, "restore-from", false);
        auto* recover = AddLink(tr("Recover system settings or your computer"), 48, 213);
        recover->setParent(m_rest);
        connect(recover, &QAbstractButton::clicked, this, [this] { Q_EMIT Chosen(QStringLiteral("Recovery")); });
        m_rest->resize(640, 260);
    }
    void MakeUsual()
    {
        Heading(tr("Backup"), 54);
        Text(tr("Location:"), 48, 79, 100);
        auto* icon = new QLabel(m_rest);
        icon->setPixmap(QIcon::fromTheme(QStringLiteral("drive-harddisk")).pixmap(48, 48));
        icon->setGeometry(48, 104, 48, 48);
        auto const name = QString::fromStdString(m_plan.location.name);
        auto* where = Text({}, 157, 79, 330);
        where->setText(where->fontMetrics().elidedText(name, Qt::ElideMiddle, 210));
        where->setToolTip(name);
        m_space = new SpaceBar(m_rest);
        m_space->setGeometry(157, 99, 124, 11);
        m_free = Text({}, 156, 114, 330);
        m_size = Text({}, 156, 139, 330);
        m_manage = Link(tr("Manage space"), 156, 158, "space", false);
        m_now = new QPushButton(tr("&Back up now"), m_rest);
        m_now->setGeometry(504, 80, 113, 23);
        connect(m_now, &QPushButton::clicked, this, [] { RunBackup("now"); });
        if (m_plan.hasImage)
            m_now->setIcon(Shield());
        Text(tr("Next backup:"), 48, 198, 105);
        m_next = Text({}, 157, 198, 330);
        Text(tr("Last backup:"), 48, 218, 105);
        m_last = Text({}, 157, 218, 330);
        Text(tr("Contents:"), 48, 238, 105);
        Text(Contents(), 157, 238, 330)->setFixedHeight(32);
        Text(tr("Schedule:"), 48, 273, 105);
        Text(When(), 157, 273, 330);
        m_change = Link(tr("Change settings"), 157, 292, "setup", false);
        Heading(tr("Restore"), 333);
        m_canRestore = Text(tr("You can restore your files that were backed up on the current location."), 48, 363, 440);
        m_restore = new QPushButton(tr("&Restore my files"), m_rest);
        m_restore->setGeometry(504, 360, 113, 23);
        connect(m_restore, &QPushButton::clicked, this, [] { RunBackup("restore"); });
        Link(tr("Select another backup to restore files from"), 48, 385, "restore-from", false);
        auto* recover = AddLink(tr("Recover system settings or your computer"), 48, 421);
        recover->setParent(m_rest);
        connect(recover, &QAbstractButton::clicked, this, [this] { Q_EMIT Chosen(QStringLiteral("Recovery")); });
        m_rest->resize(640, 460);
    }

    QString Contents() const
    {
        auto const files = m_plan.items.empty() ? tr("All of my files") : tr("%n selected folder(s)", nullptr, int(m_plan.items.size())).replace(QLatin1String("%n"), QString::number(m_plan.items.size()));
        return m_plan.hasImage ? tr("%1 and system image").arg(files) : files;
    }
    QString When() const
    {
        using Often = Backup::Schedule::Often;
        auto const& schedule = m_plan.schedule;
        auto const hour = QLocale().toString(QTime(schedule.hour, 0), QLocale::ShortFormat);
        switch (m_plan.isPaused ? Often::Off : schedule.often) {
        case Often::Off: break;
        case Often::Daily: return tr("Every day at %1").arg(hour);
        case Often::Weekly: return tr("Every %1 at %2").arg(QLocale().dayName(schedule.day == 0 ? 7 : schedule.day), hour);
        case Often::Monthly: return tr("On day %1 of every month at %2").arg(QString::number(std::clamp(schedule.day, 1, 28)), hour);
        }
        return tr("None. You must run a backup manually.");
    }
    static QString Date(std::time_t time) { return QLocale().toString(QDateTime::fromSecsSinceEpoch(time), QLocale::ShortFormat); }
    static QString Size(qint64 bytes) { return QLocale().formattedDataSize(bytes, 2, QLocale::DataSizeTraditionalFormat).replace(QLatin1String("kB"), QLatin1String("KB")); }
    QString Problem() const
    {
        auto const last = Backup::Outcome::Load();
        return last.error.empty() ? tr("Some files were not backed up, as they could not be read.") : QCoreApplication::translate("Vitre::Backup", last.error.c_str());
    }

    void LookSoon() { m_soon.start(); }
    void Look()
    {
        auto const plan = Backup::Plan::Load();
        if (plan != m_plan) {
            // Another page then. The window makes it anew.
            Q_EMIT Chosen(QStringLiteral("BackupAndRestore"));
            return;
        }
        auto const now = Backup::Progress::Load();
        auto const last = Backup::Outcome::Load();
        using Result = Backup::Outcome::Result;
        bool const isBad = !now && (last.result == Result::Failed || last.result == Result::Skipped || last.result == Result::Cancelled) && m_plan.IsSet();
        now ? m_often.start(1000) : m_often.stop();
        m_top->setVisible(now || isBad);
        auto color = m_strip->palette();
        color.setColor(QPalette::Window, now ? QColor(128, 142, 160) : last.result == Result::Failed ? QColor(171, 18, 18) : QColor(228, 176, 28));
        m_strip->setPalette(color);
        m_state->setText(now ? tr("Backup in progress...") : last.result == Result::Failed ? tr("The last backup did not complete successfully.") : last.result == Result::Cancelled ? tr("The last backup was cancelled before it could finish.") : tr("The backup completed but some files were skipped."));
        m_bar->setVisible(now.has_value());
        if (now)
            m_bar->setValue(now->percent);
        m_details->setVisible(now || last.result != Result::Cancelled);
        m_rest->move(0, m_top->isVisibleTo(this) ? 72 : 0);
        if (!m_plan.IsSet())
            return;
        auto const root = m_plan.location.Root();
        Backup::Store const store(root);
        QStorageInfo const volume(QString::fromStdString(root.string()));
        bool const isThere = !root.empty() && volume.isValid();
        m_space->setVisible(isThere);
        m_space->Set(isThere ? 1 - double(volume.bytesAvailable()) / double(std::max<qint64>(1, volume.bytesTotal())) : 0);
        m_free->setText(isThere ? tr("%1 free of %2").arg(Size(volume.bytesAvailable()), Size(volume.bytesTotal())) : tr("The backup location is not connected"));
        qint64 bytes = 0;
        for (auto const& set : store.Sets())
            bytes += qint64(set.bytes);
        bool const hasBackup = !store.Backups().empty();
        m_size->setText(tr("Backup size: %1").arg(hasBackup ? Size(bytes) : tr("Not Available")));
        m_manage->setEnabled(isThere && !now);
        m_now->setEnabled(isThere && !now);
        m_change->setEnabled(!now);
        auto const next = m_plan.isPaused ? 0 : m_plan.schedule.Next(std::time(nullptr));
        m_next->setText(now ? tr("In progress...") : next ? Date(next) : tr("Not scheduled"));
        m_last->setText(hasBackup ? Date(Backup::Store::TimeOf(store.Backups().back().name)) : tr("Never"));
        m_restore->setEnabled(hasBackup && !now);
        m_canRestore->setText(hasBackup ? tr("You can restore your files that were backed up on the current location.") : tr("Windows could not find a backup for this computer."));
    }

    Backup::Plan const m_plan;
    QWidget* m_top;
    QWidget* m_strip;
    QLabel* m_state;
    QProgressBar* m_bar;
    QPushButton* m_details;
    QWidget* m_rest;
    QList<QWidget*> m_rules;
    QAbstractButton* m_setUp { nullptr };
    SpaceBar* m_space { nullptr };
    QLabel* m_free { nullptr };
    QLabel* m_size { nullptr };
    QAbstractButton* m_manage { nullptr };
    QPushButton* m_now { nullptr };
    QLabel* m_next { nullptr };
    QLabel* m_last { nullptr };
    QAbstractButton* m_change { nullptr };
    QLabel* m_canRestore { nullptr };
    QPushButton* m_restore { nullptr };
    QFileSystemWatcher m_watcher;
    QTimer m_soon;
    QTimer m_often;
};

// "Restore this computer to an earlier point in time"
class RecoveryPage final : public SettingsPage {
public:
    explicit RecoveryPage(QWidget* parent)
        : SettingsPage(parent)
    {
        bool const isOn = QFileInfo::exists(QStringLiteral("/var/lib/Vitre32/RecoveryPictures"));
        AddTitle(tr("Restore this computer to an earlier point in time"), 25, 20);
        AddText(tr("System Restore can resolve many system problems, and is the best recovery method to try first. For serious problems, use a system image. Both are in System Recovery Options, which work while the system itself doesn't run."), 25, 50, 500);
        AddHeading(tr("System Recovery Options"), 25, 118, 500);
        auto* how = AddText(isOn ? tr("Restart the computer, and press F8 as soon as the boot screen begins. They also open by themselves if the computer can't start. Personal files are not touched by System Restore, but by a system image.")
                     : tr("These are not turned on. Setup can do that, or this command in a terminal: vitre32 recovery on"),
            35, 144, 310);
        auto* button = new QPushButton(isOn ? tr("&Restart...") : tr("&Setup..."), this);
        button->setGeometry(367, 148, 158, 23);
        connect(button, &QPushButton::clicked, this, [this, isOn] {
            if (!isOn) {
                Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/Setup") });
                return;
            }
            if (QMessageBox::question(this, tr("Recovery"), tr("Do you want to restart your computer now?\n\nPress F8 as soon as the boot screen begins.")) == QMessageBox::Yes)
                Power::Do(Power::Action::Restart);
        });
        // Other languages need more lines.
        int const more = std::max(0, 144 + how->heightForWidth(310) + 12 - 232);
        AddHeading(tr("If this computer can't start at all"), 25, 232 + more, 500);
        AddText(tr("A system repair disc opens System Recovery Options from a USB drive, also with an empty disk."), 35, 258 + more, 310);
        auto* disc = new QPushButton(tr("Create a repair &disc..."), this);
        disc->setGeometry(367, 260 + more, 158, 23);
        disc->setIcon(Shield());
        disc->setEnabled(isOn);
        connect(disc, &QPushButton::clicked, this, [] { RunBackup("repair-disc"); });
    }
    int ContentHeight(int) const override { return 370; }
};

}

SettingsPage* MakeBackupPage(QString const& page, QWidget* parent)
{
    if (page == QLatin1String("BackupAndRestore"))
        return new BackupPage(parent);
    return page == QLatin1String("Recovery") ? new RecoveryPage(parent) : nullptr;
}

}
