// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreCore/ConfigFile.h>

#include <QDialog>
#include <QHash>

class QPushButton;
class QTabWidget;
class QVBoxLayout;

namespace Vitre {

// Windows Vista still has many windows of the versions before, with their small letters
// ("MS Shell Dlg", 8 points), and in some only those are new. Call it before anything
// is made. It does nothing in the versions before.
enum class Letters { Old, Small };
void UseLetters(Letters);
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
    void SetHeader(QWidget*); // above the pages
    // Its size with the letters of the versions before. In Windows Vista, everything
    // grows with the letters, unless the window has the old ones. Call it before
    // adding pages.
    void SetSize(int width, int height);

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
    bool m_isEnlarged { false };
};

}
