// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreShell/UnmountedDrives.h>

#include <QRadioButton>
#include <QProcess>
#include <QString>
#include <QWizard>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QProgressBar;
class QRadioButton;

namespace Vitre {

// Asks for the version of Windows to look like, the ISO to take the artwork
// from, and a few settings. SessionManager starts it before the desktop at the
// first login, and the Control Panel later.
//
// For the login screen, which has no access to anyone's files, it only imports
// an ISO and then copies the artwork to where all users can read it. The login
// screen starts it as the user who wants that.
class SetupWizard final : public QWizard {
    Q_OBJECT
public:
    enum Page { Welcome, Version, Artwork, Copying, Preferences, Login, Sharing, Finished };

    enum class Purpose { Desktop, LoginScreen };

    explicit SetupWizard(Purpose = Purpose::Desktop);

    bool IsForLoginScreen() const { return m_purpose == Purpose::LoginScreen; }

    QString Edition; // as in [Shell] Edition
    QString Iso;     // empty to go on without
    // Whether to change the login screen of the computer
    QString ImportedLanguage; // of the ISO, or empty
    enum class LoginChange { None, Enable, Disable, Match } ChangeLogin { LoginChange::None };
    // And whether the computer shows the boot screen of that version while it starts
    enum class BootChange { None, On, Off } ChangeBoot { BootChange::None };
    // And what the kernel says before that
    // System Recovery Options, for when the computer can't start
    BootChange ChangeRecovery { BootChange::None };
    enum class MessageChange { None, Hide, Show } ChangeMessages { MessageChange::None };

    // What the pages chose, and that this has been done.
    QLabel* m_finished; // the text of the last page
    QCheckBox* m_logOff; // on it, if the new version can only be seen after that
    bool Save();

private:
    void reject() override;
    void accept() override;
    int nextId() const override;
    void initializePage(int id) override;

    Purpose const m_purpose;
};

class VersionPage final : public QWizardPage {
    Q_OBJECT
public:
    explicit VersionPage(SetupWizard&);
    void initializePage() override;
    bool validatePage() override;

private:
    SetupWizard& m_wizard;
    QList<QRadioButton*> m_choices;
    QList<QLabel*> m_states; // of each: whether its files are here, or its ISO
};

class ArtworkPage final : public QWizardPage {
    Q_OBJECT
public:
    explicit ArtworkPage(SetupWizard&);
    void initializePage() override;
    bool isComplete() const override;
    bool validatePage() override;

private:
    void Search();
    void LookAtDiscs();
    UnmountedDrives m_drives;
    QStringList m_discs; // what udisks says of those that were looked at
    void Add(QString const& path, QString const& edition, bool chosenByUser);
    void Browse();

    SetupWizard& m_wizard;
    QRadioButton* m_use;
    QRadioButton* m_without;
    QListWidget* m_files;
    QLabel* m_status;
    int m_search { 0 }; // to tell old answers from new ones
    bool m_isOld { false }; // what was copied before lacks something
    bool m_isKept { false }; // by the user's own choice
};

class CopyingPage final : public QWizardPage {
    Q_OBJECT
public:
    explicit CopyingPage(SetupWizard&);
    void initializePage() override;
    bool isComplete() const override { return m_done; }

private:
    void Ended(QString const& error, QStringList const& problems);

    SetupWizard& m_wizard;
    QLabel* m_what;
    QProgressBar* m_progress;
    bool m_done { false };
};

// Whether to use Vitre32's own login screen. Only where that can be set up.
class LoginPage final : public QWizardPage {
    Q_OBJECT
public:
    explicit LoginPage(SetupWizard&);
    void initializePage() override;
    bool validatePage() override;

    void UpdateBootNote();

    // The program that does it. Empty if this is not installed or not possible.
    static QString Helper();

private:
    SetupWizard& m_wizard;
    QRadioButton* m_use;
    QRadioButton* m_keep;
    QRadioButton* m_match; // the version that was just chosen
    QLabel* m_matchText;
    QLabel* m_useText;
    QLabel* m_bootNote;
    QCheckBox* m_boot;
    QCheckBox* m_quiet;
    QCheckBox* m_recovery;
    bool m_isOn;
    bool m_isBootOn;
    bool m_isRecoveryOn;
    bool m_isQuiet;
};

// Asks for the password of an administrator, for sudo.
class SharingPage final : public QWizardPage {
    Q_OBJECT
public:
    explicit SharingPage(SetupWizard&);
    void initializePage() override;
    bool isComplete() const override;
    bool validatePage() override; // goes on by itself once it has worked

private:
    void Ended(bool worked);
    QStringList Command() const;
    QStringList BootCommands() const; // for SetUpLogin, one after another

    SetupWizard& m_wizard;
    QLabel* m_text;
    QLineEdit* m_password;
    QLabel* m_status;
    QProcess m_process;
    bool m_done { false };
};

class PreferencesPage final : public QWizardPage {
    Q_OBJECT
public:
    explicit PreferencesPage(SetupWizard&);
    void initializePage() override;

    QString Scheme() const;
    QString ClockFormat() const;
    void SetClock(bool hasTwelveHours) { (hasTwelveHours ? m_clock12 : m_clock24)->setChecked(true); }
    QString KeyboardLayout() const; // empty for that of the system
    bool RestyleWine() const;

private:
    QComboBox* m_scheme;
    QComboBox* m_keyboard;
    QString m_edition; // that the schemes are for
    QRadioButton* m_clock12;
    QRadioButton* m_clock24;
    QCheckBox* m_wine;
};

// ISO images in the places where they usually are.
QStringList FindIsoFiles();

}
