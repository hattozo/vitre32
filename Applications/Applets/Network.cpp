// SPDX-License-Identifier: BSD-2-Clause
#include "Widgets.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/Connections.h>
#include <LibVitreShell/HelpMenu.h>
#include <LibVitreShell/IconView.h>
#include <LibVitreShell/Launcher.h>

#include <QCheckBox>
#include <QCoreApplication>
#include <QDateTime>
#include <QDialog>
#include <QFile>
#include <QGroupBox>
#include <QPainter>
#include <QProcess>
#include <QTabWidget>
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

QString Counter(QString const& adapter, QString const& path)
{
    QFile file(QStringLiteral("/sys/class/net/%1/%2").arg(adapter, path));
    return file.open(QIODevice::ReadOnly) ? QString::fromLatin1(file.readAll().trimmed()) : QString();
}

// How fast the hardware goes
QString SpeedOf(QString const& adapter)
{
    int const megabits = Counter(adapter, QStringLiteral("speed")).toInt();
    if (megabits <= 0)
        return QMainWindow::tr("Unknown");
    return megabits >= 1000 ? QMainWindow::tr("%1 Gbps").arg(megabits / 1000.0, 0, 'f', 1) : QMainWindow::tr("%1 Mbps").arg(double(megabits), 0, 'f', 1);
}

// Two computers, whose screens light up as something is sent or received
class ActivityPicture final : public QWidget {
public:
    ActivityPicture(QWidget* parent, Connection const& connection)
        : QWidget(parent)
        , m_connection(connection)
    {
        setFixedSize(48, 48);
    }
    void Show(bool sends, bool receives)
    {
        m_icon = sends && receives ? "connection-on" : sends ? "connection-sent" : receives ? "connection-received" : "connection-off";
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        auto const draw = [&](char const* name) { QIcon::fromTheme(QLatin1String(name)).paint(&painter, 0, 0, 48, 48); };
        draw(m_icon);
        draw(m_connection.kind == Connection::Kind::Wireless ? "connection-wireless" : m_connection.kind == Connection::Kind::Private ? "connection-private" : "connection-cable");
        if (m_connection.isGuarded)
            draw("connection-guarded");
    }

private:
    Connection m_connection;
    char const* m_icon { "connection-off" };
};

