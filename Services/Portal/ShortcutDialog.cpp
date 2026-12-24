// SPDX-License-Identifier: BSD-2-Clause
#include "ShortcutDialog.h"

#include <QDialogButtonBox>
#include <QGridLayout>
#include <QIcon>
#include <QKeyEvent>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>

namespace Vitre32 {

KeyEdit::KeyEdit(ShortcutKey key)
{
    setReadOnly(true);
    setPlaceholderText(tr("None"));
    setToolTip(tr("Click here and press a key"));
    Set(key);
}

void KeyEdit::Set(ShortcutKey key)
{
    m_key = key;
    setText(key.ForUser());
}

bool KeyEdit::event(QEvent* event)
{
    // Every key counts, even Tab and those with a meaning in dialogs.
    if (event->type() == QEvent::ShortcutOverride) {
        event->accept();
        return true;
    }
    if (event->type() == QEvent::KeyPress) {
        keyPressEvent(static_cast<QKeyEvent*>(event));
        return true;
    }
    return QLineEdit::event(event);
}

void KeyEdit::keyPressEvent(QKeyEvent* event)
{
    event->accept();
    auto const key = ShortcutKey::From(*event);
    // Only once it is released without another key, for "push to talk".
    m_modifier = key.IsModifier() ? key : ShortcutKey {};
    if (key.IsValid() && !key.IsModifier())
        Set(key);
}

void KeyEdit::keyReleaseEvent(QKeyEvent* event)
{
    event->accept();
    if (m_modifier.IsValid() && ShortcutKey::From(*event).keysym == m_modifier.keysym)
        Set(m_modifier);
    m_modifier = {};
}

ShortcutDialog::ShortcutDialog(QString const& program, QList<Entry> const& entries)
{
    setWindowTitle(tr("Global Shortcuts"));
    setWindowIcon(QIcon::fromTheme(QStringLiteral("preferences-desktop-keyboard")));
    auto* text = new QLabel((program.isEmpty() ? tr("A program wants") : tr("%1 wants").arg(program))
        + tr(" to react to these keys while you use other programs. Click a key to change it."));
    text->setTextFormat(Qt::PlainText); // the name comes from the program
    text->setWordWrap(true);

    auto* list = new QWidget;
    auto* grid = new QGridLayout(list);
    grid->setColumnStretch(0, 1);
    for (auto const& entry : entries) {
        auto* edit = new KeyEdit(entry.key);
        edit->setAccessibleName(entry.description);
        edit->setMinimumWidth(130);
        auto* clear = new QPushButton(tr("Clear"));
        connect(clear, &QPushButton::clicked, edit, &KeyEdit::Clear);
        auto* label = new QLabel(entry.description);
        label->setTextFormat(Qt::PlainText);
        label->setWordWrap(true);
        int const row = grid->rowCount();
        grid->addWidget(label, row, 0);
        grid->addWidget(edit, row, 1);
        grid->addWidget(clear, row, 2);
        m_edits << edit;
    }
    grid->setRowStretch(grid->rowCount(), 1);
    auto* area = new QScrollArea;
    area->setWidget(list);
    area->setWidgetResizable(true);

    auto* buttons = new QDialogButtonBox;
    auto* allow = buttons->addButton(tr("Allow"), QDialogButtonBox::AcceptRole);
    buttons->addButton(QDialogButtonBox::Cancel);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto* layout = new QVBoxLayout(this);
    layout->addWidget(text);
    layout->addWidget(area, 1);
    layout->addWidget(buttons);
    resize(440, 260);
    allow->setFocus();
}

QList<ShortcutKey> ShortcutDialog::Keys() const
{
    QList<ShortcutKey> keys;
    for (auto const* edit : m_edits)
        keys << edit->Key();
    return keys;
}

}
