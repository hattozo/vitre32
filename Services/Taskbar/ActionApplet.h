// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "GlassPopup.h"

#include <LibVitreShell/Issues.h>

namespace Vitre {

// What the flag in the tray of Windows 7 opens
class ActionFlyout final : public GlassPopup {
    Q_OBJECT
public:
    explicit ActionFlyout(QWidget* parent);
    void SetIssues(QList<Issue> const&);

protected:
    void PaintContent(QPainter&, QRect const&) override;
    void showEvent(QShowEvent*) override;

private:
    QList<Issue> m_issues;
    QList<GlassLink*> m_links;
    GlassLink* m_center;
};

// The flag: it tells whether there is something in the Action Center.
class ActionApplet final : public QWidget {
    Q_OBJECT
public:
    explicit ActionApplet(QWidget* parent = nullptr);
    QSize sizeHint() const override;

    static QString Summary(QList<Issue> const&);

protected:
    void paintEvent(QPaintEvent*) override;
    void enterEvent(QEnterEvent*) override { update(); }
    void leaveEvent(QEvent*) override { update(); }
    void mousePressEvent(QMouseEvent*) override;
    void contextMenuEvent(QContextMenuEvent*) override;

private:
    void Update();

    IssueWatcher m_watcher;
    ActionFlyout* m_flyout { nullptr };
    int m_told { 0 };
};

}
