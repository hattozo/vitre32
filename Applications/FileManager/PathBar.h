// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QWidget>

class QHBoxLayout;
class QLineEdit;

namespace Vitre32 {

// The location as a row of buttons, or as text while it is edited or if the user
// prefers that.
class PathBar final : public QWidget {
    Q_OBJECT
public:
    explicit PathBar(QWidget* parent = nullptr);

    void SetPath(QString const&);
    void Edit();
    void SetAlwaysText(bool);

Q_SIGNALS:
    void Chosen(QString const& path);

protected:
    bool eventFilter(QObject*, QEvent*) override;

private:
    void StopEditing();

    QString m_path;
    bool m_alwaysText { false };
    QWidget* m_buttons;
    QHBoxLayout* m_row;
    QLineEdit* m_edit;
};

}
