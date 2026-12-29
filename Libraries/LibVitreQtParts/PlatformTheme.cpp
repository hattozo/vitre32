// SPDX-License-Identifier: BSD-2-Clause
// The part `PlatformTheme`, see QtParts.h. It uses private headers of Qt, and has to do with nothing
// else of Vitre32, as it is also built on the computers of users. An update of Qt may require
// changes here.
#include "PlatformSource.h"

#include <QMimeDatabase>
#include <QObject>
#include <QVariant>
#include <qpa/qplatformdialoghelper.h>
#include <qpa/qplatformsystemtrayicon.h>
#include <qpa/qplatformtheme.h>
#include <qpa/qwindowsysteminterface.h>
#include <QtGui/private/qgenericunixtheme_p.h>

#include <memory>
#include <utility>

namespace Vitre {

namespace {

// Lets the file dialogs of all Qt programs be ours.
class FileDialogHelper final : public QPlatformFileDialogHelper {
public:
    explicit FileDialogHelper(PlatformSource& source)
        : m_source(source)
    {
    }

    void exec() override
    {
        // show() was called before, but nothing is visible yet.
        m_isWaiting = false;
        if (m_dialog)
            m_dialog->Exec();
    }

    bool show(Qt::WindowFlags flags, Qt::WindowModality modality, QWindow* parent) override
    {
        Create();
        m_dialog->Show(flags, modality, parent);
        // Qt has a dialog of its own that it doesn't show. It becomes modal right
        // after this, and would block ours if that was there before it.
        m_isWaiting = true;
        QMetaObject::invokeMethod(this, [this] {
            if (std::exchange(m_isWaiting, false) && m_dialog)
                m_dialog->ShowNow(); }, Qt::QueuedConnection);
        return true;
    }

    void hide() override
    {
        m_isWaiting = false;
        if (m_dialog)
            m_dialog->Hide();
    }

    bool defaultNameFilterDisables() const override { return false; }

    void setDirectory(QUrl const& directory) override
    {
        m_directory = directory;
        if (m_dialog)
            m_dialog->SetDirectory(directory.toLocalFile());
    }
    QUrl directory() const override { return m_dialog ? QUrl::fromLocalFile(m_dialog->Directory()) : m_directory; }

    void selectFile(QUrl const& file) override
    {
        m_file = file;
        if (m_dialog)
            m_dialog->SetName(file.fileName());
    }
    QList<QUrl> selectedFiles() const override
    {
        if (!m_dialog)
            return m_file.isEmpty() ? QList<QUrl> {} : QList<QUrl> { m_file };
        QList<QUrl> urls;
        for (auto const& path : m_dialog->Files())
            urls << QUrl::fromLocalFile(path);
        return urls;
    }

    void setFilter() override { }
    void selectNameFilter(QString const& filter) override
    {
        m_filter = filter;
        if (auto const index = Filters().indexOf(filter); m_dialog && index >= 0)
            m_dialog->SetFilter(int(index));
    }
    QString selectedNameFilter() const override { return m_dialog ? Filters().value(m_dialog->CurrentFilter()) : m_filter; }

private:
    QStringList Filters() const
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
    void Create()
    {
        using O = QFileDialogOptions;
        using Mode = FileDialogRequest::Mode;
        auto const& o = *options();
        FileDialogRequest request;
        request.mode = o.fileMode() == O::Directory || o.fileMode() == O::DirectoryOnly ? Mode::Directory
            : o.acceptMode() == O::AcceptSave                                          ? Mode::Save
            : o.fileMode() == O::ExistingFiles                                         ? Mode::OpenSeveral
                                                                                       : Mode::Open;
        request.title = o.windowTitle();
        request.filters = Filters();
        request.filter = std::max(0, int(request.filters.indexOf(!m_filter.isEmpty() ? m_filter : o.initiallySelectedNameFilter())));
        request.defaultSuffix = o.defaultSuffix();
        request.confirmOverwrite = !o.testOption(O::DontConfirmOverwrite);
        if (options()->isLabelExplicitlySet(O::Accept))
            request.acceptLabel = o.labelText(O::Accept);
        request.directory = !m_directory.isEmpty() ? m_directory : o.initialDirectory();
        request.file = !m_file.isEmpty() ? m_file : o.initiallySelectedFiles().value(0);
        m_dialog = m_source.MakeFileDialog(request);
        m_dialog->accepted = [this] {
            auto const files = selectedFiles();
            if (files.size() == 1)
                Q_EMIT fileSelected(files.first());
            Q_EMIT filesSelected(files);
            Q_EMIT accept();
        };
        m_dialog->rejected = [this] { Q_EMIT reject(); };
        m_dialog->currentChanged = [this](QString const& path) { Q_EMIT currentChanged(QUrl::fromLocalFile(path)); };
        m_dialog->directoryChanged = [this](QString const& path) { Q_EMIT directoryEntered(QUrl::fromLocalFile(path)); };
        m_dialog->filterChanged = [this](int index) { Q_EMIT filterSelected(Filters().value(index)); };
    }

