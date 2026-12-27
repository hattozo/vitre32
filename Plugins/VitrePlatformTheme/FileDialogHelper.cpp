// SPDX-License-Identifier: BSD-2-Clause
#include "FileDialogHelper.h"

#include <LibVitreExplorer/DialogFrame.h>
#include <LibVitreShell/FileDialog.h>

#include <QApplication>
#include <QFileInfo>
#include <QMimeDatabase>
#include <QWindow>

#include <utility>

namespace Vitre {

FileDialogHelper::FileDialogHelper() = default;
FileDialogHelper::~FileDialogHelper() = default;

bool FileDialogHelper::IsPossible() { return qobject_cast<QApplication*>(qApp); }

QStringList FileDialogHelper::Filters() const
{
    auto filters = options()->nameFilters();
    if (auto const types = options()->mimeTypeFilters(); !types.isEmpty()) {
        filters.clear();
        for (auto const& type : types)
            filters << QMimeDatabase().mimeTypeForName(type).filterString();
    }
    return filters;
}

// The options are only complete when it is shown.
void FileDialogHelper::Create()
{
    using O = QFileDialogOptions;
    auto const& o = *options();
    using Mode = FileDialog::Mode;
    auto const mode = o.fileMode() == O::Directory || o.fileMode() == O::DirectoryOnly ? Mode::Directory
        : o.acceptMode() == O::AcceptSave                                             ? Mode::Save
        : o.fileMode() == O::ExistingFiles                                            ? Mode::OpenSeveral
                                                                                      : Mode::Open;
    UseExplorerDialogs();
    m_dialog = std::make_unique<FileDialog>(mode);
    if (!o.windowTitle().isEmpty())
        m_dialog->setWindowTitle(o.windowTitle());
    QList<FileFilter> filters;
    int current = 0;
    auto const wanted = !m_filter.isEmpty() ? m_filter : o.initiallySelectedNameFilter();
    for (auto const& text : Filters()) {
        if (text == wanted)
            current = int(filters.size());
        filters << FileDialog::ParseFilter(text);
    }
    m_dialog->SetFilters(filters, current);
    m_dialog->SetDefaultSuffix(o.defaultSuffix());
    m_dialog->SetConfirmOverwrite(!o.testOption(O::DontConfirmOverwrite));
    if (options()->isLabelExplicitlySet(O::Accept))
        m_dialog->SetAcceptLabel(o.labelText(O::Accept));

    auto const start = !m_directory.isEmpty() ? m_directory : o.initialDirectory();
    auto file = !m_file.isEmpty() ? m_file : o.initiallySelectedFiles().value(0);
    if (start.isLocalFile())
        m_dialog->SetDirectory(start.toLocalFile());
    if (auto const path = file.toLocalFile(); !path.isEmpty()) {
        QFileInfo const info(path);
        if (info.isAbsolute() && QFileInfo(info.absolutePath()).isDir())
            m_dialog->SetDirectory(info.absolutePath());
        if (mode != Mode::Directory)
            m_dialog->SetName(info.fileName());
    }

    connect(m_dialog.get(), &QDialog::accepted, this, [this] {
        auto const files = selectedFiles();
        if (files.size() == 1)
            Q_EMIT fileSelected(files.first());
        Q_EMIT filesSelected(files);
        Q_EMIT accept();
    });
    connect(m_dialog.get(), &QDialog::rejected, this, &QPlatformDialogHelper::reject);
    connect(m_dialog.get(), &FileDialog::CurrentChanged, this, [this](QString const& path) { Q_EMIT currentChanged(QUrl::fromLocalFile(path)); });
    connect(m_dialog.get(), &FileDialog::DirectoryChanged, this, [this](QString const& path) { Q_EMIT directoryEntered(QUrl::fromLocalFile(path)); });
    connect(m_dialog.get(), &FileDialog::FilterChanged, this, [this](int index) { Q_EMIT filterSelected(Filters().value(index)); });
}

bool FileDialogHelper::show(Qt::WindowFlags flags, Qt::WindowModality modality, QWindow* parent)
{
    Create();
    m_dialog->setWindowFlags(flags | Qt::Dialog);
    m_dialog->setWindowModality(modality);
    m_dialog->winId();
    m_dialog->windowHandle()->setTransientParent(parent);
    // Qt has a dialog of its own that it doesn't show. It becomes modal right
    // after this, and would block ours if that was there before it.
    m_isWaiting = true;
    QMetaObject::invokeMethod(this, &FileDialogHelper::ShowNow, Qt::QueuedConnection);
    return true;
}

void FileDialogHelper::ShowNow()
{
    if (std::exchange(m_isWaiting, false) && m_dialog)
        m_dialog->show();
}

void FileDialogHelper::exec()
{
    // show() was called before, but nothing is visible yet.
    m_isWaiting = false;
    if (m_dialog)
        m_dialog->exec();
}

void FileDialogHelper::hide()
{
    m_isWaiting = false;
    if (m_dialog)
        m_dialog->hide();
}

void FileDialogHelper::setDirectory(QUrl const& directory)
{
    m_directory = directory;
    if (m_dialog)
        m_dialog->SetDirectory(directory.toLocalFile());
}

QUrl FileDialogHelper::directory() const { return m_dialog ? QUrl::fromLocalFile(m_dialog->Directory()) : m_directory; }

void FileDialogHelper::selectFile(QUrl const& file)
{
    m_file = file;
    if (m_dialog)
        m_dialog->SetName(file.fileName());
}

QList<QUrl> FileDialogHelper::selectedFiles() const
{
    if (!m_dialog)
        return m_file.isEmpty() ? QList<QUrl> {} : QList<QUrl> { m_file };
    QList<QUrl> urls;
    for (auto const& path : m_dialog->Files())
        urls << QUrl::fromLocalFile(path);
    return urls;
}

void FileDialogHelper::selectNameFilter(QString const& filter)
{
    m_filter = filter;
    if (auto const index = Filters().indexOf(filter); m_dialog && index >= 0)
        m_dialog->SetFilter(int(index));
}

QString FileDialogHelper::selectedNameFilter() const { return m_dialog ? Filters().value(m_dialog->CurrentFilter()) : m_filter; }

}
