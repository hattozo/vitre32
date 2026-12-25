// SPDX-License-Identifier: BSD-2-Clause
#include "DeviceWindow.h"
#include "DeviceDialog.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/Banner.h>
#include <LibVitreShell/HardwareWatcher.h>
#include <LibVitreShell/HelpMenu.h>
#include <LibVitreShell/RootDialog.h>

#include <QActionGroup>
#include <QApplication>
#include <QBitmap>
#include <QHeaderView>
#include <QLabel>
#include <QMenuBar>
#include <QMessageBox>
#include <QPainter>
#include <QPointer>
#include <QSysInfo>
#include <QStatusBar>
#include <QStyledItemDelegate>
#include <QToolBar>
#include <QTreeWidget>

#include <algorithm>
#include <functional>
#include <thread>

namespace Vitre {

static constexpr int s_deviceRole = Qt::UserRole;     // its path
static constexpr int s_keyRole = Qt::UserRole + 1;    // what stays open

// Only the name is marked, and not the rest of the line.
class NameDelegate final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    void paint(QPainter* painter, QStyleOptionViewItem const& option, QModelIndex const& index) const override
    {
        auto copy = option;
        copy.rect.setWidth(std::min(option.rect.width(), sizeHint(option, index).width()));
        QStyledItemDelegate::paint(painter, copy, index);
    }
};

static QIcon ThemeIcon(char const* name)
{
    // Without an ISO, there are only the usual ones.
    static QHash<QString, QString> const others {
        { "device-computer", "computer" }, { "device-disk", "drive-harddisk" }, { "device-monitor", "video-display" }, { "device-optical", "drive-optical" }, { "device-keyboard", "input-keyboard" },
        { "device-mouse", "input-mouse" }, { "device-network", "network-workgroup" }, { "device-printer", "printer" }, { "device-sound", "audio-volume-high" }, { "device-unknown", "dialog-question" }
    };
    auto const text = QString::fromLatin1(name);
    return QIcon::fromTheme(text, QIcon::fromTheme(others.value(text), QIcon::fromTheme(QStringLiteral("computer"))));
}

QIcon IconOf(Device const& device)
{
    auto const icon = ThemeIcon(IconOf(device.kind));
    if (!device.isDisabled && !device.HasProblem())
        return icon;
    QIcon marked;
    for (int const size : { 16, 32 }) {
        auto pixmap = icon.pixmap(size, size);
        QPainter painter(&pixmap);
        int const part = size / 2;
        ThemeIcon(device.isDisabled ? "device-disabled" : "device-problem").paint(&painter, QRect(0, size - part - 1, part + 2, part + 2));
        painter.end();
        marked.addPixmap(pixmap);
    }
    return marked;
}

