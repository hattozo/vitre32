// SPDX-License-Identifier: BSD-2-Clause
#include "WirelessWindow.h"
#include "NetworkAgent.h"

#include "../../Applications/FileManager/TaskPane.h"

#include <LibVitreWayland/ShellClient.h>

#include <QHBoxLayout>
#include <QIcon>
#include <QInputDialog>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPainter>
#include <QPointer>
#include <QProcess>
#include <QPushButton>
#include <QStyledItemDelegate>

#include <algorithm>
#include <utility>

namespace Vitre {

namespace {

// Two lines for each network, and five bars for its signal
class NetworkDelegate final : public QStyledItemDelegate {
public:
    NetworkDelegate(QList<WirelessNetwork> const& networks, QObject* parent)
        : QStyledItemDelegate(parent)
        , m_networks(networks)
    {
    }

    QSize sizeHint(QStyleOptionViewItem const&, QModelIndex const&) const override { return { 100, 50 }; }

    void paint(QPainter* painter, QStyleOptionViewItem const& option, QModelIndex const& index) const override
    {
        auto const network = m_networks.value(index.row());
        bool const isSelected = option.state & QStyle::State_Selected;
        auto const area = option.rect;
        painter->save();
        if (isSelected)
            painter->fillRect(area, option.palette.highlight());
        auto const ink = isSelected ? option.palette.color(QPalette::HighlightedText) : option.palette.color(QPalette::Text);
        QIcon::fromTheme(QStringLiteral("network-wireless"), QIcon::fromTheme(QStringLiteral("network-workgroup"))).paint(painter, area.x() + 6, area.y() + 9, 32, 32);
        auto bold = option.font;
        bold.setBold(true);
        painter->setPen(ink);
        painter->setFont(bold);
        int const left = area.x() + 48;
        int const right = area.right() - 48;
        auto const state = network.isCurrent ? tr("Connected") : QString();
        int const room = right - left - (state.isEmpty() ? 0 : painter->fontMetrics().horizontalAdvance(state) + 12);
        painter->drawText(QRect(left, area.y() + 7, right - left, 16), Qt::AlignVCenter | Qt::AlignRight, state);
        painter->drawText(QRect(left, area.y() + 7, room, 16), Qt::AlignVCenter | Qt::AlignLeft, painter->fontMetrics().elidedText(network.name, Qt::ElideRight, room));
        painter->setFont(option.font);
        int at = left;
        if (network.isSecured) {
            QIcon::fromTheme(QStringLiteral("dialog-password")).paint(painter, at, area.y() + 26, 16, 16);
            at += 20;
        }
        painter->drawText(QRect(at, area.y() + 26, right - at, 16), Qt::AlignVCenter | Qt::AlignLeft, network.isSecured ? tr("Security-enabled wireless network") : tr("Unsecured wireless network"));
        for (int i = 0; i < 5; ++i) {
            QRect const bar(area.right() - 38 + i * 6, area.y() + 34 - i * 4, 4, 8 + i * 4);
            bool const isOn = network.signal > i * 20;
            painter->fillRect(bar, isOn ? QColor(0x3cb43c) : QColor(0xc8c8c8));
            painter->fillRect(bar.right(), bar.y(), 1, bar.height(), isOn ? QColor(0x1e781e) : QColor(0xa0a0a0));
        }
        painter->setPen(option.palette.color(QPalette::Midlight));
        painter->drawLine(area.bottomLeft(), area.bottomRight());
        painter->restore();
    }

