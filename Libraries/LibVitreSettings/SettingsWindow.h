// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreCore/ConfigFile.h>

#include <QDialog>
#include <QHash>

class QPushButton;
class QTabWidget;
class QVBoxLayout;

namespace Vitre {

// One page of a SettingsWindow.
class SettingsTab : public QWidget {
    Q_OBJECT
public:
    // Shows what the settings file says. Must not emit Modified().
    virtual void Load(ConfigFile const&) = 0;
    // Called before anything is saved. False if the user went back on it.
    virtual bool Confirm() { return true; }
    // Writes this page's settings, leaving the others alone.
    virtual void Save(ConfigFile&) = 0;
    // Shows the default settings, for the user to apply.
    virtual void Defaults() { }

Q_SIGNALS:
    void Modified();
};

// A group with a picture at its left, and a column for its widgets.
QVBoxLayout* AddPictureGroup(QLayout&, QString const& title, char const* icon);

// The dialogs with OK, Cancel and Apply that Windows calls property sheets.
class SettingsWindow final : public QDialog {
    Q_OBJECT
public:
    enum class DefaultsButton { No, Yes };
    explicit SettingsWindow(QString const& title, QWidget* parent = nullptr, DefaultsButton = DefaultsButton::No);

    void AddTab(SettingsTab*, QString const& title, QString const& id);
    void OpenTab(QString const& id);

protected:
    void closeEvent(QCloseEvent*) override;
    void keyPressEvent(QKeyEvent*) override;

private:
    void Load();
    bool Apply();
    void SetModified(bool);
    bool MayClose();

    QTabWidget* m_tabs;
    QPushButton* m_apply;
    QList<SettingsTab*> m_pages;
    QHash<QString, SettingsTab*> m_ids;
    bool m_modified { false };
    bool m_applying { false };
};

}
