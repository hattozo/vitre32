// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QPixmap>
#include <QWidget>

#include <span>

namespace Vitre {

// A picture of Microsoft's gadgets, such as "Clock/trad.png", from the user's ISO.
// Null without one.
QPixmap GadgetPicture(QString const& name);

// One of the small programs in the Sidebar. They only share the look with those of
// Windows Vista. What the user chose for each is in Sidebar.ini.
class Gadget : public QWidget {
    Q_OBJECT
public:
    struct Kind {
        char const* id;
        char const* name;
        char const* description;
        char const* picture; // for the gallery
        Gadget* (*make)(int number);
    };
    static std::span<Kind const> Kinds();
    static Kind const* Find(QString const& id);

    // Which ones there are, from top to bottom
    struct Entry {
        int number;
        QString kind;
    };
    static QList<Entry> Load();
    static void Save(QList<Entry> const&);

    int Number() const { return m_number; }
    virtual bool HasOptions() const { return false; }
    virtual void ShowOptions() { }
    // The pointer is over it, or no longer
    virtual void SetHovered(bool) { }

protected:
    Gadget(int number, QSize);
    QString Option(char const* key, QString const& fallback = {}) const;
    void SetOption(char const* key, QString const& value);

private:
    int m_number;
};

Gadget* MakeClockGadget(int);
Gadget* MakeSlideShowGadget(int);
Gadget* MakeFeedGadget(int);
Gadget* MakeCpuGadget(int);
Gadget* MakeCalendarGadget(int);
Gadget* MakeNotesGadget(int);

}