    static QString tr(char const* text) { return WirelessWindow::tr(text); }

private:
    QList<WirelessNetwork> const& m_networks;
};

}

void WirelessWindow::Open()
{
    static QPointer<WirelessWindow> s_open;
    if (!s_open) {
        s_open = new WirelessWindow;
        s_open->setAttribute(Qt::WA_DeleteOnClose);
        s_open->show();
        s_open->Search();
    }
    s_open->raise();
    s_open->activateWindow();
}

WirelessWindow::WirelessWindow()
    : m_list(new QListWidget)
    , m_message(new QLabel)
    , m_connect(new QPushButton(tr("&Connect")))
    , m_refresh(new QPushButton(tr("&Refresh network list")))
{
    setWindowTitle(tr("Wireless Network Connection"));
    MarkAsDialog(*this);
    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    if (TaskPane::IsAvailable()) {
        auto* pane = new TaskPane;
        pane->SetGroups({ { tr("Network Tasks"), { { QIcon::fromTheme(QStringLiteral("view-refresh")), tr("Refresh network list"), [this] { Search(); } } } } });
        layout->addWidget(pane);
    }
    auto* right = new QVBoxLayout;
    right->setContentsMargins(14, 12, 12, 12);
    right->setSpacing(8);
    auto* title = new QLabel(tr("Choose a wireless network"));
    auto bold = title->font();
    bold.setBold(true);
    title->setFont(bold);
    right->addWidget(title);
    m_message->setWordWrap(true);
    m_message->setTextFormat(Qt::PlainText);
    m_message->setMinimumHeight(28);
    m_message->setAlignment(Qt::AlignTop);
    right->addWidget(m_message);
    m_list->setItemDelegate(new NetworkDelegate(m_networks, m_list));
    m_list->setAccessibleName(title->text());
    m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    right->addWidget(m_list, 1);
    auto* buttons = new QHBoxLayout;
    buttons->addWidget(m_refresh);
    m_refresh->setVisible(!TaskPane::IsAvailable());
    buttons->addStretch(1);
    buttons->addWidget(m_connect);
    for (auto* button : { m_refresh, m_connect })
        button->setAutoDefault(false);
    m_connect->setDefault(true);
    right->addLayout(buttons);
    layout->addLayout(right, 1);
    resize(TaskPane::IsAvailable() ? 630 : 430, 420);

    connect(m_refresh, &QPushButton::clicked, this, &WirelessWindow::Search);
    connect(m_connect, &QPushButton::clicked, this, &WirelessWindow::Choose);
    connect(m_list, &QListWidget::itemDoubleClicked, this, &WirelessWindow::Choose);
    connect(&NetworkAgent::Instance(), &NetworkAgent::WrongKey, this, [this] {
        // It would go on trying the same one.
        if (auto const name = std::exchange(m_wrong, {}); !name.isEmpty())
            QProcess::startDetached(QStringLiteral("nmcli"), { QStringLiteral("connection"), QStringLiteral("down"), QStringLiteral("id"), name });
    });
    connect(m_list, &QListWidget::currentRowChanged, this, [this] { SetBusy({}); });
}

void WirelessWindow::done(int result)
{
    // Its programs end with it, and must not call it any more.
    for (auto* program : findChildren<QProcess*>())
        program->disconnect(this);
    QDialog::done(result);
}

void WirelessWindow::Run(QStringList const& command, QByteArray const& input, std::function<void(int, QString const&)> then)
{
    auto* program = new QProcess(this);
    program->setProcessChannelMode(QProcess::MergedChannels);
    connect(program, &QProcess::finished, this, [program, then](int code) {
        program->deleteLater();
        then(code, QString::fromUtf8(program->readAll()));
    });
    connect(program, &QProcess::errorOccurred, this, [program, then](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart)
            return;
        program->deleteLater();
        then(127, program->errorString());
    });
    program->start(command.first(), command.mid(1));
    program->write(input);
    program->closeWriteChannel();
}

void WirelessWindow::SetBusy(QString const& what)
{
    if (!what.isEmpty())
        m_message->setText(what);
    m_isBusy = !what.isEmpty();
    auto const chosen = m_networks.value(m_list->currentRow());
    m_connect->setText(m_isOff ? tr("&Turn on") : tr("&Connect"));
    m_connect->setEnabled(!m_isBusy && (m_isOff || (!chosen.name.isEmpty() && !chosen.isCurrent)));
    m_refresh->setEnabled(!m_isBusy);
}

