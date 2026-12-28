// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreCore/ConfigFile.h>

#include <QList>
#include <QPainter>
#include <QString>

#include <memory>

namespace Vitre {

// A screen saver: something that moves, on black. Its settings are keys of [ScreenSaver]
// that begin with its id, such as MarqueeText.
class Saver {
public:
    virtual ~Saver() = default;
    virtual void Resize(QSize) = 0; // before anything else; it begins anew
    virtual void Step(double seconds) = 0;
    virtual void Paint(QPainter&) = 0;
    virtual int FramesPerSecond() const { return 30; }

    struct Kind {
        QString id;
        QString name;
    };
    static QList<Kind> Kinds(); // of the version of now, without "(None)"
    // Null for one that this version doesn't know.
    static std::unique_ptr<Saver> Make(QString const& id, ConfigFile const& settings);
};

// What can be set, and the window for that
struct SaverOption {
    enum class Type { Number, Text, Switch, Color, Choice, Folder } type;
    char const* key;
    char const* label;
    int least { 0 };
    int most { 0 };
    char const* usual { "" };
    QStringList choices {};
};
QList<SaverOption> SaverOptions(QString const& id);

// Reads one of them
struct SaverValues {
    QString id;
    ConfigFile const& settings;
    int Number(char const* key) const;
    QString Text(char const* key) const;
    bool IsOn(char const* key) const { return Number(key) != 0; }
};

double RandomIn(double from, double to);

namespace Savers {
std::unique_ptr<Saver> MakeFlat(QString const& id, SaverValues const&);
std::unique_ptr<Saver> MakeSolid(QString const& id, SaverValues const&);
std::unique_ptr<Saver> MakeMaze(SaverValues const&);
bool HasMaze(); // only with the pictures of the original
}

}
