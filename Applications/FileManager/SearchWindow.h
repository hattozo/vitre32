// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreShell/Launcher.h>

#include <QMainWindow>

#include <atomic>
#include <memory>

class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTreeWidget;

namespace Vitre {

// "Search for Files and Folders".
class SearchWindow final : public QMainWindow {
    Q_OBJECT
public:
    // Searches at once if there is a name.
    explicit SearchWindow(QString const& directory, QString const& name = {});
    ~SearchWindow() override;

private:
    void Start();
    void Stop();
    void Found(QStringList const& paths);

    Launcher m_launcher;
    QLineEdit* m_name;
    QLineEdit* m_text;
    QComboBox* m_directory;
    QPushButton* m_start;
    QPushButton* m_stop;
    QTreeWidget* m_results;
    QLabel* m_status;
    // Tells the thread to end. Each search has its own.
    std::shared_ptr<std::atomic<bool>> m_stopped;
};

}
