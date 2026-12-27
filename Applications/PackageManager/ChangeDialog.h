// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Backend.h"

#include <LibVitreShell/RootCommand.h>

#include <QDialog>

class QCheckBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;
class QTreeWidget;

namespace Vitre {

// What to do with one package manager
struct PackageStep {
    PackageBackend const* backend;
    PackageBackend::Action action;
    QList<Package> packages;
};

// Shows everything that the steps would change, asks for the password, and then
// does it. Nothing happens before the user has seen the list.
class ChangeDialog final : public QDialog {
    Q_OBJECT
public:
    // `installed`: names of all installed packages of each package manager, to
    // tell what is new from what is replaced.
    ChangeDialog(QList<PackageStep>, QHash<QString, QHash<QString, QString>> installed, QWidget* parent);

    bool HasChanged() const { return m_hasChanged; }

protected:
    void closeEvent(QCloseEvent*) override;
    void reject() override;

private:
    enum class Stage { Password, Looking, Preview, Working, Done };
    void Go();
    void SetStage(Stage);
    void LookAt(int step);
    void Looked(int step, QByteArray const& output, int code);
    void Work(int step);
    QList<PackageChange> AsAsked(PackageStep const&) const;
    void Fail(QString const& what);
    void Add(PackageBackend const&, QList<PackageChange> const&);
    void Warn();
    bool NeedsRoot() const;

    QList<PackageStep> m_steps;
    QHash<QString, QHash<QString, QString>> const m_installed;
    Stage m_stage { Stage::Looking };
    int m_step { 0 };
    bool m_hasChanged { false };
    bool m_hasFailed { false };
    QStringList m_removed;
    QStringList m_changed;
    qint64 m_total { 0 };
    int m_count { 0 };
    RootCommand m_command;

    QLabel* m_text;
    QTreeWidget* m_list;
    QCheckBox* m_keep;
    QLabel* m_warning;
    QWidget* m_space; // instead of the list and the messages
    QWidget* m_passwordRow;
    QLineEdit* m_password;
    QProgressBar* m_progress;
    QPlainTextEdit* m_log;
    QStringList m_files; // that build the packages
    QPushButton* m_showFiles;
    QPushButton* m_details;
    QPushButton* m_ok;
    QPushButton* m_cancel;
};

}
