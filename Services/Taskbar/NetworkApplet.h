// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QTimer>
#include <QWidget>

namespace Vitre {

class NetworkFlyout;
class WirelessFlyout;

// A wireless network that can be heard
struct WirelessNetwork {
    QString name;
    int signal { 0 }; // percent
    bool isSecured { false };
    bool isCurrent { false };
};

// The connection to the network in the tray: two monitors that light up while
// something is sent or received.
class NetworkApplet final : public QWidget {
    Q_OBJECT
public:
    explicit NetworkApplet(QWidget* parent = nullptr);
    QSize sizeHint() const override;

    // [Taskbar] ShowNetwork, by default only in Windows XP and later
    static bool IsWanted();
    // From `nmcli -t -f IN-USE,SIGNAL,SECURITY,SSID`: the strongest of each name
    // Those that hide their name are one without a name, at the end.
    static QList<WirelessNetwork> ParseNetworks(QString const&, bool withHidden = false);

Q_SIGNALS:
    void ViewNetworks(); // the wireless ones

protected:
    void paintEvent(QPaintEvent*) override;
    void enterEvent(QEnterEvent*) override { update(); }
    void leaveEvent(QEvent*) override { update(); }
    bool event(QEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void contextMenuEvent(QContextMenuEvent*) override;

private Q_SLOTS:
    void OnBalloonClicked(uint id, QString const& action);

private:
    struct State {
        QString adapter; // empty without any
        bool isWireless { false };
        bool isConnected { false };
        int speed { 0 }; // in Mbit/s, or 0
        int signal { -1 };
        qint64 sent { 0 };
        qint64 received { 0 };
        bool leadsOut { false }; // to other networks
    };
    static State Read();
    // NetworkManager would have connected to this one by itself, if it had the key.
    void TellOfKey(QString const& network);
    QString NameOf(State const&) const;
    QString Speed() const;
    void Update();
    void OpenStatus();
    void OpenFlyout();
    void LookForNetworks();
    QString IconName() const;

    NetworkFlyout* m_flyout { nullptr }; // of Windows Vista
    WirelessFlyout* m_wireless { nullptr }; // of Windows 7
    bool m_canConnect { false }; // there are networks in range
    qint64 m_lookedAt { 0 };
    QTimer m_timer;
    State m_state;
    uint m_balloon { 0 }; // the one that TellOfKey() shows
    QString m_needed;
    QTimer m_tellSoon;
    QString m_network; // the name of the wireless one
    bool m_isSending { false };
    bool m_isReceiving { false };
    bool m_isFirst { true };
    bool m_isWanted { false };
    bool m_isTold { false }; // by the kernel, of what changes
};

}
