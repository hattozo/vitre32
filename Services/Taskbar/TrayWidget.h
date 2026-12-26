// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "GlassPopup.h"

#include <QHash>
#include <QWidget>



namespace Vitre {

class RowLayout;

class TrayArrow;
class TrayItem;

// Those that the user doesn't want to see all the time, in Windows 7
class TrayOverflow final : public GlassPopup {
    Q_OBJECT
public:
    explicit TrayOverflow(QWidget* arrow);
    void SetItems(QList<TrayItem*> const&);
    void Refresh(QList<TrayItem*> const&);

protected:
    void PaintContent(QPainter&, QRect const&) override;
    void showEvent(QShowEvent*) override;
    void hideEvent(QHideEvent*) override;

private:
    QList<QWidget*> m_icons;
    GlassLink* m_customize;
    void MakeIcons(QList<TrayItem*> const&);
    void PlaceIcons();
    int m_columns { 2 };
    int m_rows { 1 };
};

// The icons that programs put into the tray.
class TrayWidget final : public QWidget {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.vitre32.Tray")
public:
    explicit TrayWidget(QWidget* parent = nullptr);
    QList<TrayItem*> HiddenItems() const;
    void UpdateSizes(); // after the taskbar has moved to another edge

public Q_SLOTS:
    // For notifications: how far the icon of a program is from the right edge of
    // the screen, or -1 without one. By its process, or by any of its names
    int PlaceOf(QString const& program, QString const& name, uint process) const;
    // Programs without an icon get one as long as their notification is there, as a
    // balloon always belongs to one in Windows. `picture` is a PNG file. Returns the
    // place, too.
    int LendIcon(uint notification, QString const& program, QByteArray const& picture);
    void TakeBack(uint notification);
    // Those with an icon, each followed by a line break and its tooltip
    QStringList Programs() const;

Q_SIGNALS:
    void LentIconClicked(uint notification);

private:
    void Add(TrayItem*);
    void UpdateVisibility();

    RowLayout* m_layout;
    TrayArrow* m_arrow { nullptr };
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
