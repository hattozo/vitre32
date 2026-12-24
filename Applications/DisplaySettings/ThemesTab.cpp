// SPDX-License-Identifier: BSD-2-Clause
#include "Tabs.h"
#include "ThemePreview.h"

#include <LibVitre32Core/XdgPaths.h>
#include <LibVitre32QtTheme/QtCanvas.h>
#include <LibVitre32QtTheme/QtTheme.h>
#include <LibVitre32QtTheme/ThemeWatcher.h>
#include <LibVitre32QtTheme/WindowPainter.h>

#include <QBoxLayout>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QGroupBox>
#include <QLabel>
#include <QPainter>

#include <map>

namespace Vitre32 {

ThemePreview::ThemePreview()
{
    setFixedSize(306, 201);
    setFrameStyle(int(QFrame::StyledPanel) | int(QFrame::Sunken));
}

void ThemePreview::Show(Theme const& theme)
{
    m_theme = theme;
    update();
}

void ThemePreview::paintEvent(QPaintEvent* event)
{
    {
        QPainter painter(this);
        auto const inner = contentsRect();
        painter.setClipRect(inner);
        painter.fillRect(inner, ToQColor(m_theme[ColorRole::DesktopBackground]));
        auto const font = LoadFont(FontKind::Title);
        auto const icon = QIcon::fromTheme(QStringLiteral("application-x-executable"));
        QSize const size(254, 97);
        QPoint const active(inner.x() + 26, inner.y() + 66);
        DrawWindow(painter, active - QPoint(8, 32), size, m_theme, WindowState::Inactive, tr("Inactive Window"), icon, font, 3);
        DrawWindow(painter, active, size, m_theme, WindowState::Active, tr("Active Window"), icon, font, 3);
        auto const alert = DrawWindow(painter, active + QPoint(50, 30), QSize(154, 37), m_theme, WindowState::Highlighted, tr("Alert"), icon, font, 1);
        QRect button(0, 0, 32, 16);
        button.moveCenter(alert.center());
        QtCanvas canvas(painter);
        BevelPainter::DrawButton(canvas, FromQRect(button), m_theme, ButtonStyle::Normal, {});
        painter.setFont(LoadFont(FontKind::System));
        painter.setPen(ToQColor(m_theme[ColorRole::ButtonText]));
        painter.drawText(button, Qt::AlignCenter, tr("Ok"));
    }
    QFrame::paintEvent(event);
}

static std::map<QString, QString> FilesIn(char const* directory)
{
    std::map<QString, QString> files; // name to path; the user's own come first
    for (auto const& resources : XdgPaths::ResourceDirs()) {
        for (auto const& file : QDir(QString::fromStdString((resources / directory).string())).entryInfoList({ QStringLiteral("*.ini") }, QDir::Files))
            files.emplace(file.completeBaseName(), file.absoluteFilePath());
    }
    return files;
}

ThemesTab::ThemesTab(BackgroundTab const& background)
    : m_background(background)
    , m_preview(new ThemePreview)
    , m_themes(new QComboBox)
    , m_customScheme(new QCheckBox(tr("&Use a custom color scheme")))
    , m_schemes(new QComboBox)
{
    m_themes->setAccessibleName(tr("Theme"));
    m_schemes->setAccessibleName(tr("Color scheme"));
    std::map<QString, QString> shown;
    for (auto const& [name, path] : FilesIn("Themes")) {
        if (auto const theme = Theme::Load(path.toStdString()))
            shown.emplace(QString::fromStdString(theme->Name()), name);
    }
    for (auto const& [title, name] : shown)
        m_themes->addItem(title, name);
    for (auto const& [name, path] : FilesIn("ColorSchemes"))
        m_schemes->addItem(name);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(8, 8, 8, 8);
    auto* window = new QGroupBox(tr("Window theme"));
    auto* column = new QVBoxLayout(window);
    column->addWidget(m_preview, 0, Qt::AlignHCenter);
    column->addSpacing(10);
    auto* row = new QHBoxLayout;
    row->addWidget(new QLabel(tr("Theme:")), 1);
    row->addWidget(m_themes, 3);
    column->addLayout(row);
    layout->addWidget(window);
    auto* colors = new QGroupBox(tr("Color scheme"));
    colors->setToolTip(tr("The colors of the Terminal"));
    auto* second = new QVBoxLayout(colors);
    second->addWidget(m_customScheme);
    second->addWidget(m_schemes);
    layout->addWidget(colors);
    layout->addStretch(1);

    connect(m_themes, &QComboBox::currentIndexChanged, this, [this] {
        if (auto const path = XdgPaths::FindResource("Themes/" + m_themes->currentData().toString().toStdString() + ".ini")) {
            auto const theme = Theme::Load(*path).value_or(Theme {});
            m_preview->Show(theme);
            if (!m_customScheme->isChecked())
                m_schemes->setCurrentText(QString::fromStdString(theme.ColorScheme()));
        }
    });
    connect(m_themes, &QComboBox::activated, this, &SettingsTab::Modified);
    connect(m_schemes, &QComboBox::activated, this, &SettingsTab::Modified);
    connect(m_customScheme, &QCheckBox::toggled, m_schemes, &QWidget::setEnabled);
    connect(m_customScheme, &QCheckBox::clicked, this, &SettingsTab::Modified);
    m_schemes->setEnabled(false);
}

void ThemesTab::Load(ConfigFile const& settings)
{
    m_active = QString::fromStdString(Theme::ActivePath().stem().string());
    auto const scheme = settings.Get("Theme", "ColorScheme");
    m_customScheme->setChecked(scheme.has_value());
    m_themes->setCurrentIndex(m_themes->findData(m_active));
    auto const& theme = ThemeWatcher::Instance().Current();
    m_preview->Show(theme);
    m_schemes->setCurrentText(QString::fromStdString(scheme.value_or(theme.ColorScheme())));
}

void ThemesTab::Save(ConfigFile& settings)
{
    if (auto const name = m_themes->currentData().toString(); !name.isEmpty() && name != m_active) {
        settings.Set("Theme", "Name", name.toStdString());
        // A new theme brings its own color, unless one was chosen with it.
        if (!m_background.HasNewColor())
            settings.Remove("Desktop", "Color");
    }
    if (m_customScheme->isChecked())
        settings.Set("Theme", "ColorScheme", m_schemes->currentText().toStdString());
    else
        settings.Remove("Theme", "ColorScheme");
}

}