bool ChangeDevice(QWidget* parent, Device const& device, bool enable)
{
    if (!enable) {
        auto text = DeviceWindow::tr("Disabling this device will cause it to stop functioning until you enable it, or until the computer starts again.\n\nDo you really want to disable %1?").arg(device.name);
        if (device.kind == DeviceClass::HumanInterface)
            text += DeviceWindow::tr("\n\nIf this is your only keyboard or mouse, you will have to plug it in again.");
        if (QMessageBox::warning(parent, device.name, text, QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
            return false;
    }
    return RootDialog::Run(parent, DeviceWindow::tr("Device Manager"), enable ? DeviceWindow::tr("enable this device") : DeviceWindow::tr("disable this device"), CommandToEnable(device, enable));
}

DeviceWindow::DeviceWindow()
    : m_tree(new QTreeWidget)
{
    setWindowTitle(tr("Device Manager"));
    setWindowIcon(QIcon::fromTheme(QStringLiteral("device-manager"), QIcon::fromTheme(QStringLiteral("computer"))));
    m_tree->setHeaderHidden(true);
    m_tree->setItemDelegate(new NameDelegate(m_tree));
    m_tree->setAccessibleName(tr("Devices"));
    m_tree->setIconSize({ 16, 16 });
    m_tree->setIndentation(19);
    m_tree->setContextMenuPolicy(Qt::CustomContextMenu);
    m_tree->setExpandsOnDoubleClick(true);
    setCentralWidget(m_tree);
    resize(632, 446);
    CreateMenus();
    statusBar()->addWidget(new QLabel, 6);
    statusBar()->addWidget(new QLabel, 2);
    statusBar()->addWidget(new QLabel, 1);
    connect(m_tree, &QTreeWidget::itemSelectionChanged, this, &DeviceWindow::Update);
    connect(m_tree, &QTreeWidget::itemActivated, this, [this] {
        if (Selected())
            ShowProperties();
    });
    connect(m_tree, &QWidget::customContextMenuRequested, this, &DeviceWindow::ShowMenu);
    Scan(true);
    // Something may be plugged in.
    connect(new HardwareWatcher(this), &HardwareWatcher::Changed, this, [this] { Scan(false); });
}

void DeviceWindow::CreateMenus()
{
    bool const isOld = XdgPaths::Edition() == "2000";
    auto const strip = [] {
        auto picture = ImportedBitmap("DeviceButtons");
        if (!picture.isNull())
            picture.setMask(picture.createMaskFromColor(QColor(255, 0, 255)));
        return picture;
    }();
    auto const icon = [&strip](int number, char const* fallback) { return strip.isNull() ? QIcon::fromTheme(QLatin1String(fallback)) : QIcon(strip.copy(number * 16, 0, 16, 16)); };
    m_scan = new QAction(icon(0, "view-refresh"), tr("Sc&an for hardware changes"), this);
    m_enable = new QAction(icon(1, "dialog-ok"), tr("&Enable"), this);
    m_disable = new QAction(icon(3, "process-stop"), tr("&Disable"), this);
    m_properties = new QAction(QIcon::fromTheme(QStringLiteral("document-properties")), tr("P&roperties"), this);
    m_scan->setStatusTip(tr("Looks for devices that were plugged in or taken out."));
    m_enable->setStatusTip(tr("Enables the selected device."));
    m_disable->setStatusTip(tr("Disables the selected device."));
    m_properties->setStatusTip(tr("Opens the properties of the selected device."));
    connect(m_scan, &QAction::triggered, this, [this] { Scan(true); });
    connect(m_enable, &QAction::triggered, this, [this] { SetEnabled(true); });
    connect(m_disable, &QAction::triggered, this, [this] { SetEnabled(false); });
    connect(m_properties, &QAction::triggered, this, &DeviceWindow::ShowProperties);

    if (!isOld)
        menuBar()->addMenu(tr("&File"))->addAction(tr("E&xit"), this, &QWidget::close);
    auto* action = menuBar()->addMenu(tr("&Action"));
    action->addAction(m_enable);
    action->addAction(m_disable);
    action->addSeparator();
    action->addAction(m_scan);
    action->addSeparator();
    action->addAction(m_properties);
    auto* view = menuBar()->addMenu(tr("&View"));
    auto* views = new QActionGroup(this);
    for (auto const& [text, value] : { std::pair { tr("D&evices by type"), View::ByType }, { tr("De&vices by connection"), View::ByConnection }, { tr("&Resources by type"), View::Resources } }) {
        auto* each = view->addAction(text, this, [this, value] {
            m_view = value;
            Fill();
        });
        each->setCheckable(true);
        each->setChecked(value == m_view);
        views->addAction(each);
    }
    view->addSeparator();
    auto* hidden = view->addAction(tr("Sho&w hidden devices"));
    hidden->setCheckable(true);
    connect(hidden, &QAction::toggled, this, [this](bool on) {
        m_showsHidden = on;
        Fill();
    });
    if (!isOld)
        AddHelpMenu(*this, tr("Device Manager"));

    auto* bar = addToolBar(tr("Buttons"));
    bar->setMovable(false);
    bar->setIconSize({ 16, 16 });
    bar->addAction(m_properties);
    bar->addSeparator();
    bar->addAction(m_scan);
    bar->addSeparator();
    bar->addAction(m_enable);
    bar->addAction(m_disable);
    setContextMenuPolicy(Qt::NoContextMenu);
}

// In the background, as some devices take their time to answer.
void DeviceWindow::Scan(bool always)
{
    if (m_isReading)
        return;
    m_isReading = true;
    if (always)
        setCursor(Qt::BusyCursor);
    std::thread([self = QPointer<DeviceWindow>(this), always] {
        auto devices = ReadDevices();
        QMetaObject::invokeMethod(qApp, [self, always, devices = std::move(devices)]() mutable {
            if (!self)
                return;
            self->m_isReading = false;
            self->unsetCursor();
            if (!always && devices == self->m_devices)
                return;
            self->m_devices = std::move(devices);
            self->Fill();
        });
    }).detach();
}

QTreeWidgetItem* DeviceWindow::Add(QTreeWidgetItem* parent, Device const& device)
{
    auto* item = new QTreeWidgetItem(parent, { device.name });
    item->setIcon(0, IconOf(device));
    item->setData(0, s_deviceRole, device.path);
    item->setData(0, s_keyRole, device.path);
    return item;
}

void DeviceWindow::Fill()
{
    // What was open and selected stays so.
    QSet<QString> open;
    QString selected;
    std::function<void(QTreeWidgetItem*)> const remember = [&](QTreeWidgetItem* item) {
        if (item->isExpanded())
            open << item->data(0, s_keyRole).toString();
        if (item->isSelected())
            selected = item->data(0, s_keyRole).toString();
        for (int i = 0; i < item->childCount(); ++i)
            remember(item->child(i));
    };
    for (int i = 0; i < m_tree->topLevelItemCount(); ++i)
        remember(m_tree->topLevelItem(i));
    bool const isFirst = m_tree->topLevelItemCount() == 0;
    m_tree->clear();

    auto* root = new QTreeWidgetItem(m_tree, { QSysInfo::machineHostName().toUpper() });
    root->setIcon(0, windowIcon());
    root->setData(0, s_keyRole, QStringLiteral("root"));
    auto const isShown = [this](Device const& device) { return m_showsHidden || !device.isHidden; };
    auto const sorted = [&](QList<int> list) {
        std::stable_sort(list.begin(), list.end(), [this](int a, int b) { return m_devices[a].name.localeAwareCompare(m_devices[b].name) < 0; });
        return list;
    };
    if (m_view == View::ByType) {
        for (int kind = 0; kind < int(DeviceClass::Count); ++kind) {
            QList<int> list;
            bool hasProblem = false;
            for (int i = 0; i < m_devices.size(); ++i) {
                if (int(m_devices[i].kind) == kind && isShown(m_devices[i])) {
                    list << i;
                    hasProblem |= m_devices[i].HasProblem() || m_devices[i].isDisabled;
                }
            }
            if (list.isEmpty())
                continue;
            auto* group = new QTreeWidgetItem(root, { NameOf(DeviceClass(kind)) });
            group->setIcon(0, ThemeIcon(IconOf(DeviceClass(kind))));
            group->setData(0, s_keyRole, NameOf(DeviceClass(kind)));
            for (int const i : sorted(list))
                Add(group, m_devices[i]);
            // Windows shows at once where something is wrong.
            group->setExpanded(hasProblem);
        }
    } else if (m_view == View::ByConnection) {
        QHash<int, QList<int>> children;
        for (int i = 0; i < m_devices.size(); ++i) {
            if (isShown(m_devices[i]))
                children[ParentOf(m_devices, i)] << i;
        }
        std::function<void(QTreeWidgetItem*, int)> const add = [&](QTreeWidgetItem* parent, int device) {
            for (int const i : sorted(children.value(device)))
                add(Add(parent, m_devices[i]), i);
        };
        add(root, -1);
    } else {
        for (auto const& [kind, name] : { std::pair { DeviceResource::Io, tr("Input/output (IO)") }, { DeviceResource::Irq, tr("Interrupt request (IRQ)") }, { DeviceResource::Memory, tr("Memory") } }) {
            auto* group = new QTreeWidgetItem(root, { name });
            group->setIcon(0, ThemeIcon("device-resource"));
            group->setData(0, s_keyRole, name);
            QList<std::pair<QString, int>> list;
            for (int i = 0; i < m_devices.size(); ++i) {
                for (auto const& resource : m_devices[i].resources) {
                    if (resource.kind == kind)
                        list.append({ resource.range, i });
                }
            }
            std::sort(list.begin(), list.end(), [](auto const& a, auto const& b) { return a.first.size() != b.first.size() ? a.first.size() < b.first.size() : a.first < b.first; });
            for (auto const& [range, i] : list) {
                auto* item = Add(group, m_devices[i]);
                item->setText(0, (kind == DeviceResource::Irq ? tr("(PCI) %1   %2") : tr("[%1]   %2")).arg(range, m_devices[i].name));
                item->setData(0, s_keyRole, range + m_devices[i].path);
            }
        }
    }
    root->setExpanded(true);
    std::function<void(QTreeWidgetItem*)> const restore = [&](QTreeWidgetItem* item) {
        auto const key = item->data(0, s_keyRole).toString();
        if (open.contains(key))
            item->setExpanded(true);
        if (!selected.isEmpty() && key == selected)
            m_tree->setCurrentItem(item);
        for (int i = 0; i < item->childCount(); ++i)
            restore(item->child(i));
    };
    restore(root);
    if (isFirst)
        m_tree->setCurrentItem(root);
    Update();
}

Device const* DeviceWindow::Selected() const
{
    auto const items = m_tree->selectedItems();
    auto const path = items.isEmpty() ? QString() : items.first()->data(0, s_deviceRole).toString();
    for (auto const& device : m_devices) {
        if (!path.isEmpty() && device.path == path)
            return &device;
    }
    return nullptr;
}

void DeviceWindow::Update()
{
    auto const* device = Selected();
    m_properties->setEnabled(device);
    m_enable->setVisible(device && device->canDisable && device->isDisabled);
    m_disable->setVisible(device && device->canDisable && !device->isDisabled);
}

void DeviceWindow::ShowProperties()
{
    auto const* selected = Selected();
    if (!selected)
        return;
    DeviceDialog dialog(*selected, this);
    if (dialog.exec() == QDialog::Accepted && dialog.WantsChange()) {
        if (ChangeDevice(this, dialog.Shown(), dialog.Shown().isDisabled))
            Scan(true);
    }
}

void DeviceWindow::SetEnabled(bool enable)
{
    // The list may change while it asks.
    auto const* selected = Selected();
    if (!selected)
        return;
    if (ChangeDevice(this, Device(*selected), enable))
        Scan(true);
}

void DeviceWindow::ShowMenu(QPoint position)
{
    if (!m_tree->itemAt(position))
        return;
    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->addAction(m_enable);
    menu->addAction(m_disable);
    menu->addSeparator();
    menu->addAction(m_scan);
    if (Selected()) {
        menu->addSeparator();
        menu->addAction(m_properties);
        menu->setDefaultAction(m_properties);
    }
    menu->popup(m_tree->viewport()->mapToGlobal(position));
}

}
