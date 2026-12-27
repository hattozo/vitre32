// SPDX-License-Identifier: BSD-2-Clause
#include "FileDialogHelper.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/QtTheme.h>
#include <LibVitreQtTheme/ThemeWatcher.h>

#include <QIcon>
#include <QVariant>
#include <qpa/qplatformtheme.h>
#include <qpa/qplatformthemeplugin.h>
#include <qpa/qplatformsystemtrayicon.h>
#include <qpa/qwindowsysteminterface.h>
#include <QtGui/private/qgenericunixtheme_p.h>

#include <memory>

namespace Vitre {

class PlatformTheme final : public QObject, public QPlatformTheme {
    Q_OBJECT
public:
    PlatformTheme()
    {
        auto& watcher = ThemeWatcher::Instance();
        watcher.SetHasPlatformTheme(true);
        Load();
        connect(&watcher, &ThemeWatcher::Changed, this, [this] {
            Load();
            QWindowSystemInterface::handleThemeChange();
        });
        watcher.Start();
    }

    ~PlatformTheme() override { ThemeWatcher::Instance().SetHasPlatformTheme(false); }

    QPalette const* palette(Palette type) const override
    {
        switch (type) {
        case SystemPalette:
            return &m_palette;
        case ToolTipPalette:
            return &m_toolTipPalette;
        case MenuPalette:
            return &m_menuPalette;
        default:
            return nullptr; // same as the system palette
        }
    }

    QFont const* font(Font type) const override
    {
        switch (type) {
        case SystemFont:
        case TipLabelFont: // else Qt loses the settings that keep it sharp
            return m_font.get();
        case TitleBarFont:
        case MdiSubWindowTitleFont:
        case DockWidgetTitleFont:
            return m_titleFont.get();
        case MenuFont:
        case MenuBarFont:
        case MenuItemFont:
            return m_menuFont.get();
        case FixedFont:
            return m_fixedFont.get();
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

    bool usePlatformNativeDialog(DialogType type) const override { return type == FileDialog && FileDialogHelper::IsPossible(); }
    QPlatformDialogHelper* createPlatformDialogHelper(DialogType type) const override
    {
        return usePlatformNativeDialog(type) ? new FileDialogHelper : nullptr;
    }

    Qt::ColorScheme colorScheme() const override
    {
        return ThemeWatcher::Instance().Current().IsDark() ? Qt::ColorScheme::Dark : Qt::ColorScheme::Light;
    }

    QVariant themeHint(ThemeHint hint) const override
    {
        switch (hint) {
        case StyleNames:
            return QStringList { QStringLiteral("vitre32"), QStringLiteral("windows") };
        case SystemIconThemeName:
            return QString::fromStdString(XdgPaths::IconTheme());
        case SystemIconFallbackThemeName:
            return QStringLiteral("Adwaita");
        case IconThemeSearchPaths: {
            auto paths = QPlatformTheme::themeHint(hint).toStringList();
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
        case ToolBarIconSize:
            return 16;
        case DialogButtonBoxButtonsHaveIcons:
            return false;
        case MouseDoubleClickInterval:
            return m_doubleClickTime;
        case CursorFlashTime:
            return m_cursorBlink;
        case UiEffects:
            return 0; // no fades or slides
        default:
            return QPlatformTheme::themeHint(hint);
        }
    }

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
    mutable std::unique_ptr<QGenericUnixTheme> m_generic;
};

class PlatformThemePlugin final : public QPlatformThemePlugin {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID QPlatformThemeFactoryInterface_iid FILE "Vitre32.json")
public:
    QPlatformTheme* create(QString const& key, QStringList const&) override
    {
        return key.compare(QLatin1String("vitre32"), Qt::CaseInsensitive) == 0 ? new PlatformTheme : nullptr;
    }
};

}

#include "VitrePlatformTheme.moc"