void WirelessWindow::Search()
{
    if (m_isBusy)
        return;
    SetBusy(tr("Looking for wireless networks..."));
    // The first line is the switch.
    Run({ QStringLiteral("sh"), QStringLiteral("-c"), QStringLiteral("nmcli radio wifi; exec nmcli -t -f IN-USE,SIGNAL,SECURITY,SSID device wifi list --rescan yes 2>/dev/null") }, {}, [this](int, QString const& output) { Show(output); });
}

void WirelessWindow::Show(QString const& output)
{
    m_isOff = output.startsWith(QLatin1String("disabled"));
    m_networks = NetworkApplet::ParseNetworks(output.section(QLatin1Char('\n'), 1));
    m_list->clear();
    for (auto const& network : m_networks)
        m_list->addItem(network.name);
    m_list->setCurrentRow(m_networks.isEmpty() ? -1 : 0);
    m_message->setText(m_isOff       ? tr("Wireless networking is turned off on this computer.")
            : m_networks.isEmpty() ? tr("No wireless networks were found in range. Make sure the wireless switch on your computer is on.")
                                   : tr("Click an item in the list below to connect to a wireless network in range."));
    SetBusy({});
}

void WirelessWindow::Choose()
{
    if (m_isBusy)
        return;
    if (m_isOff) {
        SetBusy(tr("Turning wireless networking on..."));
        // The adapter needs a moment before it hears anything.
        Run({ QStringLiteral("sh"), QStringLiteral("-c"), QStringLiteral("nmcli radio wifi on && sleep 3") }, {}, [this](int code, QString const& output) {
            SetBusy({});
            if (code != 0)
                m_message->setText(output.trimmed());
            else
                Search();
        });
        return;
    }
    if (auto const network = m_networks.value(m_list->currentRow()); !network.name.isEmpty() && !network.isCurrent)
        Join(network);
}

void WirelessWindow::Join(WirelessNetwork const& network)
{
    auto const connecting = tr("Please wait while Windows connects to the '%1' network.").arg(network.name);
    auto const after = [this] {
        SetBusy({});
        Search();
    };
    SetBusy(connecting);
    // NetworkManager is not to ask for the key as well.
    NetworkAgent::Instance().Expect(network.name);
    // One that was used before knows its password.
    Run({ QStringLiteral("nmcli"), QStringLiteral("connection"), QStringLiteral("up"), QStringLiteral("id"), network.name }, {}, [this, network, connecting, after](int code, QString const&) {
        NetworkAgent::Instance().Forget(network.name);
        if (code == 0) {
            after();
            return;
        }
        QByteArray key;
        if (network.isSecured) {
            bool ok = false;
            key = QInputDialog::getText(this, windowTitle(), tr("The network '%1' requires a network key.\n\nNetwork key:").arg(network.name), QLineEdit::Password, {}, &ok).toUtf8();
            if (!ok || key.isEmpty()) {
                m_message->setText(tr("Click an item in the list below to connect to a wireless network in range."));
                SetBusy({});
                return;
            }
            key += '\n';
        }
        SetBusy(connecting);
        m_wrong = network.isSecured ? network.name : QString();
        // Through its input, as everybody can see the arguments of a program
        Run(NetworkAgent::JoinCommand(network.name, false), key, [this, network, after](int result, QString const& output) {
            m_wrong.clear();
            if (result != 0)
                QMessageBox::warning(this, windowTitle(), network.isSecured ? tr("%1 could not be connected. The network key may be wrong.").arg(network.name) : tr("Windows is unable to connect to %1.\n\n%2").arg(network.name, output.trimmed().section(QLatin1Char('\n'), -1)));
            after();
        });
    });
}

}
