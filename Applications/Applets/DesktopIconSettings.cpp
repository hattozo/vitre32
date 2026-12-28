// SPDX-License-Identifier: BSD-2-Clause
// Desktop Icon Settings: which icons are on the desktop that are no files, and their
// pictures. The places are those of Windows 7.
#include "Widgets.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/DesktopIcons.h>

#include <QCoreApplication>
#include <QFileDialog>
#include <QGroupBox>
#include <QListWidget>
#include <QStandardPaths>

namespace Vitre {

namespace {

QString Tr(char const* text) { return QCoreApplication::translate("Vitre::DesktopIconSettings", text); }

class IconsTab final : public SettingsTab {
public:
    IconsTab()
    {
        (new QGroupBox(Tr("Desktop icons"), this))->setGeometry(13, 9, 357, 84);
        struct {
            DesktopIcon::Kind kind;
            QString text;
            QPoint at;
        } const boxes[] = {
            { DesktopIcon::Kind::Computer, XdgPaths::IsSince("Vista") ? Tr("Co&mputer") : Tr("&My Computer"), { 23, 27 } },
            { DesktopIcon::Kind::Home, Tr("&User's Files"), { 23, 48 } },
            { DesktopIcon::Kind::Documents, XdgPaths::IsSince("Vista") ? Tr("&Documents") : Tr("My &Documents"), { 23, 69 } },
            { DesktopIcon::Kind::Trash, Tr("&Recycle Bin"), { 183, 27 } },
            { DesktopIcon::Kind::ControlPanel, Tr("C&ontrol Panel"), { 183, 48 } },
        };
        for (auto const& [kind, text, at] : boxes) {
            auto* box = new QCheckBox(text, this);
            box->setGeometry(at.x(), at.y(), 150, 17);
            m_boxes.insert(kind, box);
            connect(box, &QCheckBox::clicked, this, [this] { Q_EMIT Modified(); });
        }
        m_list = new QListWidget(this);
        m_list->setGeometry(13, 106, 357, 163);
        m_list->setViewMode(QListView::IconMode);
        m_list->setMovement(QListView::Static);
        m_list->setIconSize({ 32, 32 });
        m_list->setGridSize({ 75, 75 });
        m_list->setWordWrap(true);
        m_list->setAccessibleName(Tr("Desktop icons"));
        auto* change = Button(this, Tr("C&hange Icon..."), 186, 276, 89);
        auto* restore = Button(this, Tr("Re&store Default"), 282, 276, 88);
        connect(change, &QPushButton::clicked, this, [this] {
            auto* item = m_list->currentItem();
            if (!item)
                return;
            auto const path = QFileDialog::getOpenFileName(this, Tr("Change Icon"), QStandardPaths::writableLocation(QStandardPaths::PicturesLocation), Tr("Pictures (*.png *.ico *.svg *.jpg *.bmp *.xpm)"));
            if (path.isEmpty() || QPixmap(path).isNull())
                return;
            m_pictures.insert(item->data(Qt::UserRole).toString(), path);
            item->setIcon(QPixmap(path));
            Q_EMIT Modified();
        });
        connect(restore, &QPushButton::clicked, this, [this] {
            auto* item = m_list->currentItem();
            if (!item)
                return;
            m_pictures.insert(item->data(Qt::UserRole).toString(), QString());
            item->setIcon(DesktopIcon::UsualPicture(DesktopIcon::Kind(item->data(Qt::UserRole + 1).toInt()), item->data(Qt::UserRole + 2).toBool()));
            Q_EMIT Modified();
        });
    }

    void Load(ConfigFile const& settings) override
    {
        m_pictures.clear();
        m_list->clear();
        auto const add = [&](DesktopIcon const& icon, QString const& name, bool isFull) {
            auto* item = new QListWidgetItem(DesktopIcon::Picture(settings, icon.kind, isFull), name, m_list);
            item->setTextAlignment(Qt::AlignHCenter | Qt::AlignTop);
            item->setData(Qt::UserRole, QString::fromLatin1(DesktopIcon::PictureKey(icon.kind, isFull)));
            item->setData(Qt::UserRole + 1, int(icon.kind));
            item->setData(Qt::UserRole + 2, isFull);
        };
        for (auto const& icon : DesktopIcon::All(settings)) {
            m_boxes[icon.kind]->setChecked(icon.isShown);
            if (icon.kind == DesktopIcon::Kind::Trash)
                add(icon, Tr("%1 (full)").arg(icon.name), true);
            add(icon, icon.kind == DesktopIcon::Kind::Trash ? Tr("%1 (empty)").arg(icon.name) : icon.name, false);
        }
        m_list->setCurrentRow(0);
    }

    void Save(ConfigFile& settings) override
    {
        for (auto const& icon : DesktopIcon::All(settings)) {
            if (bool const isWanted = m_boxes[icon.kind]->isChecked(); isWanted != icon.isShown)
                settings.Set("DesktopIcons", icon.id, isWanted ? "true" : "false");
        }
        for (auto it = m_pictures.cbegin(); it != m_pictures.cend(); ++it) {
            if (it->isEmpty())
                settings.Remove("DesktopIcons", it.key().toStdString());
            else
                settings.Set("DesktopIcons", it.key().toStdString(), it->toStdString());
        }
    }

private:
    QMap<DesktopIcon::Kind, QCheckBox*> m_boxes;
    QMap<QString, QString> m_pictures; // what has been changed
    QListWidget* m_list;
};

}

void ShowDesktopIcons()
{
    auto* window = new SettingsWindow(Tr("Desktop Icon Settings"));
    window->setAttribute(Qt::WA_DeleteOnClose);
    window->setWindowIcon(QIcon::fromTheme(QStringLiteral("preferences-desktop-display")));
    window->SetSize(398, 414);
    window->AddTab(new IconsTab, Tr("Desktop Icons"), QStringLiteral("icons"));
    window->show();
}

}
