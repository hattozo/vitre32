// SPDX-License-Identifier: BSD-2-Clause
// Which programs open web pages, pictures and so on. The endings of files on
// their own are in Folder Options of Explorer.
#include "Widgets.h"

#include <LibVitreShell/Launcher.h>

#include <QComboBox>
#include <QCoreApplication>
#include <QGroupBox>
#include <QMessageBox>
#include <QProcess>

namespace Vitre {

namespace {

struct Purpose {
    char const* name;
    char const* icon;
    char const* key; // the type that tells who does it
    QStringList types;      // that go to it in any case
    char const* prefix;     // and all of these that the program knows
};

QList<Purpose> Purposes()
{
    return {
        { QT_TRANSLATE_NOOP("Defaults", "&Web browser:"), "web-browser", "x-scheme-handler/https", { "x-scheme-handler/http", "x-scheme-handler/https", "text/html", "application/xhtml+xml" }, "" },
        { QT_TRANSLATE_NOOP("Defaults", "&E-mail:"), "internet-mail", "x-scheme-handler/mailto", { "x-scheme-handler/mailto" }, "" },
        { QT_TRANSLATE_NOOP("Defaults", "&Text files:"), "text-x-generic", "text/plain", { "text/plain" }, "text/" },
        { QT_TRANSLATE_NOOP("Defaults", "&Pictures:"), "image-x-generic", "image/png", { "image/png", "image/jpeg", "image/gif", "image/bmp" }, "image/" },
        { QT_TRANSLATE_NOOP("Defaults", "&Music:"), "audio-x-generic", "audio/mpeg", { "audio/mpeg" }, "audio/" },
        { QT_TRANSLATE_NOOP("Defaults", "&Video:"), "video-x-generic", "video/mp4", { "video/mp4" }, "video/" },
        { QT_TRANSLATE_NOOP("Defaults", "P&DF documents:"), "x-office-document", "application/pdf", { "application/pdf" }, "" },
        { QT_TRANSLATE_NOOP("Defaults", "&Folders:"), "folder", "inode/directory", { "inode/directory" }, "" },
    };
}

class DefaultsTab final : public SettingsTab {
    Q_OBJECT
public:
    DefaultsTab()
    {
        Text(this, tr("Choose the programs that open these. Other programs use them, too."), 13, 13, 350, 15);
        (new QGroupBox(this))->setGeometry(13, 32, 353, 262);
        int y = 46;
        for (auto const& purpose : Purposes()) {
            auto* icon = Picture(this, purpose.icon, 24, y + 2);
            icon->setPixmap(QIcon::fromTheme(QLatin1String(purpose.icon), QIcon::fromTheme(QStringLiteral("unknown"))).pixmap(16, 16));
            auto* label = Text(this, QCoreApplication::translate("Defaults", purpose.name), 48, y + 4, 95);
            auto* box = new QComboBox(this);
            box->setGeometry(145, y, 211, 21);
            label->setBuddy(box);
            connect(box, &QComboBox::activated, this, [this, box, type = QLatin1String(purpose.key), name = label->text()](int index) {
                if (index != box->count() - 1) {
                    Q_EMIT Modified();
                    return;
                }
                // The last one is "Other..."
                auto subject = name;
                auto const id = m_launcher.Choose(type, subject.remove(QLatin1Char('&')).remove(QLatin1Char(':')), this);
                Select(*box, id.isEmpty() ? box->property("before").toString() : id);
                if (!id.isEmpty())
                    Q_EMIT Modified();
            });
            connect(box, &QComboBox::currentIndexChanged, box, [box] {
                if (auto const id = box->currentData().toString(); !id.isEmpty())
                    box->setProperty("before", id);
            });
            m_boxes << box;
            y += 30;
        }
        Text(this, tr("To choose a program for a single type of file, open Folder Options in the menu Tools of Explorer and go to File Types."), 15, 304, 350, 30);
    }
    void Load(ConfigFile const&) override
    {
        auto const purposes = Purposes();
        for (int i = 0; i < m_boxes.size(); ++i) {
            auto& box = *m_boxes[i];
            QSignalBlocker const blocker(box);
            box.clear();
            auto const type = QLatin1String(purposes[i].key);
            for (auto const& program : m_launcher.ProgramsForType(type))
                box.addItem(Launcher::IconFor(&program), QString::fromStdString(program.name), QString::fromStdString(program.id));
            box.addItem(tr("Other..."));
            auto const* current = m_launcher.DefaultForType(type);
            Select(box, current ? QString::fromStdString(current->id) : box.count() == 2 ? box.itemData(0).toString() : QString());
        }
    }
    void Save(ConfigFile&) override
    {
        bool ok = true;
        auto const purposes = Purposes();
        for (int i = 0; i < m_boxes.size(); ++i) {
            auto const id = m_boxes[i]->currentData().toString();
            auto const* before = m_launcher.DefaultForType(QLatin1String(purposes[i].key));
            // What nobody changed here may be chosen for each type elsewhere.
            if (id.isEmpty() || (before && QString::fromStdString(before->id) == id))
                continue;
            auto types = purposes[i].types;
            if (auto const* program = m_launcher.Find(id); program && *purposes[i].prefix) {
                for (auto const& type : program->mimeTypes) {
                    // Pages are for the browser.
                    if (type.starts_with(purposes[i].prefix) && type != "text/html")
                        types << QString::fromStdString(type);
                }
            }
            types.removeDuplicates();
            ok = Launcher::SetDefault(types, id) && ok;
        }
        if (!ok)
            QMessageBox::warning(this, tr("Default Programs"), tr("The choice could not be saved."));
    }

private:
    void Select(QComboBox& box, QString const& id)
    {
        QSignalBlocker const blocker(box);
        if (id.isEmpty()) {
            box.setCurrentIndex(-1);
            return;
        }
        if (box.findData(id) < 0) {
            auto const* program = m_launcher.Find(id);
            box.insertItem(0, Launcher::IconFor(program), program ? QString::fromStdString(program->name) : id, id);
        }
        box.setCurrentIndex(box.findData(id));
        box.setProperty("before", id);
    }

    Launcher m_launcher;
    QList<QComboBox*> m_boxes;
};

}

void ShowDefaults()
{
    auto* window = new SettingsWindow(DefaultsTab::tr("Default Programs"));
    window->setAttribute(Qt::WA_DeleteOnClose);
    window->setFixedSize(398, 423);
    window->AddTab(new DefaultsTab, DefaultsTab::tr("Programs"), QStringLiteral("programs"));
    window->show();
}

}

#include "Defaults.moc"
