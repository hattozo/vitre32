// SPDX-License-Identifier: BSD-2-Clause
#include "Saver.h"

#include <LibVitreCore/XdgPaths.h>

#include <QCoreApplication>
#include <QRandomGenerator>

namespace Vitre {

static QString Tr(char const* text) { return QCoreApplication::translate("ScreenSavers", text); }

double RandomIn(double from, double to) { return from + QRandomGenerator::global()->generateDouble() * (to - from); }

QList<Saver::Kind> Saver::Kinds()
{
    auto const make = [](std::initializer_list<std::pair<char const*, char const*>> all) {
        QList<Kind> kinds;
        for (auto const& [id, name] : all) {
            if (qstrcmp(id, "Maze") != 0 || Savers::HasMaze())
                kinds << Kind { QString::fromLatin1(id), Tr(name) };
        }
        return kinds;
    };
    if (XdgPaths::Edition() == "2000")
        return make({ { "FlowerBox", "3D FlowerBox" }, { "FlyingObjects", "3D Flying Objects" }, { "Maze", "3D Maze" }, { "Pipes", "3D Pipes" }, { "Text", "3D Text" }, { "Beziers", "Beziers" }, { "Blank", "Blank Screen" }, { "Logon", "Logon Screen Saver" }, { "Marquee", "Marquee Display" }, { "Mystify", "Mystify" }, { "Starfield", "Starfield Simulation" } });
    if (XdgPaths::Edition() == "XP")
        return make({ { "FlowerBox", "3D FlowerBox" }, { "FlyingObjects", "3D Flying Objects" }, { "Pipes", "3D Pipes" }, { "Text", "3D Text" }, { "Beziers", "Beziers" }, { "Blank", "Blank" }, { "Marquee", "Marquee" }, { "Pictures", "My Pictures Slideshow" }, { "Mystify", "Mystify" }, { "Starfield", "Starfield" }, { "Logon", "Windows XP" } });
    return make({ { "Text", "3D Text" }, { "Blank", "Blank" }, { "Bubbles", "Bubbles" }, { "Mystify", "Mystify" }, { "Pictures", "Photos" }, { "Ribbons", "Ribbons" } });
}

std::unique_ptr<Saver> Saver::Make(QString const& id, ConfigFile const& settings)
{
    bool isKnown = false;
    for (auto const& kind : Kinds())
        isKnown = isKnown || kind.id == id;
    if (!isKnown)
        return {};
    SaverValues const values { id, settings };
    auto saver = Savers::MakeSolid(id, values);
    return saver ? std::move(saver) : Savers::MakeFlat(id, values);
}

QList<SaverOption> SaverOptions(QString const& id)
{
    using Type = SaverOption::Type;
    if (id == QLatin1String("Pipes"))
        return { { Type::Choice, "Joints", QT_TRANSLATE_NOOP("ScreenSavers", "&Joint type:"), 0, 2, "0", { Tr("Elbow"), Tr("Ball"), Tr("Mixed") } }, { Type::Switch, "Several", QT_TRANSLATE_NOOP("ScreenSavers", "&Several pipes at once"), 0, 1, "1" }, { Type::Number, "Speed", QT_TRANSLATE_NOOP("ScreenSavers", "S&peed (1-10):"), 1, 10, "5" } };
    if (id == QLatin1String("Maze")) {
        QStringList const surfaces { Tr("Brick"), Tr("Wood"), Tr("Tiles"), Tr("Swirls"), Tr("Bulbs"), Tr("Branches"), Tr("Curls") };
        return { { Type::Choice, "Walls", QT_TRANSLATE_NOOP("ScreenSavers", "&Walls:"), 0, 6, "0", surfaces }, { Type::Choice, "Floor", QT_TRANSLATE_NOOP("ScreenSavers", "&Floor:"), 0, 6, "1", surfaces }, { Type::Choice, "Ceiling", QT_TRANSLATE_NOOP("ScreenSavers", "C&eiling:"), 0, 6, "2", surfaces }, { Type::Switch, "Map", QT_TRANSLATE_NOOP("ScreenSavers", "Maze &overlay"), 0, 1, "0" } };
    }
    if (id == QLatin1String("Text") && XdgPaths::IsSince("XP"))
        return { { Type::Text, "Words", QT_TRANSLATE_NOOP("ScreenSavers", "&Custom Text:"), 0, 0, XdgPaths::Edition() == "7" ? "Windows 7" : XdgPaths::Edition() == "Vista" ? "Windows Vista" : "Windows XP" }, { Type::Switch, "Time", QT_TRANSLATE_NOOP("ScreenSavers", "Show the t&ime instead"), 0, 1, "0" }, { Type::Choice, "Motion", QT_TRANSLATE_NOOP("ScreenSavers", "Rotation t&ype:"), 0, 4, "1", { Tr("None"), Tr("Spin"), Tr("See-saw"), Tr("Wobble"), Tr("Tumble") } }, { Type::Choice, "Surface", QT_TRANSLATE_NOOP("ScreenSavers", "S&urface style:"), 0, 2, "0", { Tr("Reflection"), Tr("Texture"), Tr("Solid Color") } }, { Type::Number, "Size", QT_TRANSLATE_NOOP("ScreenSavers", "Si&ze (1-10):"), 1, 10, "10" }, { Type::Number, "Speed", QT_TRANSLATE_NOOP("ScreenSavers", "Rotation s&peed (1-20):"), 1, 20, "10" } };
    if (id == QLatin1String("Text"))
        return { { Type::Text, "Words", QT_TRANSLATE_NOOP("ScreenSavers", "&Text:"), 0, 0, "Microsoft Windows" }, { Type::Switch, "Time", QT_TRANSLATE_NOOP("ScreenSavers", "Show the t&ime instead"), 0, 1, "0" }, { Type::Choice, "Motion", QT_TRANSLATE_NOOP("ScreenSavers", "&Motion:"), 0, 3, "1", { Tr("None"), Tr("Spin"), Tr("See-saw"), Tr("Tumble") } }, { Type::Number, "Size", QT_TRANSLATE_NOOP("ScreenSavers", "Si&ze (1-10):"), 1, 10, "5" }, { Type::Number, "Speed", QT_TRANSLATE_NOOP("ScreenSavers", "S&peed (1-10):"), 1, 10, "5" } };
    if (id == QLatin1String("FlowerBox"))
        return { { Type::Choice, "Shape", QT_TRANSLATE_NOOP("ScreenSavers", "Sha&pe:"), 0, 1, "0", { Tr("Cube"), Tr("Tetrahedron") } }, { Type::Switch, "Spin", QT_TRANSLATE_NOOP("ScreenSavers", "&Spin"), 0, 1, "1" }, { Type::Switch, "Bloom", QT_TRANSLATE_NOOP("ScreenSavers", "&Bloom"), 0, 1, "1" }, { Type::Switch, "OneColor", QT_TRANSLATE_NOOP("ScreenSavers", "&One color"), 0, 1, "0" }, { Type::Number, "Size", QT_TRANSLATE_NOOP("ScreenSavers", "Si&ze (1-10):"), 1, 10, "5" } };
    if (id == QLatin1String("FlyingObjects"))
        return { { Type::Choice, "Style", QT_TRANSLATE_NOOP("ScreenSavers", "&Style:"), 0, 2, "0", { Tr("Windows Logo"), Tr("Ribbon"), Tr("Two Ribbons") } }, { Type::Number, "Size", QT_TRANSLATE_NOOP("ScreenSavers", "Si&ze (1-10):"), 1, 10, "5" } };
    if (id == QLatin1String("Beziers"))
        return { { Type::Number, "Lines", QT_TRANSLATE_NOOP("ScreenSavers", "&Lines (1-100):"), 1, 100, "60" }, { Type::Number, "Curves", QT_TRANSLATE_NOOP("ScreenSavers", "&Curves (1-10):"), 1, 10, "4" }, { Type::Number, "Speed", QT_TRANSLATE_NOOP("ScreenSavers", "S&peed (1-10):"), 1, 10, "5" } };
    if (id == QLatin1String("Mystify"))
        return { { Type::Number, "Lines1", QT_TRANSLATE_NOOP("ScreenSavers", "Lines of polygon &1:"), 0, 40, "15" }, { Type::Number, "Lines2", QT_TRANSLATE_NOOP("ScreenSavers", "Lines of polygon &2:"), 0, 40, "6" }, { Type::Number, "Speed", QT_TRANSLATE_NOOP("ScreenSavers", "S&peed (1-10):"), 1, 10, "5" } };
    if (id == QLatin1String("Starfield"))
        return { { Type::Number, "Speed", QT_TRANSLATE_NOOP("ScreenSavers", "&Warp speed (1-10):"), 1, 10, "8" }, { Type::Number, "Density", QT_TRANSLATE_NOOP("ScreenSavers", "Number of &stars (10-200):"), 10, 200, "50" } };
    if (id == QLatin1String("Marquee"))
        return { { Type::Text, "Text", QT_TRANSLATE_NOOP("ScreenSavers", "&Text:"), 0, 0, "Your text goes here." }, { Type::Color, "Color", QT_TRANSLATE_NOOP("ScreenSavers", "Text &color:"), 0, 0, "#ff00ff" }, { Type::Color, "Background", QT_TRANSLATE_NOOP("ScreenSavers", "&Background color:"), 0, 0, "#000080" }, { Type::Number, "Size", QT_TRANSLATE_NOOP("ScreenSavers", "Si&ze (8-200):"), 8, 200, "32" }, { Type::Choice, "Place", QT_TRANSLATE_NOOP("ScreenSavers", "&Position:"), 0, 1, "0", { Tr("Centered"), Tr("Random") } }, { Type::Number, "Speed", QT_TRANSLATE_NOOP("ScreenSavers", "S&peed (1-10):"), 1, 10, "5" } };
    if (id == QLatin1String("Pictures"))
        return { { Type::Folder, "Folder", QT_TRANSLATE_NOOP("ScreenSavers", "Use &pictures in this folder:") }, { Type::Number, "Seconds", QT_TRANSLATE_NOOP("ScreenSavers", "&Seconds for each picture:"), 3, 180, "6" }, { Type::Number, "Size", QT_TRANSLATE_NOOP("ScreenSavers", "&How big pictures may be (percent):"), 25, 100, "90" }, { Type::Switch, "Stretch", QT_TRANSLATE_NOOP("ScreenSavers", "Stretch s&mall pictures"), 0, 1, "0" }, { Type::Switch, "Names", QT_TRANSLATE_NOOP("ScreenSavers", "Show &file names"), 0, 1, "0" }, { Type::Switch, "Fade", QT_TRANSLATE_NOOP("ScreenSavers", "&Use transition effects between pictures"), 0, 1, "1" } };
    return {};
}

static SaverOption const* Find(QList<SaverOption> const& all, char const* key)
{
    for (auto const& option : all) {
        if (qstrcmp(option.key, key) == 0)
            return &option;
    }
    return nullptr;
}

QString SaverValues::Text(char const* key) const
{
    auto const options = SaverOptions(id);
    auto const* option = Find(options, key);
    return QString::fromStdString(settings.Get("ScreenSaver", id.toStdString() + key).value_or(option ? option->usual : ""));
}

int SaverValues::Number(char const* key) const
{
    auto const options = SaverOptions(id);
    auto const* option = Find(options, key);
    if (!option)
        return 0;
    bool isGood = false;
    int const value = Text(key).toInt(&isGood);
    return std::clamp(isGood ? value : QByteArray(option->usual).toInt(), option->least, option->most);
}

}
