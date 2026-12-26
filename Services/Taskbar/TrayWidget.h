// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QHash>
#include <QWidget>

class QHBoxLayout;

namespace Vitre {

class TrayItem;

// The icons that programs put into the tray.
class TrayWidget final : public QWidget {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.vitre32.Tray")
public:
    explicit TrayWidget(QWidget* parent = nullptr);

public Q_SLOTS:
    // For notifications: how far the icon of a program is from the right edge of
    // the screen, or -1 without one. By its process, or by any of its names
    int PlaceOf(QString const& program, QString const& name, uint process) const;
    // Programs without an icon get one as long as their notification is there, as a
    // balloon always belongs to one in Windows. `picture` is a PNG file. Returns the
    // place, too.
    int LendIcon(uint notification, QString const& program, QByteArray const& picture);
    void TakeBack(uint notification);

Q_SIGNALS:
    void LentIconClicked(uint notification);

private:
    void Add(TrayItem*);
    void UpdateVisibility();

    QHBoxLayout* m_layout;
    struct Lent {
        QString program;
        QList<uint> notifications;
        QWidget* icon;
    };
    int PlaceNow(QWidget&) const;

    QHash<TrayItem*, QWidget*> m_icons;
    QList<Lent> m_lent;
};

}
