// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "GlassPopup.h"

#include <QHash>
#include <QStringList>
#include <QTimer>
#include <QWidget>

#include <memory>

namespace Vitre {

class ConfigFile;
class RowLayout;

class TrayArrow;
class TrayDrag;
class TrayItem;
class TrayWidget;

// One icon: of a program, which has a TrayItem, or of the system
struct TrayEntry {
    QString id; // the name of the program
    TrayItem* item { nullptr };
    QWidget* icon { nullptr };
};

// The box with those that the user doesn't want to see all the time, in Windows 7
class TrayOverflow final : public GlassPopup {
    Q_OBJECT
public:
    TrayOverflow(QWidget* arrow, TrayWidget&);
    ~TrayOverflow() override;
    // With room for one more, which may be dropped there
    void Fill(bool hasRoom = false);
    void Refresh();

    // While an icon is dragged. Places are on the screen.
    QRect Frame() const;
    QList<QRect> Places() const;
    void ShowDrag(QPixmap const&, QPoint pointer, int mark);

protected:
    void PaintContent(QPainter&, QRect const&) override;
    void showEvent(QShowEvent*) override;
    void hideEvent(QHideEvent*) override;

private:
    class Marks;
    void MakeIcons(QList<TrayEntry> const&);
    static QList<void const*> Shown(QList<TrayEntry> const&);
    void Clear();
    void PlaceIcons();

    TrayWidget& m_tray;
    QList<QWidget*> m_icons;
    QList<void const*> m_shown; // what they stand for
    GlassLink* m_customize;
    Marks* m_marks;
    int m_columns { 2 };
    int m_rows { 1 };
};

// The icons beside the clock: those of programs, and in Windows 7 also those of the
// system, which can all be dragged to another place or into the box there.
class TrayWidget final : public QWidget {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.vitre32.Tray")
public:
    explicit TrayWidget(QWidget* parent = nullptr);
    ~TrayWidget() override;
    static TrayWidget* Instance();

    void AddOwn(char const* id, QWidget*);
    void UpdateSizes(); // after the taskbar has moved to another edge

    // Those in the box, and those beside the clock, both in the order that is seen
    QList<TrayEntry> Hidden() const;
    QList<TrayEntry> Shown() const;
    bool IsOwn(QWidget const& icon) const { return m_own.value(icon.property("vitreTrayId").toString()) == &icon; }
    void TakeHome(QWidget&); // one of the system's, out of the box

    // Whether it can be dragged, which then begins
    bool BeginDrag(QWidget& icon, QPoint pointer);
    void EndDrag();
    // Before the one that has this place there, or after the last
    void Drop(QString const& id, bool isInBox, int place);
    QList<QRect> Places() const; // of these, on the screen
    TrayArrow& Arrow() const { return *m_arrow; }

    // In Windows XP, the arrow shows the hidden ones where they are, until the pointer has
    // been elsewhere for a moment. What nobody has clicked for long is hidden, too.
    void Expand(bool);
    bool IsExpanded() const { return m_isExpanded; }
    bool HasArrow() const { return m_hasHidden; }

public Q_SLOTS:
    // For notifications: how far the icon of a program is from the right edge of
    // the screen, or -1 without one. By its process, or by any of its names. One in the
    // box is in the tray as long as the notification is there.
    int ShowFor(uint notification, QString const& program, QString const& name, uint process);
    // Programs without an icon get one as long as their notification is there, as a
    // balloon always belongs to one in Windows. `picture` is a PNG file. Returns the
    // place, too.
    int LendIcon(uint notification, QString const& program, QByteArray const& picture);
    void TakeBack(uint notification);
    // Those with an icon, each followed by a line break and its tooltip
    QStringList Programs() const;

Q_SIGNALS:
    void LentIconClicked(uint notification);
    void ArrowChanged(); // it is there now, or no longer

protected:
    bool eventFilter(QObject*, QEvent*) override;
    void enterEvent(QEnterEvent*) override;
    void leaveEvent(QEvent*) override;

private:
    void Add(TrayItem*);
    void UpdateVisibility();
    void Arrange();
    TrayEntry Find(QString const& program, QString const& name, uint process) const;
    QList<TrayEntry> InOrder() const; // all that are there now
    void LoadOrder();
    QStringList OwnThere() const;
    bool IsHidden(ConfigFile const&, TrayEntry const&) const;
    bool IsInactive(QString const& id) const;

    RowLayout* m_layout;
    TrayArrow* m_arrow { nullptr };
    struct Lent {
        QString program;
        QList<uint> notifications;
        QWidget* icon;
    };
    int PlaceNow(QWidget&) const;

    QHash<TrayItem*, QWidget*> m_icons;
    QList<TrayItem*> m_items; // the newest last
    QHash<QString, QWidget*> m_own;
    QStringList m_ownOrder;
    QStringList m_ownThere;
    QStringList m_order; // from the left, also of programs that aren't running
    QWidget* m_store;    // nobody sees it, and it keeps those of the system that are in the box
    QHash<uint, QString> m_shownFor; // by notification
    QList<Lent> m_lent;
    QList<QWidget*> m_arranged;
    std::unique_ptr<TrayDrag> m_drag;

    // Only in Windows XP
    QHash<QString, qint64> m_lastUse; // when each icon was new or clicked
    QTimer m_collapse;
    bool m_isExpanded { false };
    bool m_hasHidden { false };
};

}
