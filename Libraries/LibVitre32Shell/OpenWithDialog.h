// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitre32Core/DesktopEntry.h>

#include <QDialog>

class QCheckBox;
class QListWidget;
class QPushButton;

namespace Vitre32 {

// Asks which program should open something.
class OpenWithDialog final : public QDialog {
    Q_OBJECT
public:
    // The suitable programs are listed first, and the others on request.
    OpenWithDialog(QString const& subject, std::vector<DesktopEntry> suitable, std::vector<DesktopEntry> all, QWidget* parent = nullptr);

    // Lets the user keep the choice for all files of this type.
    void OfferDefault(QString const& typeName);
    void SetSuitable(std::vector<DesktopEntry>);
    void Select(QString const& id);
    QString Chosen() const; // the id
    bool IsDefault() const;

private:
    void Fill();

    std::vector<DesktopEntry> m_suitable;
    std::vector<DesktopEntry> m_all;
    QListWidget* m_list;
    QCheckBox* m_showAll;
    QCheckBox* m_default;
    QPushButton* m_open;
};

}
