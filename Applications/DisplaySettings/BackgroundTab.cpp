// SPDX-License-Identifier: BSD-2-Clause
#include "MonitorPicture.h"
#include "Tabs.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>

#include <QBoxLayout>
#include <QColorDialog>
#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QLabel>
#include <QListWidget>
#include <QCoreApplication>
#include <QProcess>
#include <QPushButton>
#include <QStandardPaths>

namespace Vitre {

BackgroundTab::BackgroundTab()
    : m_picture(new MonitorPicture)
    , m_wallpapers(new QListWidget)
    , m_mode(new QComboBox)
    , m_color(new QPushButton(tr("&Color...")))
{
    m_wallpapers->setIconSize({ 16, 16 });
    m_wallpapers->setUniformItemSizes(true);
    m_wallpapers->setAccessibleName(tr("Background picture"));
    auto* none = new QListWidgetItem(QIcon::fromTheme(QStringLiteral("no-wallpaper"), QIcon::fromTheme(QStringLiteral("process-stop"))), tr("(None)"), m_wallpapers);
    none->setData(Qt::UserRole, QString());
    for (auto const& directory : XdgPaths::ResourceDirs()) {
        QDir const pictures(QString::fromStdString((directory / "Wallpapers").string()));
        for (auto const& file : pictures.entryInfoList({ QStringLiteral("*.png"), QStringLiteral("*.jpg"), QStringLiteral("*.jpeg"), QStringLiteral("*.webp") }, QDir::Files))
            Select(file.absoluteFilePath());
    }

    m_mode->addItem(tr("Center"), QStringLiteral("Centered"));
    m_mode->addItem(tr("Tile"), QStringLiteral("Tiled"));
    m_mode->addItem(tr("Stretch"), QStringLiteral("Stretched"));
    m_mode->addItem(tr("Fill"), QStringLiteral("Fill"));
    m_color->setToolTip(tr("The color of the desktop, where no picture covers it"));
    auto* browse = new QPushButton(tr("&Browse..."));
    browse->setToolTip(tr("Select wallpaper from file system"));
    for (auto* button : { browse, m_color })
        button->setFixedSize(75, 23);
    m_mode->setFixedWidth(75);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(14, 13, 12, 14);
    layout->setSpacing(0);
    layout->addWidget(m_picture, 0, Qt::AlignHCenter);
    layout->addSpacing(29);
    auto* label = new QLabel(XdgPaths::Edition() == "XP" ? tr("Bac&kground:") : tr("&Select a background picture as Wallpaper:"));
    label->setBuddy(m_wallpapers);
    layout->addWidget(label);
    layout->addSpacing(3);
    auto* row = new QHBoxLayout;
    row->setSpacing(10);
    row->addWidget(m_wallpapers, 1);
    auto* column = new QVBoxLayout;
    column->setSpacing(0);
    column->addSpacing(1);
    column->addWidget(browse);
    column->addSpacing(14);
    auto* mode = new QLabel(XdgPaths::Edition() == "XP" ? tr("&Position:") : tr("&Picture Display:"));
    mode->setBuddy(m_mode);
    column->addWidget(mode);
    column->addSpacing(3);
    column->addWidget(m_mode);
    column->addStretch(1);
    column->addWidget(m_color);
    column->addSpacing(1);
    row->addLayout(column);
    layout->addLayout(row, 1);
    if (XdgPaths::Edition() == "XP") {
        auto* icons = new QPushButton(tr("Customize &Desktop..."));
        icons->setFixedSize(129, 23);
        connect(icons, &QPushButton::clicked, this, [] { QProcess::startDetached(QCoreApplication::applicationDirPath() + QStringLiteral("/Applets"), { QStringLiteral("desktop") }); });
        layout->addSpacing(8);
        layout->addWidget(icons, 0, Qt::AlignLeft);
    }

    connect(browse, &QPushButton::clicked, this, &BackgroundTab::Browse);
    connect(m_wallpapers, &QListWidget::currentItemChanged, this, [this](QListWidgetItem* item) {
        if (!item)
            return;
        m_picture->SetWallpaper(item->data(Qt::UserRole).toString());
        m_mode->setEnabled(!m_picture->Wallpaper().isEmpty());
        Q_EMIT Modified();
    });
    connect(m_mode, &QComboBox::activated, this, [this] {
        m_picture->SetMode(m_mode->currentData().toString());
        Q_EMIT Modified();
    });
    connect(m_color, &QPushButton::clicked, this, [this] {
        auto const color = QColorDialog::getColor(m_picture->Color(), this, tr("Desktop Color"));
        if (!color.isValid())
            return;
        SetColor(color);
        m_colorChanged = true;
        Q_EMIT Modified();
    });
}

void BackgroundTab::Select(QString const& path)
{
    for (int i = 0; i < m_wallpapers->count(); ++i) {
        if (m_wallpapers->item(i)->data(Qt::UserRole).toString() == path) {
            m_wallpapers->setCurrentRow(i);
            return;
        }
    }
    auto* item = new QListWidgetItem(QIcon::fromTheme(QStringLiteral("image-x-generic")), QFileInfo(path).completeBaseName(), m_wallpapers);
    item->setData(Qt::UserRole, path);
    item->setToolTip(path);
    m_wallpapers->setCurrentItem(item);
}

void BackgroundTab::SetColor(QColor const& color) { m_picture->SetColor(color); }

void BackgroundTab::Browse()
{
    auto const current = m_picture->Wallpaper();
    auto const start = current.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::PicturesLocation) : current;
    auto const path = QFileDialog::getOpenFileName(this, tr("Select Wallpaper"), start, tr("Pictures (*.png *.jpg *.jpeg *.bmp *.gif *.svg *.webp)"));
    if (!path.isEmpty())
        Select(path);
}

