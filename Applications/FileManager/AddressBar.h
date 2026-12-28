// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QWidget>

class QComboBox;

namespace Vitre {

// "Address", with the place as text, a list of others and the Go button.
class AddressBar final : public QWidget {
    Q_OBJECT
public:
    explicit AddressBar(QWidget* parent = nullptr);

    // With a name for pages of the Control Panel
    void SetPath(QString const&, QString const& name = {});
    void Edit(); // lets the user type

Q_SIGNALS:
    void Chosen(QString const& path);

private:
    void Go();
    void FillList();
    static QString TextFor(QString const& path);

    QString m_path;
    QString m_name;
    bool m_going { false };
    QComboBox* m_box;
};

}
