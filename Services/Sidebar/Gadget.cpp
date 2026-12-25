// SPDX-License-Identifier: BSD-2-Clause
#include "Gadget.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>

#include <QCoreApplication>
#include <QHash>

namespace Vitre {

static constexpr Gadget::Kind s_kinds[] = {
    { "Calendar", QT_TRANSLATE_NOOP("Vitre::Gadget", "Calendar"), QT_TRANSLATE_NOOP("Vitre::Gadget", "Browse the days of the calendar."), "Calendar/calendar_single_orange.png", MakeCalendarGadget },
    { "Clock", QT_TRANSLATE_NOOP("Vitre::Gadget", "Clock"), QT_TRANSLATE_NOOP("Vitre::Gadget", "Watch the clock in your own time zone or any city in the world."), "Clock/trad.png", MakeClockGadget },
    { "Cpu", QT_TRANSLATE_NOOP("Vitre::Gadget", "CPU Meter"), QT_TRANSLATE_NOOP("Vitre::Gadget", "See the current computer CPU and system memory (RAM)."), "Cpu/back.png", MakeCpuGadget },
    { "Feeds", QT_TRANSLATE_NOOP("Vitre::Gadget", "Feed Headlines"), QT_TRANSLATE_NOOP("Vitre::Gadget", "Track the latest news, sports, and entertainment headlines."), "Feeds/rssBackBlue_docked.png", MakeFeedGadget },
    { "Notes", QT_TRANSLATE_NOOP("Vitre::Gadget", "Notes"), QT_TRANSLATE_NOOP("Vitre::Gadget", "Capture ideas, notes, and reminders in a quick and easy way."), "Notes/sticky_yellow_docked.png", MakeNotesGadget },
    { "SlideShow", QT_TRANSLATE_NOOP("Vitre::Gadget", "Slide Show"), QT_TRANSLATE_NOOP("Vitre::Gadget", "Show a continuous slide show of your pictures."), "SlideShow/slideshow_glass_frame.png", MakeSlideShowGadget },
};

static std::filesystem::path File() { return XdgPaths::SettingsFile().parent_path() / "Sidebar.ini"; }
static std::string Section(int number) { return "Gadget " + std::to_string(number); }

QPixmap GadgetPicture(QString const& name)
{
    static QHash<QString, QPixmap> s_pictures;
    auto const it = s_pictures.constFind(name);
    if (it != s_pictures.cend())
        return *it;
    auto const path = XdgPaths::FindResource("Gadgets/" + name.toStdString());
    return *s_pictures.insert(name, path ? QPixmap(QString::fromStdString(path->string())) : QPixmap());
}

std::span<Gadget::Kind const> Gadget::Kinds() { return s_kinds; }

Gadget::Kind const* Gadget::Find(QString const& id)
{
    for (auto const& kind : s_kinds) {
        if (id == QLatin1String(kind.id))
            return &kind;
    }
    return nullptr;
}

QList<Gadget::Entry> Gadget::Load()
{
    auto const file = ConfigFile::Load(File());
    auto const order = file ? file->Get("Sidebar", "Gadgets") : std::nullopt;
    if (!order)
        return { { 1, QStringLiteral("Clock") }, { 2, QStringLiteral("SlideShow") }, { 3, QStringLiteral("Feeds") } }; // as in Windows
    QList<Entry> entries;
    for (auto const& text : QString::fromStdString(*order).split(QLatin1Char(','), Qt::SkipEmptyParts)) {
        int const number = text.toInt();
        // Before anybody changed something, the first three have no section.
        static constexpr char const* usual[] = { "Clock", "SlideShow", "Feeds" };
        auto const kind = QString::fromStdString(file->Get(Section(number), "Kind").value_or(number >= 1 && number <= 3 ? usual[number - 1] : ""));
        if (number > 0 && Find(kind) && entries.size() < 50)
            entries << Entry { number, kind };
    }
    return entries;
}

void Gadget::Save(QList<Entry> const& entries)
{
    auto file = ConfigFile::Load(File()).value_or(ConfigFile {});
    QStringList order;
    for (auto const& entry : entries) {
        order << QString::number(entry.number);
        file.Set(Section(entry.number), "Kind", entry.kind.toStdString());
    }
    file.Set("Sidebar", "Gadgets", order.join(QLatin1Char(',')).toStdString());
    // What nobody shows any more
    for (int number = 1; number < 1000; ++number) {
        if (order.contains(QString::number(number)))
            continue;
        for (auto const& key : file.Keys(Section(number)))
            file.Remove(Section(number), key);
    }
    file.Save(File());
}

Gadget::Gadget(int number, QSize size)
    : m_number(number)
{
    setFixedSize(size);
}

QString Gadget::Option(char const* key, QString const& fallback) const
{
    auto const file = ConfigFile::Load(File());
    auto const value = file ? file->Get(Section(m_number), key) : std::nullopt;
    return value ? QString::fromStdString(*value) : fallback;
}

void Gadget::SetOption(char const* key, QString const& value)
{
    auto file = ConfigFile::Load(File()).value_or(ConfigFile {});
    file.Set(Section(m_number), key, value.toStdString());
    file.Save(File());
}

}
