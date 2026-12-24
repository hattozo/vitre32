// SPDX-License-Identifier: BSD-2-Clause
#include "AdvancedTab.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/Launcher.h>
#include <LibVitreWayland/ShellClient.h>

#include <QBoxLayout>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QStandardPaths>

namespace Vitre {

static constexpr struct {
    char const* key;
    char const* text;
} s_options[] = {
    { "ShowFavorites", QT_TRANSLATE_NOOP("Vitre::AdvancedTab", "Display Favorites") },
    { "ShowLogOff", QT_TRANSLATE_NOOP("Vitre::AdvancedTab", "Display Logoff") },
    { "ExpandControlPanel", QT_TRANSLATE_NOOP("Vitre::AdvancedTab", "Expand Control Panel") },
    { "ExpandDocuments", QT_TRANSLATE_NOOP("Vitre::AdvancedTab", "Expand My Documents") },
};

static QString Applications() { return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/applications"); }

AdvancedTab::AdvancedTab()
{
    auto* group = new QGroupBox(tr("Customize Start menu"), this);
    group->setGeometry(11, 17, 295, 187);
    auto const text = [this](QString const& words, char const* icon, int y) {
        auto* picture = new QLabel(this);
        picture->setPixmap(QIcon::fromTheme(QLatin1String(icon)).pixmap(32, 32));
        picture->setGeometry(27, y, 32, 32);
        auto* label = new QLabel(words, this);
        label->setWordWrap(true);
        label->setAlignment(Qt::AlignLeft | Qt::AlignTop);
        label->setGeometry(70, y, 140, 58);
    };
    text(tr("You can customize your Start menu by adding or removing items from it."), "taskbar-settings", 35);
    text(tr("To remove records of recently accessed documents and programs, click Clear."), "user-trash", 142);
    auto const button = [this](QString const& words, int y, auto method) {
        auto* push = new QPushButton(words, this);
        push->setGeometry(215, y, 81, 23);
        push->setAutoDefault(false);
        connect(push, &QPushButton::clicked, this, method);
    };
    button(tr("A&dd..."), 35, &AdvancedTab::AddProgram);
    button(tr("&Remove..."), 61, &AdvancedTab::RemovePrograms);
    button(tr("Ad&vanced..."), 87, [] {
        QDir().mkpath(Applications());
        Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/FileManager"), Applications() });
    });
    button(tr("&Clear"), 172, &AdvancedTab::ClearRecords);

    (new QLabel(tr("Start Menu Settings"), this))->setGeometry(11, 210, 200, 15);
    m_options = new QListWidget(this);
    m_options->setGeometry(10, 227, 296, 73);
    m_options->setAccessibleName(tr("Start Menu Settings"));
    for (auto const& option : s_options) {
        auto* item = new QListWidgetItem(tr(option.text), m_options);
        item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
        item->setCheckState(Qt::Unchecked);
    }
    connect(m_options, &QListWidget::itemChanged, this, &SettingsTab::Modified);
}

void AdvancedTab::Load(ConfigFile const& settings)
{
    QSignalBlocker const blocker(m_options);
    for (int i = 0; i < m_options->count(); ++i)
        m_options->item(i)->setCheckState(settings.GetBool("StartMenu", s_options[i].key).value_or(false) ? Qt::Checked : Qt::Unchecked);
    m_hidden = QString::fromStdString(settings.Get("StartMenu", "Hidden").value_or("")).split(QLatin1Char(','), Qt::SkipEmptyParts);
}

void AdvancedTab::Save(ConfigFile& settings)
{
    for (int i = 0; i < m_options->count(); ++i)
        settings.Set("StartMenu", s_options[i].key, m_options->item(i)->checkState() == Qt::Checked ? "true" : "false");
    if (m_hidden.isEmpty())
        settings.Remove("StartMenu", "Hidden");
    else
        settings.Set("StartMenu", "Hidden", m_hidden.join(QLatin1Char(',')).toStdString());
}

void AdvancedTab::AddProgram()
{
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Create Shortcut"));
    MarkAsDialog(dialog);
    auto* form = new QFormLayout(&dialog);
    auto* command = new QLineEdit;
    command->setMinimumWidth(240);
    auto* browse = new QPushButton(tr("B&rowse..."));
    auto* row = new QHBoxLayout;
    row->addWidget(command);
    row->addWidget(browse);
    auto* name = new QLineEdit;
    form->addRow(tr("&Type the location of the item:"), row);
    form->addRow(tr("&Name:"), name);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(buttons);
    connect(browse, &QPushButton::clicked, &dialog, [&] {
        if (auto file = QFileDialog::getOpenFileName(&dialog, tr("Browse")); !file.isEmpty()) {
            if (name->text().isEmpty())
                name->setText(QFileInfo(file).completeBaseName());
            // As the specification of .desktop files wants it
            for (auto const* special : { "\\", "\"", "`", "$" })
                file.replace(QLatin1String(special), QLatin1Char('\\') + QLatin1String(special));
            command->setText(QLatin1Char('"') + file + QLatin1Char('"'));
        }
    });
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted || command->text().trimmed().isEmpty() || name->text().trimmed().isEmpty())
        return;
    auto file = name->text().trimmed().toLower();
    for (auto& c : file) {
        if (!c.isLetterOrNumber())
            c = QLatin1Char('-');
    }
    ConfigFile entry;
    entry.Set("Desktop Entry", "Type", "Application");
    entry.Set("Desktop Entry", "Name", name->text().trimmed().toStdString());
    entry.Set("Desktop Entry", "Exec", command->text().trimmed().toStdString());
    entry.Set("Desktop Entry", "Categories", "Utility;");
    QDir().mkpath(Applications());
    auto path = QStringLiteral("%1/vitre32-%2.desktop").arg(Applications(), file);
    for (int i = 2; QFileInfo::exists(path); ++i)
        path = QStringLiteral("%1/vitre32-%2-%3.desktop").arg(Applications(), file).arg(i);
    if (!entry.Save(path.toStdString()))
        QMessageBox::warning(this, tr("Create Shortcut"), tr("%1 could not be saved.").arg(path));
}

void AdvancedTab::RemovePrograms()
{
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Remove Shortcuts"));
    dialog.resize(320, 360);
    MarkAsDialog(dialog);
    auto* layout = new QVBoxLayout(&dialog);
    auto* text = new QLabel(tr("The Start menu shows the checked programs. The others stay installed."));
    text->setWordWrap(true);
    layout->addWidget(text);
    auto* list = new QListWidget;
    list->setSortingEnabled(true);
    Launcher launcher;
    for (auto const& entry : launcher.Entries()) {
        if (entry.hidden)
            continue;
        auto const id = QString::fromStdString(entry.id);
        auto* item = new QListWidgetItem(Launcher::IconFor(&entry), QString::fromStdString(entry.name), list);
        item->setData(Qt::UserRole, id);
        item->setCheckState(m_hidden.contains(id) ? Qt::Unchecked : Qt::Checked);
    }
    layout->addWidget(list);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted)
        return;
    QStringList hidden;
    for (int i = 0; i < list->count(); ++i) {
        if (list->item(i)->checkState() == Qt::Unchecked)
            hidden << list->item(i)->data(Qt::UserRole).toString();
    }
    hidden.sort();
    if (hidden == m_hidden)
        return;
    m_hidden = hidden;
    Q_EMIT Modified();
}

void AdvancedTab::ClearRecords()
{
    if (QMessageBox::question(this, tr("Clear"), tr("Do you want to forget the recently used documents and the commands of Run? Other desktops and programs share the list of documents.")) != QMessageBox::Yes)
        return;
    QFile::remove(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/recently-used.xbel"));
    auto settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    for (auto const& key : settings.Keys("Run"))
        settings.Remove("Run", key);
    settings.Save(XdgPaths::SettingsFile());
}

}
