// SPDX-License-Identifier: BSD-2-Clause
#include "FolderOptions.h"

#include <LibVitreExplorer/CheckBoxes.h>

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreSettings/SettingsWindow.h>
#include <LibVitreShell/Launcher.h>
#include <LibVitreShell/Restrictions.h>

#include <QButtonGroup>
#include <QCheckBox>
#include <QCoreApplication>
#include <QGroupBox>
#include <QHash>
#include <QLabel>
#include <QMessageBox>
#include <QMimeDatabase>
#include <QPointer>
#include <QPushButton>
#include <QRadioButton>
#include <QTreeWidget>

namespace Vitre {

static constexpr char const* s_section = "FileManager";

FolderOptions FolderOptions::Load()
{
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    FolderOptions options;
    options.webView = settings.GetBool(s_section, "WebView").value_or(options.webView);
    options.ownWindow = settings.GetBool(s_section, "OwnWindow").value_or(options.ownWindow);
    options.singleClick = settings.GetBool(s_section, "SingleClick").value_or(options.singleClick);
    options.confirmsDelete = settings.GetBool(s_section, "ConfirmDelete").value_or(options.confirmsDelete);
    return options;
}

namespace {

QString Tr(char const* text) { return QCoreApplication::translate("Vitre::FolderOptions", text); }

// The measures are those of Windows 2000.
class GeneralPage final : public SettingsTab {
public:
    GeneralPage()
    {
        m_choices = {
            Add(Tr("Web View"), 15, "folder-options-web", Tr("&Enable Web content in folders"), "folder-options-classic", Tr("U&se Windows classic folders")),
            Add(Tr("Browse Folders"), 89, "folder-options-same", Tr("Open each folder in the sa&me window"), "folder-options-own", Tr("Open each folder in its own &window")),
            Add(Tr("Click items as follows"), 163, "folder-options-single", Tr("&Single-click to open an item"), "folder-options-double", Tr("&Double-click to open an item (single-click to select)")),
        };
        auto* defaults = new QPushButton(Tr("&Restore Defaults"), this);
        defaults->setGeometry(243, 344, 109, 23);
        defaults->setAutoDefault(false);
        connect(defaults, &QPushButton::clicked, this, [this] {
            Show({});
            Q_EMIT Modified();
        });
    }

    void Load(ConfigFile const&) override { Show(FolderOptions::Load()); }
    void Save(ConfigFile& settings) override
    {
        auto const set = [&](char const* key, bool value) { settings.Set(s_section, key, value ? "true" : "false"); };
        set("WebView", m_choices[0]->checkedId() == 0);
        set("OwnWindow", m_choices[1]->checkedId() == 1);
        set("SingleClick", m_choices[2]->checkedId() == 0);
    }

private:
    // Two choices, each with a picture of what it does.
    QButtonGroup* Add(QString const& title, int y, char const* firstIcon, QString const& first, char const* secondIcon, QString const& second)
    {
        (new QGroupBox(title, this))->setGeometry(13, y, 339, 64);
        auto* picture = new QLabel(this);
        picture->setGeometry(23, y + 20, 32, 32);
        auto* choices = new QButtonGroup(this);
        int id = 0;
        for (auto const& [icon, text] : { std::pair { firstIcon, first }, { secondIcon, second } }) {
            auto* button = new QRadioButton(text, this);
            button->setGeometry(65, y + 18 + 18 * id, 284, 16);
            choices->addButton(button, id++);
            connect(button, &QRadioButton::toggled, picture, [picture, icon = QLatin1String(icon)](bool on) {
                if (on)
                    picture->setPixmap(QIcon::fromTheme(icon, QIcon::fromTheme(QStringLiteral("folder"))).pixmap(32, 32));
            });
            connect(button, &QRadioButton::clicked, this, &SettingsTab::Modified);
        }
        return choices;
    }

    void Show(FolderOptions const& options)
    {
        m_choices[0]->button(options.webView ? 0 : 1)->setChecked(true);
        m_choices[1]->button(options.ownWindow ? 1 : 0)->setChecked(true);
        m_choices[2]->button(options.singleClick ? 0 : 1)->setChecked(true);
    }

