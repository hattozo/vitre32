// SPDX-License-Identifier: BSD-2-Clause
#include "MonitorPicture.h"
#include "Tabs.h"

#include <LibVitre32Core/XdgPaths.h>
#include <LibVitre32QtTheme/QtCanvas.h>
#include <LibVitre32QtTheme/ThemeWatcher.h>

#include <QAction>
#include <QBoxLayout>
#include <QColorDialog>
#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QPushButton>
#include <QStandardPaths>

namespace Vitre32 {

static QIcon Thumbnail(QString const& path)
{
    QPixmap const picture(path);
    if (picture.isNull())
        return QIcon::fromTheme(QStringLiteral("image-x-generic"));
    QPixmap icon(32, 32);
    icon.fill(Qt::transparent);
    QPainter painter(&icon);
    auto const small = picture.scaled(30, 30, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    QRect frame(QPoint(), small.size() + QSize(2, 2));
    frame.moveCenter(QPoint(16, 16));
    painter.fillRect(frame, Qt::black);
    painter.drawPixmap(frame.topLeft() + QPoint(1, 1), small);
    return icon;
}

BackgroundTab::BackgroundTab()
    : m_picture(new MonitorPicture)
    , m_wallpapers(new QListWidget)
    , m_mode(new QComboBox)
    , m_color(new QLineEdit)
{
    m_wallpapers->setViewMode(QListView::IconMode);
    m_wallpapers->setIconSize({ 32, 32 });
    m_wallpapers->setGridSize({ 76, 62 });
    m_wallpapers->setMovement(QListView::Static);
    m_wallpapers->setResizeMode(QListView::Adjust);
    m_wallpapers->setWordWrap(true);
    m_wallpapers->setAccessibleName(tr("Background picture"));
    auto* none = new QListWidgetItem(QIcon::fromTheme(QStringLiteral("vitre32-no-wallpaper")), tr("None"), m_wallpapers);
    none->setData(Qt::UserRole, QString());
    for (auto const& directory : XdgPaths::ResourceDirs()) {
        QDir const pictures(QString::fromStdString((directory / "Wallpapers").string()));
        for (auto const& file : pictures.entryInfoList({ QStringLiteral("*.png"), QStringLiteral("*.jpg"), QStringLiteral("*.jpeg"), QStringLiteral("*.webp") }, QDir::Files))
            Select(file.absoluteFilePath());
    }

    m_mode->addItem(tr("Tile"), QStringLiteral("Tiled"));
    m_mode->addItem(tr("Center"), QStringLiteral("Centered"));
    m_mode->addItem(tr("Stretch"), QStringLiteral("Stretched"));
    m_mode->addItem(tr("Fill"), QStringLiteral("Fill"));
    m_color->setFixedWidth(90);
    m_color->setAccessibleName(tr("Background color"));
    m_colorButton = m_color->addAction(QIcon(), QLineEdit::TrailingPosition);
    m_colorButton->setToolTip(tr("Choose a color"));
    auto* browse = new QPushButton(tr("&Browse..."));
    browse->setToolTip(tr("Select wallpaper from file system"));

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(8, 8, 8, 8);
    layout->addWidget(m_picture, 0, Qt::AlignHCenter);
    layout->addSpacing(14);
    layout->addWidget(new QLabel(tr("Select a background picture:")));
    auto* row = new QHBoxLayout;
    row->setSpacing(8);
    row->addWidget(m_wallpapers, 1);
    auto* column = new QVBoxLayout;
    column->addWidget(browse);
    column->addStretch(1);
    column->addWidget(new QLabel(tr("Mode:")));
    column->addWidget(m_mode);
    column->addStretch(1);
    column->addWidget(new QLabel(tr("Color:")));
    column->addWidget(m_color);
    row->addLayout(column);
    layout->addLayout(row, 1);

    connect(browse, &QPushButton::clicked, this, &BackgroundTab::Browse);
    connect(m_wallpapers, &QListWidget::currentItemChanged, this, [this](QListWidgetItem* item) {
        if (!item)
            return;
        m_picture->SetWallpaper(item->data(Qt::UserRole).toString());
        Q_EMIT Modified();
    });
    connect(m_mode, &QComboBox::activated, this, [this] {
        m_picture->SetMode(m_mode->currentData().toString());
        Q_EMIT Modified();
    });
    auto const chosen = [this](QColor const& color) {
        if (!color.isValid())
            return;
        SetColor(color);
        m_colorChanged = true;
        Q_EMIT Modified();
    };
    connect(m_color, &QLineEdit::editingFinished, this, [this, chosen] {
        auto const color = QColor::fromString(m_color->text());
        if (!color.isValid())
            SetColor(m_picture->Color());
        else if (color != m_picture->Color())
            chosen(color);
    });
    connect(m_colorButton, &QAction::triggered, this, [this, chosen] { chosen(QColorDialog::getColor(m_picture->Color(), this, tr("Select Desktop Color"))); });
}

void BackgroundTab::Select(QString const& path)
{
    for (int i = 0; i < m_wallpapers->count(); ++i) {
        if (m_wallpapers->item(i)->data(Qt::UserRole).toString() == path) {
            m_wallpapers->setCurrentRow(i);
            return;
        }
    }
    auto* item = new QListWidgetItem(Thumbnail(path), QFileInfo(path).completeBaseName(), m_wallpapers);
    item->setData(Qt::UserRole, path);
    item->setToolTip(path);
    m_wallpapers->setCurrentItem(item);
}

void BackgroundTab::SetColor(QColor const& color)
{
    m_picture->SetColor(color);
    m_color->setText(color.name());
    QPixmap swatch(16, 16);
    swatch.fill(Qt::black);
    QPainter(&swatch).fillRect(1, 1, 14, 14, color);
    m_colorButton->setIcon(swatch);
}

void BackgroundTab::Browse()
{
    auto const current = m_picture->Wallpaper();
    auto const start = current.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::PicturesLocation) : current;
    auto const path = QFileDialog::getOpenFileName(this, tr("Select Wallpaper"), start, tr("Pictures (*.png *.jpg *.jpeg *.bmp *.gif *.svg *.webp)"));
    if (!path.isEmpty())
        Select(path);
}

void BackgroundTab::Load(ConfigFile const& settings)
{
    QSignalBlocker const blocker(this);
    auto const path = QString::fromStdString(settings.Get("Desktop", "Wallpaper").value_or(""));
    Select(path);
    m_picture->SetWallpaper(path);
    int const mode = m_mode->findData(QString::fromStdString(settings.Get("Desktop", "WallpaperMode").value_or("Fill")));
    m_mode->setCurrentIndex(mode < 0 ? 3 : mode);
    m_picture->SetMode(m_mode->currentData().toString());
    auto const color = QColor::fromString(QString::fromStdString(settings.Get("Desktop", "Color").value_or("")));
    SetColor(color.isValid() ? color : ToQColor(ThemeWatcher::Instance().Current()[ColorRole::DesktopBackground]));
    m_colorChanged = false;
}

void BackgroundTab::Save(ConfigFile& settings)
{
    if (m_picture->Wallpaper().isEmpty())
        settings.Remove("Desktop", "Wallpaper");
    else
        settings.Set("Desktop", "Wallpaper", m_picture->Wallpaper().toStdString());
    settings.Set("Desktop", "WallpaperMode", m_mode->currentData().toString().toStdString());
    if (m_colorChanged)
        settings.Set("Desktop", "Color", m_picture->Color().name().toStdString());
}

}
