// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreCore/DesktopEntry.h>

#include <QDialog>

class QCheckBox;
class QListWidget;
class QPushButton;

namespace Vitre {

// Asks which program should open something, as in Windows 2000.
class OpenWithDialog final : public QDialog {
    Q_OBJECT
public:
    // The suitable programs are listed before the others.
    OpenWithDialog(QString const& subject, std::vector<DesktopEntry> suitable, std::vector<DesktopEntry> all, QWidget* parent = nullptr);

    // Lets the user keep the choice for all files of this type.
    void OfferDefault(QString const& typeName, bool checked);
    void SetSuitable(std::vector<DesktopEntry>);
    void Select(QString const& id);
    QString Chosen() const; // the id
    bool IsDefault() const;

private:
    void LayOut(QString const& subject, QPushButton& cancel, QPushButton& other);
    void LayOutLikeVista(QString const& subject, QPushButton& cancel, QPushButton& other);
    void Fill();
    void Browse();

    std::vector<DesktopEntry> m_suitable;
    std::vector<DesktopEntry> m_all;
    bool const m_isVista;
    bool m_isFolded { true }; // "Other Programs"
    std::vector<DesktopEntry> m_added; // by browsing
    QListWidget* m_list;
    QCheckBox* m_default;
    QPushButton* m_open;
};

}
