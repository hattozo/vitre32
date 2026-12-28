// SPDX-License-Identifier: BSD-2-Clause
#include "HiddenFonts.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>

#include <QFontComboBox>
#include <QFontDatabase>
#include <QLocale>

namespace Vitre {

static QStringList Read(ConfigFile const& settings, char const* key)
{
    QStringList list;
    for (auto const& part : QString::fromStdString(settings.Get("Fonts", key).value_or("")).split(QLatin1Char(','), Qt::SkipEmptyParts))
        list << QString(part).replace(QLatin1String("%2C"), QLatin1String(",")).replace(QLatin1String("%25"), QLatin1String("%"));
    return list;
}

static void Write(ConfigFile& settings, char const* key, QStringList list)
{
    for (auto& part : list)
        part.replace(QLatin1Char('%'), QLatin1String("%25")).replace(QLatin1Char(','), QLatin1String("%2C"));
    if (list.isEmpty())
        settings.Remove("Fonts", key);
    else
        settings.Set("Fonts", key, list.join(QLatin1Char(',')).toStdString());
}

static ConfigFile Settings() { return ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}); }

HiddenFonts::HiddenFonts()
{
    auto const settings = Settings();
    m_hidden = Read(settings, "Hidden");
    m_shown = Read(settings, "Shown");
    m_isByLanguage = settings.GetBool("Fonts", "HideByLanguage").value_or(true);
}

// Everybody can read these letters or pictures.
static bool IsForEverybody(QList<QFontDatabase::WritingSystem> const& systems)
{
    return systems.isEmpty() || systems.contains(QFontDatabase::Latin) || systems.contains(QFontDatabase::Symbol);
}

static QFontDatabase::WritingSystem OwnSystem()
{
    switch (QLocale().script()) {
    case QLocale::GreekScript: return QFontDatabase::Greek;
    case QLocale::CyrillicScript: return QFontDatabase::Cyrillic;
    case QLocale::ArmenianScript: return QFontDatabase::Armenian;
    case QLocale::HebrewScript: return QFontDatabase::Hebrew;
    case QLocale::ArabicScript: return QFontDatabase::Arabic;
    case QLocale::DevanagariScript: return QFontDatabase::Devanagari;
    case QLocale::BengaliScript: return QFontDatabase::Bengali;
    case QLocale::GurmukhiScript: return QFontDatabase::Gurmukhi;
    case QLocale::GujaratiScript: return QFontDatabase::Gujarati;
    case QLocale::OriyaScript: return QFontDatabase::Oriya;
    case QLocale::TamilScript: return QFontDatabase::Tamil;
    case QLocale::TeluguScript: return QFontDatabase::Telugu;
    case QLocale::KannadaScript: return QFontDatabase::Kannada;
    case QLocale::MalayalamScript: return QFontDatabase::Malayalam;
    case QLocale::SinhalaScript: return QFontDatabase::Sinhala;
    case QLocale::ThaiScript: return QFontDatabase::Thai;
    case QLocale::LaoScript: return QFontDatabase::Lao;
    case QLocale::TibetanScript: return QFontDatabase::Tibetan;
    case QLocale::MyanmarScript: return QFontDatabase::Myanmar;
    case QLocale::GeorgianScript: return QFontDatabase::Georgian;
    case QLocale::KhmerScript: return QFontDatabase::Khmer;
    case QLocale::SimplifiedHanScript: return QFontDatabase::SimplifiedChinese;
    case QLocale::TraditionalHanScript: return QFontDatabase::TraditionalChinese;
    case QLocale::JapaneseScript: return QFontDatabase::Japanese;
    case QLocale::KoreanScript: return QFontDatabase::Korean;
    default: return QFontDatabase::Latin;
    }
}

bool HiddenFonts::Contains(QString const& family) const
{
    if (m_hidden.contains(family))
        return true;
    if (!m_isByLanguage || m_shown.contains(family))
        return false;
    auto const systems = QFontDatabase::writingSystems(family);
    return !IsForEverybody(systems) && !systems.contains(OwnSystem());
}

void HiddenFonts::Set(QStringList const& families, bool isHidden)
{
    auto settings = Settings();
    auto hidden = Read(settings, "Hidden"), shown = Read(settings, "Shown");
    for (auto const& family : families) {
        hidden.removeAll(family);
        shown.removeAll(family);
        (isHidden ? hidden : shown) << family;
    }
    Write(settings, "Hidden", hidden);
    Write(settings, "Shown", shown);
    settings.Save(XdgPaths::SettingsFile());
}

void HiddenFonts::SetByLanguage(bool isWanted)
{
    auto settings = Settings();
    settings.Set("Fonts", "HideByLanguage", isWanted ? "true" : "false");
    settings.Save(XdgPaths::SettingsFile());
}

void HiddenFonts::Restore()
{
    auto settings = Settings();
    for (auto const* key : { "Hidden", "Shown", "HideByLanguage" })
        settings.Remove("Fonts", key);
    settings.Save(XdgPaths::SettingsFile());
}

void HiddenFonts::LeaveOut(QFontComboBox& box)
{
    // Only Windows 7 has them.
    if (!XdgPaths::IsSince("7"))
        return;
    HiddenFonts const hidden;
    auto const now = box.currentText();
    QSignalBlocker const blocker(box);
    for (int row = box.count() - 1; row >= 0; --row) {
        if (auto const name = box.itemText(row); name != now && hidden.Contains(name))
            box.model()->removeRow(row);
    }
    box.setCurrentIndex(box.findText(now));
    if (box.isEditable())
        box.setEditText(now);
}

}
