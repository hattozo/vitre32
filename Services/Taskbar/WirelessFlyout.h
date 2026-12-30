// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "GlassPopup.h"
#include "NetworkApplet.h"

#include <QList>
#include <QProcess>

#include <functional>

class QScrollArea;

namespace Vitre {

// What the network icon of Windows 7 opens on a computer with a wireless adapter: all
// networks in range, to connect to. Places and pictures are those of VAN.dll ("View
// Available Networks"). nmcli does the work.
class WirelessFlyout final : public GlassPopup {
    Q_OBJECT
public:
    explicit WirelessFlyout(QWidget* parent);

    struct Contents {
        QString title;
        QString name;
        QString access; // empty without a connection
        QIcon icon;
    };
    void Show(Contents const&, QWidget& icon);
    // The window that connects to one, and asks for its key if need be
    static void AskToConnect(WirelessNetwork const&, bool isAutomatic);

protected:
    void PaintContent(QPainter&, QRect const&) override;
    void showEvent(QShowEvent*) override;

private:
    class List;
    class RefreshButton;
    void Search(bool again);
    void Connect(WirelessNetwork const&, bool isAutomatic);
    void Disconnect(WirelessNetwork const&);

    Contents m_contents;
    List* m_list;
    QScrollArea* m_area;
    RefreshButton* m_refresh;
    GlassLink* m_center;
    int m_search { 0 }; // to tell old answers from new ones
};

}
