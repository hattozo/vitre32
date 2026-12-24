// SPDX-License-Identifier: BSD-2-Clause
#include "FolderOptions.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreSettings/SettingsWindow.h>

#include <QButtonGroup>
#include <QCheckBox>
#include <QCoreApplication>
#include <QGroupBox>
#include <QLabel>
#include <QPointer>
#include <QPushButton>
#include <QRadioButton>

namespace Vitre {

static constexpr char const* s_section = "FileManager";

FolderOptions FolderOptions::Load()
{
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    FolderOptions options;
    options.webView = settings.GetBool(s_section, "WebView").value_or(options.webView);
    options.ownWindow = settings.GetBool(s_section, "OwnWindow").value_or(options.ownWindow);
    options.singleClick = settings.GetBool(s_section, "SingleClick").value_or(options.singleClick);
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
    ViewPage()
        : m_hidden(new QCheckBox(Tr("Show &hidden files and folders"), this))
        , m_folders(new QCheckBox(Tr("Show the &Folders pane in new windows"), this))
    {
        (new QGroupBox(Tr("Advanced settings"), this))->setGeometry(13, 15, 339, 70);
        int y = 35;
        for (auto* box : { m_hidden, m_folders }) {
            box->setGeometry(24, y, 320, 17);
            y += 20;
            connect(box, &QCheckBox::clicked, this, &SettingsTab::Modified);
        }
    }

    void Load(ConfigFile const& settings) override
    {
        m_hidden->setChecked(settings.GetBool(s_section, "ShowDotfiles").value_or(false));
        m_folders->setChecked(settings.GetBool(s_section, "ShowFolderPane").value_or(false));
    }
    void Save(ConfigFile& settings) override
    {
        settings.Set(s_section, "ShowDotfiles", m_hidden->isChecked() ? "true" : "false");
        settings.Set(s_section, "ShowFolderPane", m_folders->isChecked() ? "true" : "false");
    }

private:
    QCheckBox* m_hidden;
    QCheckBox* m_folders;
};

}

void ShowFolderOptions(QWidget* parent)
{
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
    s_open->AddTab(new ViewPage, Tr("View"), QStringLiteral("view"));
    s_open->show();
}

}
