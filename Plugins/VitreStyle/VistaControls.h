// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreTheme/Theme.h>

#include <QHash>
#include <QObject>
#include <QPainter>
#include <QPointer>
#include <QTimer>

class QStyleOptionMenuItem;
class QStyleOptionProgressBar;
class QStyleOptionSlider;

namespace Vitre {

// Whether the visual style has the parts that came with Windows Vista.
bool HasVistaControls(Theme const&);

// In Windows Vista, controls change their look slowly. This remembers what each
// one looked like, and paints it again until it has arrived. The visual style has
// the times.
class Fader final : public QObject {
    Q_OBJECT
public:
    Fader();

    // `key` tells the parts of a widget from each other, for example the arrows of
    // a scrollbar. The default button of a window never comes to rest.
    void Draw(QPainter&, QRect const&, QWidget const*, int key, char const* part, int state);
    // A part of a scrollbar, whose states have the same times whatever they are called.
    // They are normal, hot, pressed, disabled, and the pointer elsewhere on the bar.
    void DrawScrollPart(QPainter&, QRect const&, QWidget const*, int key, char const* part, int state, int kind);
    void Clear();

private:
    struct Fade {
        int kind { 0 }; // of a part of a scrollbar
        int from { 0 };
        int to { 0 };
        qint64 start { 0 };
        int duration { 0 };
    };
    int DurationOf(char const* part, int from, int to);
    void Step();
    void Draw(QPainter&, QRect const&, QWidget const*, int key, char const* part, int state, int kind);

    QHash<QPair<QWidget const*, int>, Fade> m_fades;
    bool m_isOn { true };
    QHash<QByteArray, QList<int>> m_durations; // the lists of the style, by part
    QTimer m_timer;
};

// Progress bars: the green slides on to each new value, and a gleam runs over it from
// time to time.
class Progress final : public QObject {
    Q_OBJECT
public:
    Progress();
    // All of the bar, with its frame
    void Draw(QPainter&, QStyleOptionProgressBar const&, QWidget const*);

private:
    struct Bar {
        double shown { 0 }; // from 0 to 1
        qint64 last { 0 };
        qint64 begin { 0 }; // of the gleam
        QPointer<QWidget const> widget;
    };
    void Step();

    QHash<QWidget const*, Bar> m_bars;
    QTimer m_timer;
};

// Menus. The frame around them is three pixels wide.
static constexpr int VistaMenuItemHeight = 22;
bool HasSevenMenus(Theme const&);
static constexpr int VistaMenuSeparatorHeight = 7;
int VistaMenuTextLeft(Theme const&);
static constexpr int VistaMenuEndWidth = 20;
void DrawVistaMenuPanel(QPainter&, QRect const&, Theme const&, bool hasGutter);
void DrawVistaMenuSeparator(QPainter&, QRect const&, Theme const&);
// All but the text. Returns the color of that.
QColor DrawVistaMenuItem(QPainter&, QStyleOptionMenuItem const&, Theme const&);

// A slider, whose thumb points to the marks if there are any
void DrawVistaSlider(QPainter&, QStyleOptionSlider const&, QRect const& thumb, Theme const&, bool isHeld);

}
