// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "ChangeDialog.h"
#include "PackageModel.h"

#include <LibVitreShell/Launcher.h>

#include <QMainWindow>
#include <QTimer>

#include <functional>

class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTabBar;
class QTreeView;

namespace Vitre {

// Finds, installs, removes and updates software: a search field, a list for each
// of three pages, and what is known about the selected package below it.
// Everything has to fit on a screen of 640x480 with the taskbar.
class PackageWindow final : public QMainWindow {
    Q_OBJECT
public:
    enum Page { Installed, Available, Updates };

    PackageWindow();
    void Open(Page);
    // Tells if one of them is for another system.
    void InstallFiles(QStringList const& paths);

protected:
    void dragEnterEvent(QDragEnterEvent*) override;
    void dropEvent(QDropEvent*) override;

private:
    struct List {
        PackageModel* model;
        PackageFilter* filter;
        QTreeView* view;
        QString message; // instead of an empty list
        bool isLoaded { false };
        int waiting { 0 }; // for this many package managers
        int run { 0 };     // to tell old answers from new ones
        QList<PackageModel::Row> rows; // so far
    };
    void CreateMenus();
    List& Current() { return m_lists[m_page]; }
    void Read(QStringList command, std::function<void(QByteArray const& output, QString const& error)>);
    void LoadInstalled();
    void FindPrograms(PackageBackend const&, int run);
    void Search();
    void LoadUpdates();
    void CheckNow();
    void Arrived(Page, int run);
    void SetMessage(Page, QString const&);

    void ShowPage(int);
    void TextChanged();
    void UpdateDescription();
    void ShowDetails();
    QList<PackageModel::Row> Selection() const;
    void Act();
    void Change(QList<PackageStep> const&);

    std::vector<std::unique_ptr<PackageBackend>> m_backends;
    Launcher m_launcher;
    QHash<QString, QHash<QString, QString>> m_versions; // of what is installed
    List m_lists[3];
    int m_page { Installed };
    QTimer m_searchTimer;
    QString m_searched;

    QLineEdit* m_text;
    QTabBar* m_tabs;
    QWidget* m_pages;
    QLabel* m_title;
    QLabel* m_summary;
    QWidget* m_showRow;
    QComboBox* m_show;
    QPushButton* m_check;
    QPushButton* m_details;
    QPushButton* m_act;
    QLabel* m_status;
    QAction* m_actAction;
    QAction* m_detailsAction;
};

}
