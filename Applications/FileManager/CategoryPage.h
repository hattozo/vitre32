// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QAbstractScrollArea>
#include <QIcon>

#include <functional>

namespace Vitre {

// A category of the Control Panel in Windows XP: things to do, and below them the
// programs that belong to it.
class CategoryPage final : public QAbstractScrollArea {
    Q_OBJECT
public:
    struct Link {
        QIcon icon; // of tasks, it is always the same arrow
        QString text;
        QString explanation;
        std::function<void()> action;
    };
    CategoryPage();
    void Show(QString const& name, QIcon const&, QList<Link> tasks, QList<Link> programs);

    int CountOfTasks() const { return m_tasks; }
    QList<Link> const& Links() const { return m_links; }

protected:
    bool viewportEvent(QEvent*) override;
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override { Arrange(); }
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void leaveEvent(QEvent*) override;
    void keyPressEvent(QKeyEvent*) override;

private:
    void Arrange();
    int At(QPoint) const;

    QString m_name;
    QIcon m_icon;
    QList<Link> m_links; // the tasks first
    int m_tasks { 0 };
    QList<QRect> m_places;
    int m_secondTitle { 0 };
    int m_hovered { -1 };
    int m_focused { -1 };
};

}
