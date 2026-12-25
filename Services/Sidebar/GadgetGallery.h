// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QWidget>

class QLabel;
class QLineEdit;
class QListWidget;

namespace Vitre {

// "Gadget Gallery": what the Sidebar can show.
class GadgetGallery final : public QWidget {
    Q_OBJECT
public:
    GadgetGallery();

Q_SIGNALS:
    void Chosen(QString const& kind);

private:
    QListWidget* m_list;
    QLineEdit* m_search;
    QLabel* m_details;
};

}
