// SPDX-License-Identifier: BSD-2-Clause
#include "ShortcutKey.h"

#include <QKeyEvent>
#include <QStringList>

#include <xkbcommon/xkbcommon-keysyms.h>
#include <xkbcommon/xkbcommon.h>

namespace Vitre32 {

static constexpr struct {
    ShortcutKey::Modifier modifier;
    char const* name;
    char const* shown;
} s_modifiers[] = {
    { ShortcutKey::Super, "LOGO", "Super" },
    { ShortcutKey::Control, "CTRL", "Ctrl" },
    { ShortcutKey::Alt, "ALT", "Alt" },
    { ShortcutKey::Shift, "SHIFT", "Shift" },
};

bool ShortcutKey::IsModifier() const { return keysym >= XKB_KEY_Shift_L && keysym <= XKB_KEY_Hyper_R; }

ShortcutKey ShortcutKey::Parse(QString const& text)
{
    ShortcutKey key;
    auto const parts = text.split(QLatin1Char('+'), Qt::SkipEmptyParts);
    for (int i = 0; i < parts.size(); ++i) {
        auto const part = parts[i].trimmed();
        if (i + 1 == parts.size()) {
            key.keysym = xkb_keysym_from_name(part.toUtf8().constData(), XKB_KEYSYM_CASE_INSENSITIVE);
            break;
        }
        bool known = false;
        for (auto const& entry : s_modifiers) {
            if (part.compare(QLatin1String(entry.name), Qt::CaseInsensitive) == 0) {
                key.modifiers |= entry.modifier;
                known = true;
            }
        }
        if (!known)
            return {}; // such as NUM
    }
    return key.IsValid() ? key : ShortcutKey {};
}

ShortcutKey ShortcutKey::From(QKeyEvent const& event)
{
    ShortcutKey key;
    key.keysym = xkb_keysym_to_lower(event.nativeVirtualKey());
    if (key.keysym == XKB_KEY_ISO_Left_Tab)
        key.keysym = XKB_KEY_Tab;
    if (key.IsModifier())
        return key;
    for (auto const& [qt, modifier] : { std::pair(Qt::ShiftModifier, Shift), std::pair(Qt::ControlModifier, Control), std::pair(Qt::AltModifier, Alt), std::pair(Qt::MetaModifier, Super) }) {
        if (event.modifiers() & qt)
            key.modifiers |= modifier;
    }
    return key;
}

static QString NameOf(std::uint32_t keysym)
{
    char name[64] {};
    return xkb_keysym_get_name(keysym, name, sizeof(name)) > 0 ? QString::fromUtf8(name) : QString();
}

QString ShortcutKey::ToString() const
{
    if (!IsValid())
        return {};
    QString text;
    for (auto const& entry : s_modifiers) {
        if (modifiers & entry.modifier)
            text += QLatin1String(entry.name) + QLatin1Char('+');
    }
    return text + NameOf(keysym);
}

QString ShortcutKey::ForUser() const
{
    if (!IsValid())
        return {};
    QString text;
    for (auto const& entry : s_modifiers) {
        if (modifiers & entry.modifier)
            text += QLatin1String(entry.shown) + QLatin1Char('+');
    }
    char32_t const character = xkb_keysym_to_utf32(keysym);
    if (character > 0x20 && character != 0x7f)
        return text + QString::fromUcs4(&character, 1).toUpper();
    return text + NameOf(keysym).replace(QLatin1Char('_'), QLatin1Char(' '));
}

}