// The window of Windows XP, with its measures
class XpStatus final : public QDialog {
    Q_OBJECT
public:
    explicit XpStatus(Connection connection)
        : m_connection(std::move(connection))
    {
        setAttribute(Qt::WA_DeleteOnClose);
        setWindowTitle(tr("%1 Status").arg(m_connection.title));
        setWindowIcon(m_connection.Icon());
        setFixedSize(361, 420);
        auto* tabs = new QTabWidget(this);
        tabs->setGeometry(6, 7, 349, 374);
        auto const right = [](QWidget* page, int x, int y, int width) {
            auto* label = Text(page, {}, x, y, width);
            label->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
            return label;
        };
        auto* general = new QWidget;
        auto* first = new QGroupBox(tr("Connection"), general);
        first->setGeometry(14, 12, 320, 140);
        auto* second = new QGroupBox(tr("Activity"), general);
        second->setGeometry(14, 160, 320, 140);
        int y = 28;
        for (auto const& name : { tr("Status:"), tr("Duration:"), tr("Speed:") }) {
            Text(first, name, 15, y, 100);
            m_top << right(first, 120, y, 186);
            y += 19;
        }
        right(second, 60, 32, 72)->setText(tr("Sent"));
        for (int const x : { 138, 222 }) {
            auto* line = new QFrame(second);
            line->setFrameStyle(int(QFrame::HLine) | int(QFrame::Plain));
            line->setGeometry(x, 39, 20, 1);
        }
        m_picture = new ActivityPicture(second, m_connection);
        m_picture->move(166, 16);
        Text(second, tr("Received"), 254, 32, 60);
        Text(second, tr("Packets:"), 15, 80, 70);
        m_sent = right(second, 80, 80, 82);
        auto* between = new QFrame(second);
        between->setFrameStyle(int(QFrame::VLine) | int(QFrame::Plain));
        between->setGeometry(190, 80, 1, 15);
        m_received = right(second, 200, 80, 106);
        connect(Button(general, tr("&Properties"), 14, 312), &QPushButton::clicked, this, [this] { Connection::OpenSettings(this); });
        if (Connection::HasManager()) {
            connect(Button(general, tr("&Disable"), 93, 312, 82), &QPushButton::clicked, this, [this] { m_connection.SetEnabled(false, this, [this] { close(); }); });
        }
        tabs->addTab(general, tr("General"));

        auto* support = new QWidget;
        auto* status = new QGroupBox(tr("Connection status"), support);
        status->setGeometry(14, 12, 320, 190);
        y = 28;
        for (auto const& name : { tr("Address Type:"), tr("IP Address:"), tr("Subnet Mask:"), tr("Default Gateway:"), tr("Physical Address:"), tr("IPv6 Address:") }) {
            Text(status, name, 60, y, 100);
            auto* value = Text(status, {}, 160, y, 152);
            value->setTextInteractionFlags(Qt::TextSelectableByMouse);
            m_support << value;
            y += 19;
        }
        Picture(status, "network-connections", 15, 26);
        auto* text = Text(support, tr("If this connection doesn't work, click Repair to set it up again."), 16, 222, 230, 40);
        text->setWordWrap(true);
        if (Connection::HasManager())
            connect(Button(support, tr("Re&pair"), 259, 226), &QPushButton::clicked, this, [this] { m_connection.Repair(this); });
        tabs->addTab(support, tr("Support"));

        auto* closing = Button(this, tr("&Close"), 281, 389);
        closing->setDefault(true);
        connect(closing, &QPushButton::clicked, this, &QWidget::close);
        auto* timer = new QTimer(this);
        connect(timer, &QTimer::timeout, this, &XpStatus::Update);
        timer->start(500);
        AskManager();
        Update();
    }

private:
    // The way out, and whether that was assigned
    void AskManager()
    {
        if (!Connection::HasManager())
            return;
        auto* process = new QProcess(this);
        connect(process, &QProcess::finished, this, [this, process] {
            process->deleteLater();
            for (auto const& line : QString::fromUtf8(process->readAllStandardOutput()).split(QLatin1Char('\n'))) {
                auto const value = line.section(QLatin1Char(':'), 1).trimmed();
                if (line.startsWith(QLatin1String("IP4.GATEWAY")))
                    m_gateway = value;
                else if (line.startsWith(QLatin1String("DHCP4.OPTION")))
                    m_isAutomatic = true;
            }
        });
        process->start(QStringLiteral("nmcli"), { QStringLiteral("-t"), QStringLiteral("-e"), QStringLiteral("no"), QStringLiteral("-f"), QStringLiteral("IP4.GATEWAY,DHCP4"), QStringLiteral("device"), QStringLiteral("show"), m_connection.adapter });
    }
    void Update()
    {
        auto const adapter = QNetworkInterface::interfaceFromName(m_connection.adapter);
        bool const isConnected = IsConnected(adapter);
        // Without a manager, it is known from the moment on that this window is open.
        if (!isConnected)
            m_since = {};
        else if (!m_since.isValid())
            m_since = SinceWhen();
        auto const seconds = m_since.isValid() ? m_since.secsTo(QDateTime::currentDateTime()) : 0;
        auto const time = QStringLiteral("%1:%2:%3").arg(seconds / 3600 % 24, 2, 10, QLatin1Char('0')).arg(seconds / 60 % 60, 2, 10, QLatin1Char('0')).arg(seconds % 60, 2, 10, QLatin1Char('0'));
        auto const days = seconds / 86400;
        auto const set = [](QLabel* label, QString const& text) {
            if (label->text() != text)
                label->setText(text);
        };
        set(m_top[0], isConnected ? tr("Connected") : tr("Not connected"));
        set(m_top[1], !isConnected ? QString() : days > 0 ? tr("%n day(s) %1", nullptr, int(days)).arg(time) : time);
        set(m_top[2], isConnected ? SpeedOf(m_connection.adapter) : QString());
        auto const sent = Counter(m_connection.adapter, QStringLiteral("statistics/tx_packets"));
        auto const received = Counter(m_connection.adapter, QStringLiteral("statistics/rx_packets"));
        set(m_sent, QLocale().toString(sent.toLongLong()));
        set(m_received, QLocale().toString(received.toLongLong()));
        m_picture->Show(sent != m_lastSent && !m_lastSent.isEmpty(), received != m_lastReceived && !m_lastReceived.isEmpty());
        m_lastSent = sent;
        m_lastReceived = received;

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
        for (auto const& text : { !isConnected ? QString() : m_isAutomatic ? tr("Assigned by DHCP") : tr("Manually Configured"), address, mask, m_gateway, adapter.hardwareAddress(), six })
            set(m_support[i++], text);
    }
    QDateTime SinceWhen() const
    {
        // The kernel gives a new number to each change of the cable, but no time. The
        // directory of an adapter is as old as the connection for most of them.
        auto const file = QFileInfo(QStringLiteral("/run/NetworkManager/devices/%1").arg(QNetworkInterface::interfaceIndexFromName(m_connection.adapter)));
        return file.exists() ? file.lastModified() : QDateTime::currentDateTime();
    }

    Connection m_connection;
    QList<QLabel*> m_top;
    QList<QLabel*> m_support;
    ActivityPicture* m_picture;
    QLabel* m_sent;
    QLabel* m_received;
    QString m_lastSent;
    QString m_lastReceived;
    QString m_gateway;
    bool m_isAutomatic { false };
    QDateTime m_since;
};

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
    if (XdgPaths::Edition() == "XP") {
        auto const wanted = QCoreApplication::arguments().value(2);
        for (auto const& connection : wanted.isEmpty() ? QList<Connection> {} : ConnectionWatcher::Find()) {
            if (connection.adapter == wanted) {
                (new XpStatus(connection))->show();
                return;
            }
        }
        // All of them are a place in Explorer there.
        Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/FileManager"), QStringLiteral("control:/connections") });
        QTimer::singleShot(0, qApp, &QCoreApplication::quit);
        return;
    }
    // One of them, for its icon in the tray
    if (auto const adapter = QCoreApplication::arguments().value(2); QNetworkInterface::interfaceFromName(adapter).isValid())
        ShowStatus(adapter, nullptr);
    else
        (new ConnectionsWindow)->show();
}

}

#include "Network.moc"
