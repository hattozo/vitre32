// SPDX-License-Identifier: BSD-2-Clause
// The plugin that Qt loads. What needs private headers of Qt is in LibVitreQtParts/PlatformTheme.cpp,
// except for the class of the plugin itself, which is small and has always been the same.
#include "FileDialogSource.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtParts/QtParts.h>
#include <LibVitreQtTheme/LanguageTexts.h>
#include <LibVitreQtTheme/QtTheme.h>
#include <LibVitreQtTheme/ThemeWatcher.h>

#include <QApplication>
#include <QIcon>
#include <qpa/qplatformthemeplugin.h>

#include <memory>

namespace Vitre {

class OwnPlatformSource final : public QObject, public PlatformSource {
    Q_OBJECT
public:
    OwnPlatformSource()
    {
        InstallLanguage();
        auto& watcher = ThemeWatcher::Instance();
        watcher.SetHasPlatformTheme(true);
        Load();
        connect(&watcher, &ThemeWatcher::Changed, this, [this] {
            Load();
            if (changed)
                changed();
        });
        watcher.Start();
    }

    ~OwnPlatformSource() override { ThemeWatcher::Instance().SetHasPlatformTheme(false); }

    QPalette const& Palette(Colors colors) const override { return colors == Colors::ToolTip ? m_toolTipPalette : colors == Colors::Menu ? m_menuPalette : m_palette; }
    QFont const& Font(Letters letters) const override
    {
        switch (letters) {
        case Letters::Title:
            return *m_titleFont;
        case Letters::Menu:
            return *m_menuFont;
        case Letters::Fixed:
            return *m_fixedFont;
        case Letters::System:
            break;
        }
        return *m_font;
    }
    bool IsDark() const override { return ThemeWatcher::Instance().Current().IsDark(); }
    QStringList StyleNames() const override { return { QStringLiteral("vitre32"), QStringLiteral("windows") }; }
    QString IconTheme() const override { return QString::fromStdString(XdgPaths::IconTheme()); }
    QStringList IconPaths(QStringList const& usual) const override
    {
        auto paths = usual;
        for (auto const& dir : XdgPaths::ResourceDirs())
            paths << QString::fromStdString((dir / "Icons").string());
        for (auto const& dir : XdgPaths::DataDirs())
            paths << QString::fromStdString((dir / "icons").string());
        paths.prepend(QString::fromStdString((XdgPaths::DataHome() / "icons").string()));
        paths.removeDuplicates();
        // A newer import has icons for newer programs, but only becomes the theme with the
        // next session. Until then, it is asked last.
        auto const theme = XdgPaths::IconTheme();
        auto const prepared = XdgPaths::DataHome() / "Vitre32/NextImport" / XdgPaths::Edition() / "Icons" / theme;
        QIcon::setFallbackSearchPaths({ QString::fromStdString((prepared / "48x48").string()), QString::fromStdString((prepared / "32x32").string()) });
        return paths;
    }
    int DoubleClickTime() const override { return m_doubleClickTime; }
    int CursorBlink() const override { return m_cursorBlink; }
    // Programs without Qt Widgets can't have it.
    bool HasFileDialog() const override { return qobject_cast<QApplication*>(qApp); }
    std::unique_ptr<FileDialogSource> MakeFileDialog(FileDialogRequest const& request) override { return MakeOwnFileDialog(request); }

private:
    void Load()
    {
        auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
        m_doubleClickTime = settings.GetInt("Mouse", "DoubleClickTime").value_or(500);
        m_cursorBlink = settings.GetInt("Keyboard", "CursorBlink").value_or(1060);
        auto const& theme = ThemeWatcher::Instance().Current();
        m_palette = MakePalette(theme);
        m_toolTipPalette = MakeToolTipPalette(theme);
        m_menuPalette = MakeMenuPalette(theme);
        m_font = std::make_unique<QFont>(LoadFont(FontKind::System));
        m_titleFont = std::make_unique<QFont>(LoadFont(FontKind::Title));
        m_menuFont = std::make_unique<QFont>(LoadFont(FontKind::Menu));
        m_fixedFont = std::make_unique<QFont>(LoadFont(FontKind::Fixed));
    }

    int m_doubleClickTime { 500 };
    int m_cursorBlink { 1060 }; // milliseconds, 0 for never
    QPalette m_palette;
    QPalette m_toolTipPalette;
    QPalette m_menuPalette;
    // Pointers, because an empty QFont asks for the application's font. Qt would
    // then settle on one before this theme can provide it.
    std::unique_ptr<QFont> m_font;
    std::unique_ptr<QFont> m_titleFont;
    std::unique_ptr<QFont> m_menuFont;
    std::unique_ptr<QFont> m_fixedFont;
};

class PlatformThemePlugin final : public QPlatformThemePlugin {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID QPlatformThemeFactoryInterface_iid FILE "Vitre32.json")
public:
    QPlatformTheme* create(QString const& key, QStringList const&) override
    {
        if (key.compare(QLatin1String("vitre32"), Qt::CaseInsensitive) != 0)
            return nullptr;
        // Without one that fits this Qt, the program has Qt's own look, but it runs.
        auto* make = reinterpret_cast<QPlatformTheme* (*)(std::unique_ptr<PlatformSource>*)>(QtParts::Find(QtParts::PlatformTheme, "VitrePlatformTheme"));
        if (!make)
            return nullptr;
        std::unique_ptr<PlatformSource> source = std::make_unique<OwnPlatformSource>();
        return make(&source);
    }
};

}

#include "VitrePlatformTheme.moc"
