// SPDX-License-Identifier: BSD-2-Clause
// Which programs open web pages, pictures and so on. The endings of files on
// their own are in Folder Options of Explorer.
#include "Widgets.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/Launcher.h>

#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QGroupBox>
#include <QLabel>
#include <QMessageBox>
#include <QProcess>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollArea>
#include <QVBoxLayout>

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
    // Within the window of Windows Vista and 7, it is only the list.
    explicit DefaultsTab(bool isInList = false)
    {
        int y = isInList ? 2 : 46;
        if (!isInList) {
            Text(this, tr("Choose the programs that open these. Other programs use them, too."), 13, 13, 350, 15);
            (new QGroupBox(this))->setGeometry(13, 32, 353, 262);
        }
        int const wide = isInList ? 300 : 211;
        int const left = isInList ? 200 : 145;
        for (auto const& purpose : Purposes()) {
            auto* icon = Picture(this, purpose.icon, 24, y + 2);
            icon->setPixmap(QIcon::fromTheme(QLatin1String(purpose.icon), QIcon::fromTheme(QStringLiteral("unknown"))).pixmap(16, 16));
            icon->setGeometry(24, y + (isInList ? 3 : 2), 16, 16);
            auto* label = Text(this, QCoreApplication::translate("Defaults", purpose.name), 48, y + 4, left - 50);
            auto* box = new QComboBox(this);
            box->setGeometry(left, y, wide, isInList ? 23 : 21);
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
        if (isInList) {
            setFixedHeight(y);
            return;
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

    // All of our programs, or none of them where there are others
    void ChooseAll(bool ours)
    {
        for (auto* box : std::as_const(m_boxes)) {
            for (int i = 0; i < box->count(); ++i) {
                auto const id = box->itemData(i).toString();
                if (id.isEmpty() || id.startsWith(QLatin1String("org.vitre32.")) != ours)
                    continue;
                box->setCurrentIndex(i);
                break;
            }
        }
        Q_EMIT Modified();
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

// "Set Program Access and Computer Defaults", as in Windows Vista and 7
class AccessWindow final : public QDialog {
public:
    AccessWindow()
    {
        setAttribute(Qt::WA_DeleteOnClose);
        setWindowTitle(DefaultsTab::tr("Set Program Access and Computer Defaults"));
        setWindowIcon(QIcon::fromTheme(QStringLiteral("preferences-desktop-default-applications")));
        auto* text = new QLabel(DefaultsTab::tr("A program configuration specifies default programs for certain activities, such as Web browsing or sending e-mail."), this);
        text->setWordWrap(true);
        text->setGeometry(13, 11, 644, 32);
        (new QLabel(DefaultsTab::tr("Choose a configuration:"), this))->move(13, 56);
        auto* area = new QScrollArea(this);
        area->setGeometry(11, 81, 650, 302);
        area->setWidgetResizable(true);
        auto* list = new QWidget;
        list->setBackgroundRole(QPalette::Base);
        list->setAutoFillBackground(true);
        area->setWidget(list);
        auto* column = new QVBoxLayout(list);
        column->setContentsMargins(8, 4, 8, 4);
        column->setSpacing(4);
        m_choices = new DefaultsTab(true);
        m_choices->Load({});
        struct Choice {
            QString name;
            QString text;
        };
        for (int i = 0; auto const& [name, about] : { Choice { QStringLiteral("Vitre32"), DefaultsTab::tr("The programs that belong to this desktop") }, Choice { DefaultsTab::tr("&Other programs"), DefaultsTab::tr("Those that you have installed, where there are any") }, Choice { DefaultsTab::tr("C&ustom"), {} } }) {
            auto* button = new QRadioButton(name);
            button->setToolTip(about);
            button->setMinimumHeight(20);
            column->addWidget(button);
            if (i == 2) {
                button->setChecked(true);
                column->addWidget(m_choices);
            } else {
                connect(button, &QRadioButton::clicked, this, [this, i] { m_choices->ChooseAll(i == 0); });
                auto* explanation = new QLabel(about);
                explanation->setIndent(32);
                explanation->setForegroundRole(QPalette::PlaceholderText);
                column->addWidget(explanation);
            }
            ++i;
        }
        column->addStretch(1);
        auto* ok = new QPushButton(DefaultsTab::tr("OK"), this);
        auto* cancel = new QPushButton(DefaultsTab::tr("Cancel"), this);
        ok->setGeometry(497, 394, 77, 25);
        cancel->setGeometry(584, 394, 77, 25);
        ok->setDefault(true);
        connect(ok, &QPushButton::clicked, this, [this] {
            ConfigFile none;
            m_choices->Save(none);
            accept();
        });
        connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
        setFixedSize(672, 428);
    }

private:
    DefaultsTab* m_choices;
};

void ShowDefaults()
{
    if (XdgPaths::IsSince("Vista")) {
        (new AccessWindow)->show();
        return;
    }
    auto* window = new SettingsWindow(DefaultsTab::tr("Default Programs"));
    window->setAttribute(Qt::WA_DeleteOnClose);
    window->SetSize(398, 423);
    window->AddTab(new DefaultsTab, DefaultsTab::tr("Programs"), QStringLiteral("programs"));
    window->show();
}

}

#include "Defaults.moc"
