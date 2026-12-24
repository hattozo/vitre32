// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "ShortcutKey.h"

#include <QDialog>
#include <QLineEdit>
#include <QList>

namespace Vitre32 {

// Shows a shortcut, and takes the next key that is pressed as a new one.
class KeyEdit final : public QLineEdit {
    Q_OBJECT
public:
    explicit KeyEdit(ShortcutKey);
    ShortcutKey Key() const { return m_key; }
    void Clear() { Set({}); }

protected:
    bool event(QEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    void keyReleaseEvent(QKeyEvent*) override;
    void contextMenuEvent(QContextMenuEvent*) override { }

private:
    void Set(ShortcutKey);
    ShortcutKey m_key;
    ShortcutKey m_modifier; // pressed, and nothing else yet
};

// Asks whether a program may react to keys while another one is in use, and
// which ones.
class ShortcutDialog final : public QDialog {
    Q_OBJECT
public:
    struct Entry {
        QString description;
        ShortcutKey key;
    };
    ShortcutDialog(QString const& program, QList<Entry> const&);
    QList<ShortcutKey> Keys() const;

private:
    QList<KeyEdit*> m_edits;
};

}
