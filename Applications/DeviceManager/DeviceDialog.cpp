// SPDX-License-Identifier: BSD-2-Clause
#include "DeviceDialog.h"
#include "DeviceWindow.h"

#include <LibVitreCore/XdgPaths.h>

#include <QComboBox>
#include <QGroupBox>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTabWidget>
#include <QTreeWidget>

namespace Vitre {

static QLabel* Text(QWidget* page, QString const& text, int x, int y, int width, int height = 15)
{
    auto* label = new QLabel(text, page);
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(height > 15);
    label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    label->setFocusPolicy(Qt::NoFocus);
    label->setGeometry(x, y, width, height);
    return label;
}

DeviceDialog::DeviceDialog(Device device, QWidget* parent)
    : QDialog(parent)
    , m_device(std::move(device))
    , m_usage(new QComboBox)
{
    // The measures are those of Windows.
    setWindowTitle(tr("%1 Properties").arg(m_device.name));
    setFixedSize(398, 423);
    auto* tabs = new QTabWidget(this);
    tabs->setGeometry(7, 7, 384, 376);
    tabs->addTab(General(), tr("General"));
    if (m_device.bus != Device::Bus::None || !m_device.driver.isEmpty())
        tabs->addTab(Driver(), tr("Driver"));
    if (XdgPaths::Edition() != "2000")
        tabs->addTab(Details(), tr("Details"));
    if (!m_device.resources.isEmpty())
        tabs->addTab(Resources(), tr("Resources"));
    auto* ok = new QPushButton(tr("OK"), this);
    auto* cancel = new QPushButton(tr("Cancel"), this);
    ok->setGeometry(235, 391, 75, 23);
    cancel->setGeometry(316, 391, 75, 23);
    ok->setDefault(true);
    connect(ok, &QPushButton::clicked, this, &QDialog::accept);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
}

// With the picture and the name at the top
QWidget* DeviceDialog::NewPage()
{
    auto* page = new QWidget;
    auto* picture = new QLabel(page);
    picture->setPixmap(IconOf(m_device).pixmap(32, 32));
    picture->setGeometry(14, 14, 32, 32);
    Text(page, m_device.name, 58, 16, 310, 28)->setAlignment(Qt::AlignTop);
    return page;
}

QWidget* DeviceDialog::General()
{
    auto* page = NewPage();
    int y = 64;
    for (auto const& [title, value] : { std::pair { tr("Device type:"), NameOf(m_device.kind) }, { tr("Manufacturer:"), m_device.maker.isEmpty() ? tr("Unknown") : m_device.maker }, { tr("Location:"), m_device.location.isEmpty() ? tr("Unknown") : m_device.location } }) {
        Text(page, title, 58, y, 90);
        Text(page, value, 152, y, 220);
        y += 23;
    }
    auto* group = new QGroupBox(tr("Device status"), page);
    group->setGeometry(13, 140, 357, 160);
    auto* status = new QPlainTextEdit(group);
    status->setReadOnly(true);
    status->setAccessibleName(group->title());
    status->setGeometry(10, 18, 336, 130);
    status->setPlainText(m_device.isDisabled   ? tr("This device is disabled. (Code 22)\n\nTo use it, choose \"Use this device (enable)\" below. It is also enabled again when the computer starts.")
            : m_device.HasProblem()            ? tr("The drivers for this device are not installed. (Code 28)\n\nThe kernel of this system has none that wants to have it. Another kernel, or a package with the driver, may help.")
                                               : tr("This device is working properly."));
    auto* label = new QLabel(tr("&Device usage:"), page);
    label->setGeometry(13, 306, 200, 15);
    m_usage->setParent(page);
    m_usage->setGeometry(13, 324, 357, 21);
    label->setBuddy(m_usage);
    m_usage->addItems({ tr("Use this device (enable)"), tr("Do not use this device (disable)") });
    m_usage->setCurrentIndex(m_device.isDisabled ? 1 : 0);
    if (!m_device.canDisable) {
        m_usage->setCurrentIndex(-1);
        m_usage->setEnabled(false);
        label->setEnabled(false);
    }
    return page;
}

bool DeviceDialog::WantsChange() const { return m_device.canDisable && m_usage->currentIndex() != (m_device.isDisabled ? 1 : 0); }

QWidget* DeviceDialog::Driver()
{
    auto* page = NewPage();
    auto const details = ReadDriver(m_device);
    auto const known = [this](QString const& text) { return text.isEmpty() ? tr("Not available") : text; };
    bool const isBuiltIn = m_device.module.isEmpty() || details.file.isEmpty() || details.file == QLatin1String("(builtin)");
    int y = 64;
    for (auto const& [title, value, height] : { std::tuple { tr("Driver:"), known(m_device.driver), 15 }, { tr("Description:"), known(details.description), 41 }, { tr("Provider:"), known(details.author), 41 },
             { tr("Version:"), details.version.isEmpty() && !m_device.driver.isEmpty() ? tr("That of the kernel, %1").arg(QSysInfo::kernelVersion()) : known(details.version), 28 }, { tr("License:"), known(details.license), 15 },
             { tr("File:"), m_device.driver.isEmpty() ? tr("Not available") : isBuiltIn ? tr("A part of the kernel") : details.file, 54 } }) {
        Text(page, title, 58, y, 80);
        auto* label = Text(page, value, 142, y, 230, height);
        label->setAlignment(Qt::AlignTop | Qt::AlignLeft);
        if (height > 15) {
            // A path has no spaces to wrap at.
            auto shown = value;
            label->setText(shown.replace(QLatin1Char('/'), QStringLiteral("/\u200b")));
        }
        y += height + 8;
    }
    Text(page, tr("Drivers come with the kernel, and are updated with it in the Package Manager."), 14, 318, 356, 28);
    return page;
}

QWidget* DeviceDialog::Details()
{
    auto* page = NewPage();
    auto* which = new QComboBox(page);
    which->setGeometry(13, 60, 357, 21);
    which->setAccessibleName(tr("Property"));
    auto* value = new QPlainTextEdit(page);
    value->setReadOnly(true);
    value->setAccessibleName(tr("Value"));
    value->setGeometry(13, 90, 357, 250);
    for (auto const& [title, text] : { std::pair { tr("Device Instance Id"), m_device.path }, { tr("Hardware Ids"), m_device.hardwareId }, { tr("Service"), m_device.driver }, { tr("Location"), m_device.location } }) {
        if (!text.isEmpty())
            which->addItem(title, text);
    }
    auto const show = [which, value] { value->setPlainText(which->currentData().toString()); };
    connect(which, &QComboBox::currentIndexChanged, value, show);
    show();
    return page;
}

QWidget* DeviceDialog::Resources()
{
    auto* page = NewPage();
    Text(page, tr("Resource settings:"), 14, 58, 300);
    auto* list = new QTreeWidget(page);
    list->setGeometry(13, 76, 357, 220);
    list->setRootIsDecorated(false);
    list->setHeaderLabels({ tr("Resource type"), tr("Setting") });
    list->setAccessibleName(tr("Resources"));
    for (auto const& resource : m_device.resources)
        new QTreeWidgetItem(list, { resource.kind == DeviceResource::Io ? tr("Input/Output Range") : resource.kind == DeviceResource::Irq ? tr("Interrupt Request") : tr("Memory Range"), resource.range });
    list->header()->resizeSection(0, 130);
    Text(page, tr("Conflicting device list:"), 14, 306, 300);
    Text(page, tr("No conflicts."), 14, 324, 300);
    return page;
}

}
