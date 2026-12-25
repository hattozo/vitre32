// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <qpa/qplatformdialoghelper.h>

#include <memory>

namespace Vitre {

class FileDialog;

// Lets the file dialogs of all Qt programs be ours.
class FileDialogHelper final : public QPlatformFileDialogHelper {
    Q_OBJECT
public:
    FileDialogHelper();
    ~FileDialogHelper() override;

    // Programs without Qt Widgets can't have it.
    static bool IsPossible();

    void exec() override;
    bool show(Qt::WindowFlags, Qt::WindowModality, QWindow* parent) override;
    void hide() override;

    bool defaultNameFilterDisables() const override { return false; }
    void setDirectory(QUrl const&) override;
    QUrl directory() const override;
    void selectFile(QUrl const&) override;
    QList<QUrl> selectedFiles() const override;
    void setFilter() override { }
    void selectNameFilter(QString const&) override;
    QString selectedNameFilter() const override;

private:
    void Create();
    void ShowNow();
    QStringList Filters() const;

    std::unique_ptr<FileDialog> m_dialog;
    bool m_isWaiting { false }; // to be shown
    QUrl m_directory;
    QUrl m_file;
    QString m_filter;
};

}
