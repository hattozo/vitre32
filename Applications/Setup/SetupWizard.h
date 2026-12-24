// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QString>
#include <QWizard>

class QCheckBox;
class QComboBox;
class QLabel;
class QListWidget;
class QProgressBar;
class QRadioButton;

namespace Vitre {

// Asks for the version of Windows to look like, the ISO to take the artwork
// from, and a few settings. SessionManager starts it before the desktop at the
// first login, and the Control Panel later.
class SetupWizard final : public QWizard {
    Q_OBJECT
public:
    enum Page { Welcome, Version, Artwork, Copying, Preferences, Finished };

    SetupWizard();

    QString Edition; // as in [Shell] Edition
    QString Iso;     // empty to go on without

    // What the pages chose, and that this has been done.
    bool Save();

private:
    void reject() override;
    void accept() override;
    int nextId() const override;
};

class VersionPage final : public QWizardPage {
    Q_OBJECT
public:
    explicit VersionPage(SetupWizard&);
    bool validatePage() override;

private:
    SetupWizard& m_wizard;
    QList<QRadioButton*> m_choices;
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
    void Add(QString const& path, QString const& edition, bool chosenByUser);
    void Browse();

    SetupWizard& m_wizard;
    QRadioButton* m_use;
    QRadioButton* m_without;
    QListWidget* m_files;
    QLabel* m_status;
    int m_search { 0 }; // to tell old answers from new ones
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

class PreferencesPage final : public QWizardPage {
    Q_OBJECT
public:
    explicit PreferencesPage(SetupWizard&);
    void initializePage() override;

    QString Scheme() const;
    QString ClockFormat() const;
    QString KeyboardLayout() const; // empty for that of the system
    bool RestyleWine() const;

private:
    QComboBox* m_scheme;
    QComboBox* m_keyboard;
    QRadioButton* m_clock12;
    QRadioButton* m_clock24;
    QCheckBox* m_wine;
};

// ISO images in the places where they usually are.
QStringList FindIsoFiles();

}
