// SPDX-License-Identifier: BSD-2-Clause
#include "Tabs.h"

#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreShell/HumanSize.h>
#include <LibVitreShell/Launcher.h>
#include <LibVitreShell/Places.h>

#include <QHeaderView>
#include <QLocale>
#include <QPainter>
#include <QStorageInfo>
#include <QStyledItemDelegate>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace Vitre {

static constexpr int s_percentRole = Qt::UserRole;

namespace {

// How full a disk is, behind the text.
class UsageDelegate final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    void paint(QPainter* painter, QStyleOptionViewItem const& option, QModelIndex const& index) const override
    {
        auto const& theme = ThemeWatcher::Instance().Current();
        auto const area = option.rect.adjusted(2, 1, -2, -1);
        painter->fillRect(area, ToQColor(theme[ColorRole::ButtonShadow]));
        auto const inner = area.adjusted(1, 1, -1, -1);
        painter->fillRect(inner, ToQColor(theme[ColorRole::Window]));
        auto full = inner;
        full.setWidth(inner.width() * index.data(s_percentRole).toInt() / 100);
        QLinearGradient gradient(inner.topLeft(), inner.topRight());
        gradient.setColorAt(0, ToQColor(theme[ColorRole::ActiveTitle]));
        gradient.setColorAt(1, ToQColor(theme[ColorRole::GradientActiveTitle]));
        painter->fillRect(full, gradient);
        // The text changes its color where the bar ends.
        auto rest = inner;
        rest.setLeft(full.right() + 1);
        for (auto const& [part, color] : { std::pair { full, ColorRole::TitleText }, std::pair { rest, ColorRole::WindowText } }) {
            painter->save();
            painter->setClipRect(part);
            painter->setPen(ToQColor(theme[color]));
            painter->drawText(inner, Qt::AlignCenter, index.data().toString());
            painter->restore();
        }
    }
};

}

StorageTab::StorageTab()
    : m_list(new QTreeWidget)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 4, 4, 4);
    layout->addWidget(m_list);
    m_list->setHeaderLabels({ tr("Mount point"), tr("Size"), tr("Used"), tr("Available"), tr("File system"), tr("Device"), tr("Access") });
    m_list->setRootIsDecorated(false);
    m_list->setUniformRowHeights(true);
    m_list->setIconSize({ 16, 16 });
    m_list->setItemDelegateForColumn(1, new UsageDelegate(m_list));
    m_list->setColumnWidth(0, 120);
    m_list->setColumnWidth(1, 140);
    m_list->setColumnWidth(2, 70);
    m_list->setColumnWidth(3, 70);
    for (int column : { 2, 3 })
        m_list->headerItem()->setTextAlignment(column, Qt::AlignRight | Qt::AlignVCenter);
    connect(m_list, &QTreeWidget::itemActivated, this, [](QTreeWidgetItem* item) { Launcher().OpenFile(QFileInfo(item->text(0))); });
}

void StorageTab::Update()
{
    // Asking for a disk on the network can take forever.
    m_reader.Start([] { return QStorageInfo::mountedVolumes(); }, [this](QList<QStorageInfo> const& volumes) { Show(volumes); });
}

void StorageTab::Show(QList<QStorageInfo> const& volumes)
{
    auto const current = m_list->currentItem() ? m_list->currentItem()->text(0) : QString();
    m_list->clear();
    QLocale const locale;
    for (auto const& volume : volumes) {
        // Without the many that only exist in memory.
        if (!volume.isReady() || volume.bytesTotal() <= 0 || !volume.device().startsWith("/dev/"))
            continue;
        auto const used = volume.bytesTotal() - volume.bytesFree();
        int const percent = int(double(used) / double(volume.bytesTotal()) * 100);
        auto* item = new QTreeWidgetItem(m_list, { volume.rootPath(), tr("%1% of %2").arg(percent).arg(HumanSize(volume.bytesTotal())),
            HumanSize(used), HumanSize(volume.bytesAvailable()), QString::fromUtf8(volume.fileSystemType()),
            QString::fromUtf8(volume.device()), volume.isReadOnly() ? tr("Read-only") : tr("Read/Write") });
        item->setIcon(0, IconOfDisk(volume.rootPath()));
        item->setData(1, s_percentRole, percent);
        item->setTextAlignment(2, Qt::AlignRight | Qt::AlignVCenter);
        item->setTextAlignment(3, Qt::AlignRight | Qt::AlignVCenter);
        if (item->text(0) == current)
            m_list->setCurrentItem(item);
    }
}

}