    QList<QButtonGroup*> m_choices;
};

class ViewPage final : public SettingsTab {
public:
    explicit ViewPage(std::function<void(bool)> applyView)
        : m_hidden(new QCheckBox(Tr("Show &hidden files and folders"), this))
        , m_folders(new QCheckBox(Tr("Show the &Folders pane in new windows"), this))
        , m_isVista(XdgPaths::IsSince("Vista"))
    {
        (new QGroupBox(Tr("Advanced settings"), this))->setGeometry(13, 15, 339, m_isVista ? 110 : 70);
        int y = 35;
        for (auto* box : { m_hidden, m_folders }) {
            box->setGeometry(24, y, 320, 17);
            y += 20;
            connect(box, &QCheckBox::clicked, this, &SettingsTab::Modified);
        }
        // Below the settings, as there are only few
        auto* views = new QGroupBox(Tr("Folder views"), this);
        views->setGeometry(13, m_isVista ? 135 : 95, 339, 100);
        auto* about = new QLabel(Tr("You can apply the view (such as Details or Icons) and the sorting that you are using for this folder to all folders."), views);
        about->setWordWrap(true);
        about->setGeometry(12, 18, 315, 42);
        auto* apply = new QPushButton(Tr("App&ly to Folders"), views);
        apply->setGeometry(70, 66, 110, 23);
        apply->setEnabled(bool(applyView));
        connect(apply, &QPushButton::clicked, this, [this, applyView] {
            if (QMessageBox::question(this, Tr("Folder Views"), Tr("Do you want all folders to match this folder's view settings?")) == QMessageBox::Yes)
                applyView(true);
        });
        auto* reset = new QPushButton(Tr("&Reset Folders"), views);
        reset->setGeometry(188, 66, 110, 23);
        reset->setEnabled(bool(applyView));
        connect(reset, &QPushButton::clicked, this, [this, applyView] {
            if (QMessageBox::question(this, Tr("Folder Views"), Tr("Do you want to reset all folders to the default view settings?")) == QMessageBox::Yes)
                applyView(false);
        });
        if (!m_isVista)
            return;
        m_confirm = new QCheckBox(Tr("Ask before files go to the &Recycle Bin"), this);
        m_confirm->setGeometry(24, y, 320, 17);
        connect(m_confirm, &QCheckBox::clicked, this, &SettingsTab::Modified);
        m_boxes = new QCheckBox(Tr("&Use check boxes to select items"), this);
        m_boxes->setGeometry(24, y + 20, 320, 17);
        connect(m_boxes, &QCheckBox::clicked, this, &SettingsTab::Modified);
    }

    void Load(ConfigFile const& settings) override
    {
        m_hidden->setChecked(settings.GetBool(s_section, "ShowDotfiles").value_or(false));
        m_folders->setChecked(settings.GetBool(s_section, "ShowFolderPane").value_or(m_isVista));
        if (m_confirm)
            m_confirm->setChecked(settings.GetBool(s_section, "ConfirmDelete").value_or(true));
        if (m_boxes)
            m_boxes->setChecked(CheckBoxes::AreOn());
    }
    void Save(ConfigFile& settings) override
    {
        // Until somebody chooses, a tablet decides.
        if (m_boxes && m_boxes->isChecked() != CheckBoxes::AreOn())
            settings.Set(s_section, "CheckBoxes", m_boxes->isChecked() ? "true" : "false");
        settings.Set(s_section, "ShowDotfiles", m_hidden->isChecked() ? "true" : "false");
        settings.Set(s_section, "ShowFolderPane", m_folders->isChecked() ? "true" : "false");
        if (m_confirm)
            settings.Set(s_section, "ConfirmDelete", m_confirm->isChecked() ? "true" : "false");
    }

private:
    QCheckBox* m_hidden;
    QCheckBox* m_folders;
    QCheckBox* m_confirm { nullptr };
    QCheckBox* m_boxes { nullptr };
    bool const m_isVista;
};

// Which program opens what, by the ending of the name
class TypesPage final : public SettingsTab {
public:
    TypesPage()
        : m_list(new QTreeWidget(this))
        , m_details(new QGroupBox(this))
        , m_icon(new QLabel(this))
        , m_program(new QLabel(this))
        , m_change(new QPushButton(Tr("&Change..."), this))
    {
        auto* label = new QLabel(Tr("Registered file &types:"), this);
        label->setGeometry(13, 13, 339, 15);
        label->setBuddy(m_list);
        m_list->setGeometry(13, 30, 339, 192);
        m_list->setHeaderLabels({ Tr("Extensions"), Tr("File Types") });
        m_list->setRootIsDecorated(false);
        m_list->setUniformRowHeights(true);
        m_list->setColumnWidth(0, 80);
        m_details->setGeometry(13, 236, 339, 92);
        (new QLabel(Tr("Opens with:"), this))->setGeometry(23, 258, 72, 16);
        m_icon->setGeometry(97, 258, 16, 16);
        m_program->setGeometry(119, 258, 142, 16);
        m_change->setGeometry(267, 255, 75, 23);
        m_change->setAutoDefault(false);
        auto* note = new QLabel(Tr("The browser and other programs for everyday use are in Default Programs in the Control Panel."), this);
        note->setGeometry(23, 286, 320, 32);
        note->setWordWrap(true);
        connect(m_list, &QTreeWidget::currentItemChanged, this, [this] { ShowProgram(); });
        connect(m_list, &QTreeWidget::itemDoubleClicked, m_change, &QPushButton::click);
        connect(m_change, &QPushButton::clicked, this, [this] {
            auto const* item = m_list->currentItem();
            auto const type = item->data(0, Qt::UserRole).toString();
            if (auto const id = m_launcher.Choose(type, item->text(1), this); !id.isEmpty()) {
                m_chosen[type] = id;
                ShowProgram();
                Q_EMIT Modified();
            }
        });
    }

