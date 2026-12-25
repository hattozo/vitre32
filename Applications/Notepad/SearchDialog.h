// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QDialog>

class QCheckBox;
class QLineEdit;
class QPushButton;
class QRadioButton;

namespace Vitre {

// Find, or Replace. It stays open beside the text.
class SearchDialog final : public QDialog {
    Q_OBJECT
public:
    SearchDialog(bool replace, QWidget* parent);

    void Open(QString const& text);
    QString Text() const;
    QString Replacement() const;
    bool IsCaseSensitive() const;
    bool GoesUp() const;

Q_SIGNALS:
    void FindNext();
    void Replace();
    void ReplaceAll();

private:
    bool const m_replaces;
    QLineEdit* m_text;
    QLineEdit* m_replacement { nullptr };
    QCheckBox* m_case;
    QRadioButton* m_up { nullptr };
};

}
