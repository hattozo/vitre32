// SPDX-License-Identifier: BSD-2-Clause
#include "Widgets.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/HelpMenu.h>
#include <LibVitreShell/IconView.h>
#include <LibVitreShell/Launcher.h>

#include <QCheckBox>
#include <QCoreApplication>
#include <QFile>
#include <QMainWindow>
#include <QMenuBar>
#include <QMessageBox>
#include <QNetworkInterface>
#include <QPointer>
#include <QStandardItemModel>
#include <QStandardPaths>
#include <QStatusBar>
#include <QTimer>

namespace Vitre {

namespace {

// The program that changes the settings here, if any is installed.
QStringList Editor()
{
    for (auto const& command : { QStringList { QStringLiteral("nm-connection-editor") }, { QStringLiteral("systemsettings"), QStringLiteral("kcm_networkmanagement") }, { QStringLiteral("connman-gtk") }, { QStringLiteral("cmst") }, { QStringLiteral("iwgtk") } }) {
        if (!QStandardPaths::findExecutable(command.first()).isEmpty())
            return command;
    }
    return {};
}

bool IsConnected(QNetworkInterface const& adapter)
{
    auto const flags = adapter.flags();
    return flags & QNetworkInterface::IsUp && flags & QNetworkInterface::IsRunning && !adapter.addressEntries().isEmpty();
}

QString TypeOf(QNetworkInterface const& adapter)
{
    switch (adapter.type()) {
    case QNetworkInterface::Wifi:
        return QMainWindow::tr("Wireless Connection");
    case QNetworkInterface::Ethernet:
        return QMainWindow::tr("Local Area Connection");
    case QNetworkInterface::Ppp:
        return QMainWindow::tr("Dial-up Connection");
    case QNetworkInterface::Virtual:
        return QMainWindow::tr("Virtual Connection");
    default:
        return QMainWindow::tr("Connection");
    }
}

// Only Linux counts here.
QString Bytes(QString const& adapter, char const* counter)
{
    QFile file(QStringLiteral("/sys/class/net/%1/statistics/%2").arg(adapter, QLatin1String(counter)));
    return file.open(QIODevice::ReadOnly) ? QLocale().toString(file.readAll().trimmed().toLongLong()) : QMainWindow::tr("Unknown");
}

class StatusTab final : public SettingsTab {
    Q_OBJECT
public:
    explicit StatusTab(QString name)
        : m_name(std::move(name))
    {
        int y = 20;
        for (auto const& text : { tr("Status:"), tr("Adapter:"), tr("IP address:"), tr("Subnet mask:"), tr("IPv6 address:"), tr("Physical address:"), tr("Bytes sent:"), tr("Bytes received:") }) {
            Text(this, text, 18, y, 110);
            auto* value = Text(this, {}, 135, y, 215);
            value->setTextInteractionFlags(Qt::TextSelectableByMouse);
            m_values << value;
            y += 24;
        }
        m_icon = new QCheckBox(tr("Sho&w icon in notification area when connected"), this);
        m_icon->setGeometry(18, y + 6, 330, 17);
        connect(m_icon, &QCheckBox::toggled, this, &StatusTab::Modified);
        auto* timer = new QTimer(this);
        connect(timer, &QTimer::timeout, this, &StatusTab::Show);
        timer->start(1000);
        Show();
    }
    void Load(ConfigFile const& settings) override
    {
        QSignalBlocker const blocker(this);
        m_icon->setChecked(settings.GetBool("Taskbar", "ShowNetwork").value_or(XdgPaths::Edition() != "2000"));
    }
    void Save(ConfigFile& settings) override { settings.Set("Taskbar", "ShowNetwork", m_icon->isChecked() ? "true" : "false"); }

private:
    void Show()
    {
        auto const adapter = QNetworkInterface::interfaceFromName(m_name);
        QString address, mask, six;
        for (auto const& entry : adapter.addressEntries()) {
            if (entry.ip().protocol() == QAbstractSocket::IPv4Protocol && address.isEmpty()) {
                address = entry.ip().toString();
                mask = entry.netmask().toString();
            } else if (entry.ip().protocol() == QAbstractSocket::IPv6Protocol && (six.isEmpty() || !entry.ip().isLinkLocal())) {
                six = entry.ip().toString().section(QLatin1Char('%'), 0, 0);
            }
        }
        int i = 0;
        for (auto const& text : { IsConnected(adapter) ? tr("Connected") : tr("Not connected"), m_name, address, mask, six, adapter.hardwareAddress(), Bytes(m_name, "tx_bytes"), Bytes(m_name, "rx_bytes") }) {
            if (m_values[i]->text() != text)
                m_values[i]->setText(text);
            ++i;
        }
    }
    QString m_name;
    QList<QLabel*> m_values;
    QCheckBox* m_icon;
};

void ShowStatus(QString const& adapter, QWidget* parent)
{
    auto* window = new SettingsWindow(QMainWindow::tr("%1 Status").arg(TypeOf(QNetworkInterface::interfaceFromName(adapter))), parent);
    window->setAttribute(Qt::WA_DeleteOnClose);
    window->SetSize(380, 330);
    window->AddTab(new StatusTab(adapter), QMainWindow::tr("General"), QStringLiteral("general"));
    window->show();
}

class ConnectionsWindow final : public QMainWindow {
    Q_OBJECT
public:
    ConnectionsWindow()
        : m_view(new IconView(false))
        , m_model(new QStandardItemModel(this))
    {
        setAttribute(Qt::WA_DeleteOnClose);
        setWindowTitle(XdgPaths::Edition() == "2000" ? tr("Network and Dial-up Connections") : tr("Network Connections"));
        setWindowIcon(QIcon::fromTheme(QStringLiteral("network-workgroup")));
        resize(560, 340);
        m_view->setModel(m_model);
        m_view->setEditTriggers(QAbstractItemView::NoEditTriggers);
        m_view->setAccessibleName(tr("Connections"));
        setCentralWidget(m_view);
        connect(m_view, &QAbstractItemView::activated, this, &ConnectionsWindow::ShowStatus);
        auto* file = menuBar()->addMenu(tr("&File"));
        auto* status = file->addAction(tr("Stat&us"), this, [this] { ShowStatus(m_view->currentIndex()); });
        file->addAction(tr("P&roperties"), this, [this] {
            if (auto const editor = Editor(); editor.isEmpty() || !Launcher::Run(editor))
                QMessageBox::information(this, windowTitle(), tr("There is no program to change the network here. One of them is nm-connection-editor, for NetworkManager."));
        });
        file->addSeparator();
        file->addAction(tr("&Close"), this, &QWidget::close);
        connect(file, &QMenu::aboutToShow, this, [this, status] { status->setEnabled(m_view->currentIndex().isValid()); });
        AddHelpMenu(*this, windowTitle());
        auto* timer = new QTimer(this);
        connect(timer, &QTimer::timeout, this, &ConnectionsWindow::Fill);
        timer->start(2000);
        Fill();
    }

private:
    void Fill()
    {
        QStringList now;
        QList<QStandardItem*> items;
        for (auto const& adapter : QNetworkInterface::allInterfaces()) {
            if (adapter.flags() & QNetworkInterface::IsLoopBack)
                continue;
            bool const connected = IsConnected(adapter);
            auto* item = new QStandardItem(QIcon::fromTheme(connected ? QStringLiteral("network-workgroup") : QStringLiteral("network-server")), QStringLiteral("%1 (%2)").arg(TypeOf(adapter), adapter.name()));
            item->setData(adapter.name(), Qt::UserRole);
            item->setToolTip(connected ? tr("Connected") : tr("Not connected"));
            items << item;
            now << adapter.name() + QString::number(connected);
        }
        statusBar()->showMessage(tr("%1 object(s)").arg(items.size()));
        // The selection stays while nothing changes.
        if (now == m_shown) {
            qDeleteAll(items);
            return;
        }
        m_shown = now;
        m_model->clear();
        for (auto* item : items)
            m_model->appendRow(item);
    }
    void ShowStatus(QModelIndex const& index)
    {
        if (index.isValid())
            Vitre::ShowStatus(index.data(Qt::UserRole).toString(), this);
    }
    IconView* m_view;
    QStandardItemModel* m_model;
    QStringList m_shown;
};

}

void ShowNetwork()
{
    // One of them, for its icon in the tray
    if (auto const adapter = QCoreApplication::arguments().value(2); QNetworkInterface::interfaceFromName(adapter).isValid())
        ShowStatus(adapter, nullptr);
    else
        (new ConnectionsWindow)->show();
}

}

#include "Network.moc"
