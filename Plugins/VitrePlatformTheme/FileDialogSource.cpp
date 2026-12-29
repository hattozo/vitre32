// SPDX-License-Identifier: BSD-2-Clause
#include "FileDialogSource.h"

#include <LibVitreExplorer/DialogFrame.h>
#include <LibVitreShell/FileDialog.h>

#include <QFileInfo>
#include <QWindow>

namespace Vitre {

namespace {

class OwnFileDialog final : public FileDialogSource {
public:
    explicit OwnFileDialog(FileDialogRequest const& request)
        : m_dialog(ModeOf(request.mode))
    {
        if (!request.title.isEmpty())
            m_dialog.setWindowTitle(request.title);
        QList<FileFilter> filters;
        for (auto const& text : request.filters)
            filters << FileDialog::ParseFilter(text);
        m_dialog.SetFilters(filters, request.filter);
        m_dialog.SetDefaultSuffix(request.defaultSuffix);
        m_dialog.SetConfirmOverwrite(request.confirmOverwrite);
        if (!request.acceptLabel.isEmpty())
            m_dialog.SetAcceptLabel(request.acceptLabel);
        if (request.directory.isLocalFile())
            m_dialog.SetDirectory(request.directory.toLocalFile());
        if (auto const path = request.file.toLocalFile(); !path.isEmpty()) {
            QFileInfo const info(path);
            if (info.isAbsolute() && QFileInfo(info.absolutePath()).isDir())
                m_dialog.SetDirectory(info.absolutePath());
            if (request.mode != FileDialogRequest::Mode::Directory)
                m_dialog.SetName(info.fileName());
        }
        QObject::connect(&m_dialog, &QDialog::accepted, &m_dialog, [this] { accepted(); });
        QObject::connect(&m_dialog, &QDialog::rejected, &m_dialog, [this] { rejected(); });
        QObject::connect(&m_dialog, &FileDialog::CurrentChanged, &m_dialog, [this](QString const& path) { currentChanged(path); });
        QObject::connect(&m_dialog, &FileDialog::DirectoryChanged, &m_dialog, [this](QString const& path) { directoryChanged(path); });
        QObject::connect(&m_dialog, &FileDialog::FilterChanged, &m_dialog, [this](int index) { filterChanged(index); });
    }

    void Show(Qt::WindowFlags flags, Qt::WindowModality modality, QWindow* parent) override
    {
        m_dialog.setWindowFlags(flags | Qt::Dialog);
        m_dialog.setWindowModality(modality);
        m_dialog.winId();
        m_dialog.windowHandle()->setTransientParent(parent);
    }
    void ShowNow() override { m_dialog.show(); }
    void Exec() override { m_dialog.exec(); }
    void Hide() override { m_dialog.hide(); }
    void SetDirectory(QString const& path) override { m_dialog.SetDirectory(path); }
    QString Directory() const override { return m_dialog.Directory(); }
    void SetName(QString const& name) override { m_dialog.SetName(name); }
    QStringList Files() const override { return m_dialog.Files(); }
    void SetFilter(int index) override { m_dialog.SetFilter(index); }
    int CurrentFilter() const override { return m_dialog.CurrentFilter(); }

private:
    static FileDialog::Mode ModeOf(FileDialogRequest::Mode mode)
    {
        UseExplorerDialogs();
        switch (mode) {
        case FileDialogRequest::Mode::Directory:
            return FileDialog::Mode::Directory;
        case FileDialogRequest::Mode::Save:
            return FileDialog::Mode::Save;
        case FileDialogRequest::Mode::OpenSeveral:
            return FileDialog::Mode::OpenSeveral;
        case FileDialogRequest::Mode::Open:
            break;
        }
        return FileDialog::Mode::Open;
    }

    FileDialog m_dialog;
};

}

std::unique_ptr<FileDialogSource> MakeOwnFileDialog(FileDialogRequest const& request) { return std::make_unique<OwnFileDialog>(request); }

}
