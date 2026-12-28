// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QPixmap>
#include <QWidget>

#include <functional>
#include <span>

namespace Vitre {

// A picture of Microsoft's gadgets, such as "Clock/trad.png", from the user's ISO.
// Null without one.
QPixmap GadgetPicture(QString const& name);
// The same for one of the program itself, such as "Close"
QPixmap SidebarPicture(char const* name);

// Text as in the originals, which are pages of Internet Explorer: the size is that of the
// letters in pixels, and the top that of the line, not of the letters. Too long ones end
// with three dots. Returns how wide it is.
struct GadgetFont {
    int size;
    QColor color;
    bool isBold { false };
    char const* family { nullptr }; // Segoe UI
    bool isItalic { false };
    double spacing { 0 }; // more between the letters
};
QFont ToQFont(GadgetFont const&);
int DrawLine(QPainter&, QRect const&, Qt::Alignment, QString const&, GadgetFont const&);
// A hand that turns around the middle of its picture, with its shadow
void DrawHand(QPainter&, QPixmap const&, QPointF middle, double degrees);

// One of the small programs in the Sidebar of Windows Vista, or on the desktop. What the
// user chose for each is in Sidebar.ini.
class Gadget : public QWidget {
    Q_OBJECT
public:
    struct Kind {
        char const* id;
        char const* name;
        char const* description;
        char const* picture;  // of ours, if the import has no icon for it
        char const* required; // a picture that it can't be without, or null
        Gadget* (*make)(int number);
        bool isOnlyInVista { false };
        bool usesInternet { false };
    };
    static std::span<Kind const> Kinds();
    static Kind const* Find(QString const& id);
    // Whether this version of Windows has it, and the import its pictures
    static bool IsThere(Kind const&);
    static QPixmap IconOf(Kind const&); // 64x64 or less, for the gallery
    static QString NameOf(Kind const&);

    // Which ones there are, those in the Sidebar from top to bottom
    struct Entry {
        int number { 0 };
        QString kind;
        bool isDocked { true };
        QPoint place {}; // on the main screen, of those that aren't
        bool operator==(Entry const&) const = default;
    };
    static QList<Entry> Load();
    static void Save(QList<Entry> const&);
    static int FreeNumber(); // for a new one

    int Number() const { return m_number; }
    // In the Sidebar all are small. On the desktop they are large, in Windows 7 if the
    // user wants that. Some have only one size.
    bool IsLarge() const { return m_isLarge; }
    void SetLarge(bool);
    bool HasSizes() const { return m_small != m_large; }

    // What its window with the options shows, and what OK does
    struct Options {
        QWidget* page { nullptr };
        std::function<void()> accept;
    };
    virtual bool HasOptions() const { return false; }
    virtual Options MakeOptions() { return {}; }
    // The pointer is over it, or no longer
    virtual void SetHovered(bool) { }
    // Whether dragging from there moves it, and is not for what is below the pointer
    virtual bool CanDragFrom(QPoint) const { return true; }

    QString Option(char const* key, QString const& fallback = {}) const;
    void SetOption(char const* key, QString const& value);

Q_SIGNALS:
    void OptionsWanted(); // from within it

protected:
    Gadget(int number, QSize small, QSize large = {});
    virtual void Resized() { } // it is large now, or small
    void ChangeSizes(QSize small, QSize large); // for those that grow

private:
    int m_number;
    QSize m_small;
    QSize m_large;
    bool m_isLarge { false };
};

// Asks for something in the Internet, telling nothing about the user, and gives up on
// answers that are too large. `then` gets nothing if it fails, and is not called once
// `context` is gone.
void Download(QObject* context, QUrl const&, std::function<void(QByteArray const&)> then);

Gadget* MakeClockGadget(int);
Gadget* MakeSlideShowGadget(int);
Gadget* MakeFeedGadget(int);
Gadget* MakeCpuGadget(int);
Gadget* MakeCalendarGadget(int);
Gadget* MakeNotesGadget(int);
Gadget* MakeWeatherGadget(int);
Gadget* MakeCurrencyGadget(int);
Gadget* MakeStocksGadget(int);
Gadget* MakeContactsGadget(int);
Gadget* MakePuzzleGadget(int);

}