    PlatformSource& m_source;
    std::unique_ptr<FileDialogSource> m_dialog;
    bool m_isWaiting { false }; // to be shown
    QUrl m_directory;
    QUrl m_file;
    QString m_filter;
};

class Theme final : public QPlatformTheme {
public:
    explicit Theme(std::unique_ptr<PlatformSource> source)
        : m_source(std::move(source))
    {
        m_source->changed = [] { QWindowSystemInterface::handleThemeChange(); };
    }

    QPalette const* palette(Palette type) const override
    {
        switch (type) {
        case SystemPalette:
            return &m_source->Palette(PlatformSource::Colors::System);
        case ToolTipPalette:
            return &m_source->Palette(PlatformSource::Colors::ToolTip);
        case MenuPalette:
            return &m_source->Palette(PlatformSource::Colors::Menu);
        default:
            return nullptr; // same as the system palette
        }
    }

    QFont const* font(Font type) const override
    {
        using Letters = PlatformSource::Letters;
        switch (type) {
        case SystemFont:
        case TipLabelFont: // else Qt loses the settings that keep it sharp
            return &m_source->Font(Letters::System);
        case TitleBarFont:
        case MdiSubWindowTitleFont:
        case DockWidgetTitleFont:
            return &m_source->Font(Letters::Title);
        case MenuFont:
        case MenuBarFont:
        case MenuItemFont:
            return &m_source->Font(Letters::Menu);
        case FixedFont:
            return &m_source->Font(Letters::Fixed);
        default:
            return nullptr;
        }
    }

    // Qt's own implementation of tray icons over D-Bus. Null without a tray.
    QPlatformSystemTrayIcon* createPlatformSystemTrayIcon() const override
    {
        if (!m_generic)
            m_generic = std::make_unique<QGenericUnixTheme>();
        return m_generic->createPlatformSystemTrayIcon();
    }

    bool usePlatformNativeDialog(DialogType type) const override { return type == FileDialog && m_source->HasFileDialog(); }
    QPlatformDialogHelper* createPlatformDialogHelper(DialogType type) const override { return usePlatformNativeDialog(type) ? new FileDialogHelper(*m_source) : nullptr; }

    Qt::ColorScheme colorScheme() const override { return m_source->IsDark() ? Qt::ColorScheme::Dark : Qt::ColorScheme::Light; }

    QVariant themeHint(ThemeHint hint) const override
    {
        switch (hint) {
        case StyleNames:
            return m_source->StyleNames();
        case SystemIconThemeName:
            return m_source->IconTheme();
        case SystemIconFallbackThemeName:
            return QStringLiteral("Adwaita");
        case IconThemeSearchPaths:
            return m_source->IconPaths(QPlatformTheme::themeHint(hint).toStringList());
        case ToolBarIconSize:
            return 16;
        case DialogButtonBoxButtonsHaveIcons:
            return false;
        case MouseDoubleClickInterval:
            return m_source->DoubleClickTime();
        case CursorFlashTime:
            return m_source->CursorBlink();
        case UiEffects:
            return 0; // no fades or slides
        default:
            return QPlatformTheme::themeHint(hint);
        }
    }

private:
    std::unique_ptr<PlatformSource> m_source;
    mutable std::unique_ptr<QGenericUnixTheme> m_generic;
};

}

}

extern "C" {
__attribute__((visibility("default"))) char const* VitreQtVersion() { return QT_VERSION_STR; }
__attribute__((visibility("default"))) int VitreInterface() { return VITRE_QT_INTERFACE; }
__attribute__((visibility("default"))) QPlatformTheme* VitrePlatformTheme(std::unique_ptr<Vitre::PlatformSource>* source) { return new Vitre::Theme(std::move(*source)); }
}
