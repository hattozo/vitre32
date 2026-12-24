// SPDX-License-Identifier: BSD-2-Clause
#include "SettingsWindow.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreWayland/MonitorClient.h>
#include <LibVitreWayland/ShellClient.h>

#include <QBoxLayout>
#include <QCloseEvent>
#include <QGroupBox>
#include <QIcon>
#include <QKeyEvent>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QTabWidget>

namespace Vitre {

QVBoxLayout* AddPictureGroup(QLayout& parent, QString const& title, char const* icon)
{
    auto* group = new QGroupBox(title);
    auto* row = new QHBoxLayout(group);
    row->setSpacing(16);
    auto* picture = new QLabel;
    picture->setPixmap(QIcon::fromTheme(QLatin1String(icon)).pixmap(32, 32));
    row->addWidget(picture, 0, Qt::AlignTop);
    auto* column = new QVBoxLayout;
    column->setContentsMargins(0, 4, 0, 0);
    column->setSpacing(6);
    row->addLayout(column, 1);
    parent.addWidget(group);
    return column;
}

SettingsWindow::SettingsWindow(QString const& title, QWidget* parent, DefaultsButton defaultsButton)
    : QDialog(parent)
    , m_tabs(new QTabWidget)
    , m_apply(new QPushButton(tr("&Apply")))
{
    setWindowTitle(title);
    // The measures are those of Display Properties in Windows 2000.
    setFixedSize(398, 422);
    MarkAsDialog(*this);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(6, 7, 6, 7);
    layout->setSpacing(7);
    layout->addWidget(m_tabs, 1);

    auto* ok = new QPushButton(tr("OK"));
    auto* cancel = new QPushButton(tr("Cancel"));
    auto* buttons = new QHBoxLayout;
    buttons->setSpacing(6);
    if (defaultsButton == DefaultsButton::Yes) {
        auto* defaults = new QPushButton(tr("&Defaults"));
        defaults->setFixedSize(75, 23);
        buttons->addWidget(defaults);
        connect(defaults, &QPushButton::clicked, this, [this] {
            for (auto* tab : m_pages)
                tab->Defaults();
        });
    }
    buttons->addStretch(1);
    for (auto* button : { ok, cancel, m_apply }) {
        button->setFixedSize(75, 23);
        buttons->addWidget(button);
    }
    layout->addLayout(buttons);
    ok->setDefault(true);
    m_apply->setEnabled(false);
    connect(ok, &QPushButton::clicked, this, [this] {
        if (!m_modified || Apply())
            accept();
    });
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_apply, &QPushButton::clicked, this, &SettingsWindow::Apply);

    // Someone else changed the settings.
    connect(&ThemeWatcher::Instance(), &ThemeWatcher::Changed, this, [this] {
        if (!m_modified && !m_applying)
            Load();
    });
}

void SettingsWindow::AddTab(SettingsTab* tab, QString const& title, QString const& id)
{
    tab->Load(ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}));
    m_pages.append(tab);
    m_ids.insert(id, tab);
    m_tabs->addTab(tab, title);
    connect(tab, &SettingsTab::Modified, this, [this] { SetModified(true); });
}

void SettingsWindow::OpenTab(QString const& id)
{
    if (auto* tab = m_ids.value(id))
        m_tabs->setCurrentWidget(tab);
}

void SettingsWindow::Load()
{
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    for (auto* tab : m_pages)
        tab->Load(settings);
}

void SettingsWindow::SetModified(bool modified)
{
    m_modified = modified;
    m_apply->setEnabled(modified);
}

bool SettingsWindow::Apply()
{
    if (m_applying)
        return false;
    m_applying = true;
    bool ok = true;
    for (auto* tab : m_pages)
        ok = ok && tab->Confirm();
    if (ok) {
        // Read again, since other programs change it too.
        auto const path = XdgPaths::SettingsFile();
        auto settings = ConfigFile::Load(path).value_or(ConfigFile {});
        for (auto* tab : m_pages)
            tab->Save(settings);
        ok = settings.Save(path);
        if (!ok)
            QMessageBox::warning(this, windowTitle(), tr("%1 could not be saved.").arg(QString::fromStdString(path.string())));
    }
    m_applying = false;
    if (ok) {
        ReloadCompositorSettings();
        SetModified(false);
        Load();
    }
    return ok;
}

bool SettingsWindow::MayClose()
{
    if (!m_modified)
        return true;
    auto const answer = QMessageBox::warning(this, tr("Unsaved Changes"), tr("Apply these settings before closing?"),
        QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel, QMessageBox::Yes);
    return answer == QMessageBox::No || (answer == QMessageBox::Yes && Apply());
}

void SettingsWindow::closeEvent(QCloseEvent* event)
{
    // Only the titlebar's button asks; Cancel says enough.
    if (!MayClose()) {
        event->ignore();
        return;
    }
    SetModified(false);
    QDialog::closeEvent(event);
}

void SettingsWindow::keyPressEvent(QKeyEvent* event)
{
    if (event->matches(QKeySequence::Cancel)) {
        close();
        return;
    }
    QDialog::keyPressEvent(event);
}

}
