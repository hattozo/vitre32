// SPDX-License-Identifier: BSD-2-Clause
#include "SearchDialog.h"

#include <QCheckBox>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRadioButton>

namespace Vitre {

// The measures are those of Windows 2000.
SearchDialog::SearchDialog(bool replace, QWidget* parent)
    : QDialog(parent)
    , m_replaces(replace)
    , m_text(new QLineEdit(this))
    , m_case(new QCheckBox(tr("Match &case"), this))
{
    setWindowTitle(replace ? tr("Replace") : tr("Find"));
    setFixedSize(replace ? QSize(346, 155) : QSize(355, 104));
    auto const label = [this](QString const& text, QLineEdit* edit, int y, int x, int width) {
        auto* label = new QLabel(text, this);
        label->setBuddy(edit);
        label->setGeometry(6, y + 2, x - 8, 16);
        edit->setGeometry(x, y, width, 20);
    };
    int const x = replace ? 82 : 71;
    label(tr("Fi&nd what:"), m_text, 11, x, replace ? 170 : 191);
    if (replace) {
        m_replacement = new QLineEdit(this);
        label(tr("Re&place with:"), m_replacement, 39, x, 170);
    }
    m_case->setGeometry(8, replace ? 103 : 70, 100, 17);
    int y = 8;
    QList<QPushButton*> needText;
    auto const button = [&](QString const& text, auto signal) {
        auto* push = new QPushButton(text, this);
        push->setGeometry(replace ? 261 : 273, y, 75, 23);
        push->setAutoDefault(false);
        y += replace ? 27 : 29;
        connect(push, &QPushButton::clicked, this, signal);
        return push;
    };
    needText << button(tr("&Find Next"), &SearchDialog::FindNext);
    needText.first()->setDefault(true);
    if (replace) {
        needText << button(tr("&Replace"), &SearchDialog::Replace);
        needText << button(tr("Replace &All"), &SearchDialog::ReplaceAll);
    }
    button(tr("Cancel"), &QDialog::hide);
    if (!replace) {
        auto* direction = new QGroupBox(tr("Direction"), this);
        direction->setGeometry(160, 42, 104, 46);
        m_up = new QRadioButton(tr("&Up"), direction);
        m_up->setGeometry(8, 19, 40, 17);
        auto* down = new QRadioButton(tr("&Down"), direction);
        down->setGeometry(48, 19, 52, 17);
        down->setChecked(true);
    }
    auto const update = [this, needText] {
        for (auto* push : needText)
            push->setEnabled(!m_text->text().isEmpty());
    };
    connect(m_text, &QLineEdit::textChanged, this, update);
    update();
}

void SearchDialog::Open(QString const& text)
{
    if (!text.isEmpty())
        m_text->setText(text);
    m_text->selectAll();
    m_text->setFocus();
    show();
    raise();
    activateWindow();
}

QString SearchDialog::Text() const { return m_text->text(); }
QString SearchDialog::Replacement() const { return m_replacement ? m_replacement->text() : QString(); }
bool SearchDialog::IsCaseSensitive() const { return m_case->isChecked(); }
bool SearchDialog::GoesUp() const { return m_up && m_up->isChecked(); }

}