QString BackgroundTab::Wallpaper() const { return m_picture->Wallpaper(); }
QString BackgroundTab::Mode() const { return m_mode->currentData().toString(); }

void BackgroundTab::Choose(QString const& wallpaper, QString const& mode)
{
    Select(wallpaper);
    if (int const index = m_mode->findData(mode); index >= 0)
        m_mode->setCurrentIndex(index);
    m_picture->SetMode(Mode());
    Q_EMIT Modified();
}

void BackgroundTab::Load(ConfigFile const& settings)
{
    QSignalBlocker const blocker(this);
    auto const path = QString::fromStdString(XdgPaths::Wallpaper());
    Select(path);
    m_picture->SetWallpaper(path);
    m_mode->setEnabled(!path.isEmpty());
    int const mode = m_mode->findData(QString::fromStdString(settings.Get("Desktop", "WallpaperMode").value_or("Fill")));
    m_mode->setCurrentIndex(mode < 0 ? 3 : mode);
    m_picture->SetMode(m_mode->currentData().toString());
    auto const color = QColor::fromString(QString::fromStdString(settings.Get("Desktop", "Color").value_or("")));
    SetColor(color.isValid() ? color : ToQColor(ThemeWatcher::Instance().Current()[ColorRole::Background]));
    m_colorChanged = false;
}

void BackgroundTab::Save(ConfigFile& settings)
{
    if (m_picture->Wallpaper().isEmpty())
        if (XdgPaths::Edition() == "XP")
            settings.Set("Desktop", "Wallpaper", ""); // none, not even its own
        else
            settings.Remove("Desktop", "Wallpaper");
    else
        settings.Set("Desktop", "Wallpaper", m_picture->Wallpaper().toStdString());
    settings.Set("Desktop", "WallpaperMode", m_mode->currentData().toString().toStdString());
    if (m_colorChanged)
        settings.Set("Desktop", "Color", m_picture->Color().name().toStdString());
}

}