    void Load(ConfigFile const&) override
    {
        QList<QTreeWidgetItem*> items;
        for (auto const& type : QMimeDatabase().allMimeTypes()) {
            for (auto const& ending : type.suffixes()) {
                if (ending.contains(QLatin1Char('[')))
                    continue; // a pattern
                auto* item = new QTreeWidgetItem({ ending.toUpper(), type.comment() });
                item->setData(0, Qt::UserRole, type.name());
                items << item;
            }
        }
        m_list->clear();
        m_list->addTopLevelItems(items);
        m_list->sortItems(0, Qt::AscendingOrder);
        m_list->setCurrentItem(m_list->topLevelItem(0));
    }
    void Save(ConfigFile&) override
    {
        bool ok = true;
        for (auto it = m_chosen.begin(); it != m_chosen.end(); ++it)
            ok = Launcher::SetDefault(it.key(), it.value()) && ok;
        m_chosen.clear();
        if (!ok)
            QMessageBox::warning(this, Tr("File Types"), Tr("The choice could not be saved."));
    }

private:
    void ShowProgram()
    {
        auto const* item = m_list->currentItem();
        m_change->setEnabled(item);
        if (!item)
            return;
        auto const type = item->data(0, Qt::UserRole).toString();
        m_details->setTitle(Tr("Details for '%1' extension").arg(item->text(0)));
        auto const* program = m_chosen.contains(type) ? m_launcher.Find(m_chosen.value(type)) : m_launcher.DefaultForType(type);
        if (!program) {
            // As Explorer does it: the only one that can
            static std::vector<DesktopEntry> s_programs;
            s_programs = m_launcher.ProgramsForType(type);
            program = s_programs.size() == 1 ? &s_programs.front() : nullptr;
        }
        m_icon->setPixmap(program ? Launcher::IconFor(program).pixmap(16, 16) : QPixmap());
        m_program->setText(m_program->fontMetrics().elidedText(program ? QString::fromStdString(program->name) : Tr("Asks every time"), Qt::ElideRight, m_program->width()));
    }

    Launcher m_launcher;
    QHash<QString, QString> m_chosen; // not saved yet
    QTreeWidget* m_list;
    QGroupBox* m_details;
    QLabel* m_icon;
    QLabel* m_program;
    QPushButton* m_change;
};

}

void ShowFolderOptions(QWidget* parent, std::function<void(bool)> applyView)
{
    if (Restrictions::Refuses("NoFolderOptions", parent))
        return;
    static QPointer<SettingsWindow> s_open;
    if (s_open) {
        s_open->raise();
        s_open->activateWindow();
        return;
    }
    s_open = new SettingsWindow(Tr("Folder Options"), parent);
    s_open->setAttribute(Qt::WA_DeleteOnClose);
    s_open->setFixedSize(380, 443);
    s_open->AddTab(new GeneralPage, Tr("General"), QStringLiteral("general"));
    s_open->AddTab(new ViewPage(std::move(applyView)), Tr("View"), QStringLiteral("view"));
    s_open->AddTab(new TypesPage, Tr("File Types"), QStringLiteral("types"));
    s_open->show();
}

}
