// SPDX-License-Identifier: BSD-2-Clause
#include "QuickLaunch.h"

#include "ButtonSorter.h"
#include "Look.h"
#include "TaskButton.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/ThemeWatcher.h>

#include <QFileInfo>
#include <QHBoxLayout>
#include <QMenu>
#include <QMessageBox>

namespace Vitre {

static constexpr char const* s_idProperty = "programId";
// Not a program, but something like one.
static QString const s_showDesktop = QStringLiteral("show-desktop");

QuickLaunch::QuickLaunch(Launcher& launcher, QWidget* parent)
    : QWidget(parent)
    , m_launcher(launcher)
    , m_row(new QHBoxLayout(this))
    , m_sorter(new ButtonSorter(*m_row, this))
{
    m_row->setContentsMargins(0, 0, 0, 0);
    m_row->setSpacing(0);
    setFixedHeight(22);
    connect(m_sorter, &ButtonSorter::Dropped, this, &QuickLaunch::SaveOrder);
    connect(&launcher, &Launcher::Changed, this, &QuickLaunch::Load);
    connect(&ThemeWatcher::Instance(), &ThemeWatcher::Changed, this, &QuickLaunch::Load);
    Load();
}

void QuickLaunch::Load()
{
    QStringList ids;
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    if (auto const list = settings.Get("Taskbar", "QuickLaunch")) {
        for (auto const& id : QString::fromStdString(*list).split(QLatin1Char(','), Qt::SkipEmptyParts))
            ids << id.trimmed();
    } else {
        ids << s_showDesktop;
        for (auto const* category : { "FileManager", "WebBrowser", "TerminalEmulator" }) {
            if (auto const* entry = m_launcher.FirstInCategory(category))
                ids << QString::fromStdString(entry->id);
        }
    }
    ids.removeDuplicates();
    m_ids = ids;
    QStringList shown;
    for (int i = 0; i < m_row->count(); ++i)
        shown << m_row->itemAt(i)->widget()->property(s_idProperty).toString();
    if (ids == shown)
        return;
    // Later, as this may be the answer to one of their menus.
    while (auto* item = m_row->takeAt(0)) {
        item->widget()->hide();
        item->widget()->deleteLater();
        delete item;
    }
    for (auto const& id : ids) {
        bool const isShowDesktop = id == s_showDesktop;
        auto const* entry = isShowDesktop ? nullptr : m_launcher.Find(id);
        if (!entry && !isShowDesktop)
            continue; // not installed at the moment
        auto* button = new TaskButton;
        button->SetFlat(true);
        button->setFixedSize(23, 22);
        button->setIcon(isShowDesktop ? QIcon::fromTheme(QStringLiteral("user-desktop")) : Launcher::IconFor(entry));
        button->setToolTip(isShowDesktop ? tr("Show Desktop") : QString::fromStdString(entry->name));
        button->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(button, &QAbstractButton::clicked, this, [this, id] {
            if (id == s_showDesktop)
                Q_EMIT ShowDesktopClicked();
            else if (auto const* program = m_launcher.Find(id))
                m_launcher.Launch(*program);
        });
        connect(button, &QWidget::customContextMenuRequested, this, [this, button, id] { ShowMenu(*button, id); });
        button->setProperty(s_idProperty, id);
        m_sorter->Watch(*button);
        m_row->addWidget(button);
    }
}

void QuickLaunch::ShowMenu(QWidget& button, QString const& id)
{
    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    auto* remove = menu->addAction(QIcon::fromTheme(QStringLiteral("edit-delete")), tr("&Delete"), this, [this, id] { Remove(id); });
    menu->setDefaultAction(remove);
    auto const corner = button.mapTo(window(), QPoint(0, 0));
    menu->popup(QPoint(window()->mapToGlobal(QPoint(corner.x() + button.width() / 2, 0)).x(), TopOfTaskbar(*this) - menu->sizeHint().height()));
}

bool QuickLaunch::Contains(DesktopEntry const& entry) const { return m_ids.contains(QString::fromStdString(entry.id)); }

void QuickLaunch::Add(DesktopEntry const& entry)
{
    if (Contains(entry))
        return;
    m_ids << QString::fromStdString(entry.id);
    Save();
}

void QuickLaunch::Remove(QString const& id)
{
    m_ids.removeAll(id);
    Save();
}

void QuickLaunch::Save()
{
    auto const path = XdgPaths::SettingsFile();
    auto settings = ConfigFile::Load(path).value_or(ConfigFile {});
    settings.Set("Taskbar", "QuickLaunch", m_ids.join(QLatin1Char(',')).toStdString());
    if (!settings.Save(path))
        QMessageBox::warning(nullptr, tr("Quick Launch"), tr("%1 could not be saved.").arg(QString::fromStdString(path.string())));
    Load();
}

void QuickLaunch::SaveOrder()
{
    QStringList shown;
    for (int i = 0; i < m_row->count(); ++i)
        shown << m_row->itemAt(i)->widget()->property(s_idProperty).toString();
    // Programs that are not installed at the moment keep their places.
    auto next = shown.cbegin();
    for (auto& id : m_ids) {
        if (shown.contains(id))
            id = *next++;
    }
    Save();
    Q_EMIT Rearranged();
}

void QuickLaunch::Add(QList<QUrl> const& droppedFiles)
{
    for (auto const& url : droppedFiles) {
        // A launcher on the desktop is often a copy of an installed one.
        QFileInfo const file(url.toLocalFile());
        for (auto const& entry : m_launcher.Entries()) {
            if (QString::fromStdString(entry.path.string()) == file.canonicalFilePath() || QString::fromStdString(entry.id) == file.fileName()) {
                Add(entry);
                break;
            }
        }
    }
}

}
