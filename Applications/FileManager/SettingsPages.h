// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreCore/ConfigFile.h>

#include <QWidget>

class QAbstractButton;
class QCheckBox;
class QComboBox;
class QLabel;
class QPainter;
class QPushButton;
class QRadioButton;
class QSlider;

namespace Vitre {

// A page of the Control Panel with controls, which takes the place of a dialog
class SettingsPage : public QWidget {
    Q_OBJECT
public:
    // Null if there is none with this name.
    static SettingsPage* Make(QString const& page, QWidget* parent);
    // Whether links stand at its left
    virtual bool HasPane() const { return true; }
    // Whether it stands in the middle of a window that is wider than `Block`
    virtual bool IsCentered() const { return false; }
    static constexpr int Block = 786;
    // What goes on beside it: the gray strip with the buttons, or a line
    virtual void PaintBands(QPainter&, QRect const& all) const;
    // For that width. What the window has no room for is scrolled.
    virtual int ContentHeight(int) const { return 0; }
    virtual int ItemCount() const { return 0; } // of a page that looks like a folder
    // What was typed into the search field, if it is only for this page
    virtual bool Filter(QString const&) { return false; }

Q_SIGNALS:
    void Left(); // with "Save changes" or "Cancel"
    void Chosen(QString const& page);

protected:
    explicit SettingsPage(QWidget* parent);
    QLabel* AddTitle(QString const&, int x, int y);
    QLabel* AddText(QString const&, int x, int y, int width, bool isGray = false);
    // Text that can be clicked
    QAbstractButton* AddLink(QString const&, int x, int y);
    // The gray strip below, with buttons that keep to the right
    void AddFoot(QString const& accept, bool hasApply = false);
    // A name with a line up to the end
    QWidget* AddHeading(QString const&, int x, int y, int width);
    virtual void Accept() { Q_EMIT Left(); }
    virtual void Cancel() { Q_EMIT Left(); }
    virtual void Apply() { }
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;

    static ConfigFile Settings();
    static void Save(ConfigFile const&);

    QPushButton* m_accept { nullptr };
    QPushButton* m_cancel { nullptr };
    QPushButton* m_apply { nullptr };
};

// Those that came with Windows 7. Null for other names
SettingsPage* MakeActionPage(QString const& page, QWidget* parent);
SettingsPage* MakeDisplayPage(QString const& page, QWidget* parent);
SettingsPage* MakeAccessPage(QString const& page, QWidget* parent);
// Default Programs and AutoPlay, since Windows Vista
SettingsPage* MakeDefaultsPage(QString const& page, QWidget* parent);
// The libraries, and one without a folder
SettingsPage* MakeLibraryPage(QString const& page, QWidget* parent);
void AddLibrary(SettingsPage&); // to the page with all of them
// Fonts, since Windows 7
SettingsPage* MakeFontPage(QString const& page, QWidget* parent);
SettingsPage* MakePlacePage(QString const& page, QWidget* parent);
// Backup and Restore, since Windows Vista
SettingsPage* MakeBackupPage(QString const& page, QWidget* parent);
// User Accounts, since Windows Vista
SettingsPage* MakeAccountPage(QString const& page, QWidget* parent);
bool OpenCredentials(); // false if there is no program for that
bool AreAccountsMine(); // whether these pages are about the user

}
