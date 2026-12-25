// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QList>
#include <QWidget>

class QHBoxLayout;
class QLineEdit;
class QStackedLayout;
class QToolButton;

namespace Vitre {

// Where one is, as in Windows Vista: every directory on the way is a button,
// with a list of its neighbours beside it. A click beside them, or Ctrl+L, lets
// the user type.
class PathBar final : public QWidget {
    Q_OBJECT
public:
    explicit PathBar(QWidget* parent = nullptr);

    void SetPath(QString const& path);
    // Something that is not a directory, such as search results
    void SetTitle(QIcon const&, QString const&);
    void Edit();
    QSize sizeHint() const override { return { 250, 22 }; }

Q_SIGNALS:
    void Chosen(QString const& path);

protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    bool eventFilter(QObject*, QEvent*) override;

private:
    struct Crumb {
        QString path;
        QToolButton* name;
        QToolButton* arrow;
    };
    void ShowChildren(QToolButton&, QString const& path);
    void Fit();

    QString m_path;
    QStackedLayout* m_stack;
    QWidget* m_buttons;
    QHBoxLayout* m_row;
    QToolButton* m_more;
    QList<Crumb> m_crumbs;
    QLineEdit* m_edit;
};

}
