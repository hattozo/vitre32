// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreShell/Thumbnails.h>

#include <LibVitreShell/Libraries.h>
#include <LibVitreShell/Places.h>

#include <QElapsedTimer>
#include <QTimer>
#include <QAction>
#include <QIcon>
#include <QPointer>
#include <QWidget>

#include <functional>

class QLineEdit;
class QMenu;
class QTabBar;
class QSlider;
class QVBoxLayout;

namespace Vitre {

// What is around the files in Explorer of Windows Vista. All places and colors
// are measured there or come from its style.

// Whether Explorer looks like that, by the visual style
bool HasVistaExplorer();
// Whether it is drawn as with "Windows Standard" and "Windows Classic"
bool IsClassicExplorer();
// The band below the address with the tabs, which is only there with more than one
QWidget* CreateTabBand(QTabBar&);

// The pages of the Control Panel, which only Explorer has. The bar with the address knows
// them by these, and without them there is none.
struct ControlPlaces {
    struct Category {
        QString id;
        QString name;
        QIcon icon;
    };
    std::function<bool(QString const&)> isElsewhere { [](QString const& page) { return page.startsWith(QLatin1String("Librar")); } };
    std::function<QString(QString const&)> parentOf { [](QString const& page) { return page.startsWith(QLatin1String("Library-")) ? QStringLiteral("Libraries") : QString(); } };
    std::function<QString(QString const&)> nameOf { [](QString const& page) { return NameOfPlace(ControlPlace + page); } };
    std::function<QIcon(QString const&)> iconOf { [](QString const& page) { return IconOfPlace(ControlPlace + page); } };
    std::function<QList<Category>()> categories { [] { return QList<Category>(); } };
};
ControlPlaces& ControlNames();

// The places from the root to here, each with a list of what else is there. A
// click on the free space lets the user type.
class BreadcrumbBar final : public QWidget {
    Q_OBJECT
public:
    BreadcrumbBar();
    // `library` if the folder is shown as a part of one
    void SetPath(QString const&, std::optional<Library> const& library = {});
    void Edit();
    void SetHistory(QStringList const& places) { m_history = places; }
    // "Search Results in Documents" instead of the places
    void ShowSearch(QString const& place);
    // The green that fills the address while something loads that takes its time
    void Begin();
    void Finish(bool atOnce = false);
    bool IsBusy() const { return m_busy.isValid() && !m_finished.isValid(); }

Q_SIGNALS:
    void Chosen(QString const& path);
    void RefreshWanted();
    void StopWanted();

protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override { Arrange(); }
    void mousePressEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void leaveEvent(QEvent*) override;
    bool eventFilter(QObject*, QEvent*) override;
    bool event(QEvent*) override;

private:
    struct Crumb {
        QString path;
        QString name;
        int x { 0 };
        int nameWidth { 0 }; // 0 if only the arrow is shown
        int width { 0 };
    };
    enum Part { Nothing, Name, Arrow, History, Refresh };
    struct Place {
        Part part { Nothing };
        int crumb { -1 };
        bool operator==(Place const&) const = default;
    };
    void Arrange();
    Place PlaceAt(QPoint) const;
    QRect HistoryArea() const;
    QRect RefreshArea() const;
    void OpenMenu(Place);
    void FillWith(QMenu&, QString const& directory, QString const& current);

    void DrawProgress(QPainter&) const;
    double Filled() const; // in pixels
    QElapsedTimer m_busy;
    QElapsedTimer m_finished;
    double m_filledThen { 0 };
    QTimer m_frames;
    bool m_isSearch { false };
    QString m_path;
    QList<Crumb> m_crumbs;
    int m_first { 0 }; // what is before it is in the list of the first arrow
    QStringList m_history;
    Place m_hovered;
    Place m_pressed;
    Place m_open;
    QLineEdit* m_edit;
};

// "Search", which looks as one types.
class SearchField final : public QWidget {
    Q_OBJECT
public:
    SearchField();
    QString Text() const;
    void Clear(); // without telling anyone
    void SetHint(QString const&);
    void SetPlace(QString const& name); // where it searches, which only Windows 7 says

Q_SIGNALS:
    void Changed(QString const& text);
    void Entered();

protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void enterEvent(QEnterEvent*) override { update(); }
    void leaveEvent(QEvent*) override { update(); }
    bool eventFilter(QObject*, QEvent*) override;

private:
    QRect Glyph() const;
    QLineEdit* m_edit;
    QString m_label { tr("Search") };
};

// The strip of glass below the title, with all of that in it. The compositor
// makes the glass, and draws no title then.
class NavigationBar final : public QWidget {
    Q_OBJECT
public:
    static constexpr int Height = 33;
    static constexpr int ClassicHeight = 36;

    // `fillHistory` fills the menu of the arrow beside the round buttons.
    NavigationBar(QAction* back, QAction* forward, std::function<void(QMenu&)> fillHistory);
    BreadcrumbBar& Address() { return *m_address; }
    SearchField& Search() { return *m_search; }

protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void leaveEvent(QEvent*) override;
    bool event(QEvent*) override;

private:
    enum Button { None = -1, Back, Forward, Menu };
    static QRect AreaOf(Button);
    Button ButtonAt(QPoint) const;
    void Fit(); // to the visual style

    QAction* m_back;
    QAction* m_forward;
    std::function<void(QMenu&)> m_fillHistory;
    BreadcrumbBar* m_address;
    SearchField* m_search;
    Button m_hovered { None };
    Button m_pressed { None };
};

// Organize, Views and what can be done with the files that are selected
class CommandBar final : public QWidget {
    Q_OBJECT
public:
    static constexpr int Height = 31;

    struct Command {
        QIcon icon;
        QString text;
        std::function<void()> action {}; // or only a menu
        std::function<void(QMenu&)> menu {};
    };
    CommandBar();
    // The first ones always stay, and those that don't fit are behind an arrow.
    void SetCommands(QList<Command>);
    void SetHelp(std::function<void()>);
    void SetPreview(std::function<void()>); // shows and hides the preview, in Windows 7
    // Instead of a menu
    void SetPopup(int command, std::function<QWidget*(QPoint)>);

protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void leaveEvent(QEvent*) override;
    bool event(QEvent*) override;

private:
    struct Place {
        QRect area;
        int split { 0 }; // where the arrow begins, or 0
    };
    enum { More = 1000, Help = 1001, Preview = 1002 };
    QRect PreviewArea() const;
    std::function<void()> m_preview;
    int At(QPoint, bool* onArrow = nullptr) const;
    void Open(int, bool onArrow);
    void Arrange();
    void Popup(int, std::function<void(QMenu&)> const&);

    QList<Command> m_commands;
    QList<Place> m_places;
    QRect m_more;
    std::function<void()> m_help;
    int m_withPopup { -1 };
    std::function<QWidget*(QPoint)> m_popup;
    int m_hovered { -1 };
    bool m_onArrow { false };
    int m_open { -1 };
    bool m_isPressed { false };
};

// How large the files are shown: a slider beside the names of the sizes
class ViewsPopup final : public QWidget {
    Q_OBJECT
public:
    enum View { ExtraLarge, Large, Medium, Small, List, Details, Tiles, Count };
    ViewsPopup(View current, QWidget* parent);
    static QIcon IconOf(View, bool forBar);
    static QString NameOf(View);

Q_SIGNALS:
    void Chosen(int view);

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void leaveEvent(QEvent*) override;
    void keyPressEvent(QKeyEvent*) override;

private:
    int At(QPoint) const;
    View m_view;
    int m_hovered { -1 };
    bool m_dragging { false };
};

// The places at the upper left, and below them the title of the tree
class LinksPane final : public QWidget {
    Q_OBJECT
public:
    LinksPane();
    struct Link {
        QIcon icon;
        QString name; // empty for some space
        QString path;
        bool isHeading { false }; // of a group, in Windows 7
        bool isHere { false };    // what the window shows
        bool isFavorite { false };
    };
    // `here` is the place that can be added to the favorites.
    void SetLinks(QList<Link>, QString const& here = {});

    QPoint DroppedAt() const { return m_droppedAt; } // on the screen

Q_SIGNALS:
    void Chosen(QString const& path);
    void Dropped(QStringList const& files, QString const& directory, bool move);
    void FavoritesChanged();

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void contextMenuEvent(QContextMenuEvent*) override;
    void leaveEvent(QEvent*) override;
    void dragEnterEvent(QDragEnterEvent*) override;
    void dragMoveEvent(QDragMoveEvent*) override;
    void dropEvent(QDropEvent*) override;
    void dragLeaveEvent(QDragLeaveEvent*) override
    {
        m_hovered = -1;
        m_insert = -1;
        update();
    }
    QString PlaceOf(int row) const;
    QPoint m_droppedAt;

private:
    int At(QPoint) const;
    QList<Link> m_links; // without those of closed groups
    QList<Link> m_all;
    QStringList m_closed; // groups, by name
    void Hide();
    QRect RowAt(int) const;
    // Before which row of the favorites something would be put, or -1
    int InsertAt(QPoint, QStringList const& places, bool isFolderPossible) const;
    void Toggle(int row);
    void Rename(int row);
    void Changed();

    QString m_here;
    int m_hovered { -1 };
    int m_insert { -1 };
    QPoint m_pressedAt;
    int m_pressed { -1 };
};

// "Folders", which shows and hides the tree
class FoldersTitle final : public QWidget {
    Q_OBJECT
public:
    FoldersTitle();
    void SetOpen(bool);

Q_SIGNALS:
    void Clicked();

protected:
    void paintEvent(QPaintEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void enterEvent(QEnterEvent*) override { update(); }
    void leaveEvent(QEvent*) override { update(); }

private:
    bool m_isOpen { true };
};

// What is selected, at the bottom
class DetailsPane final : public QWidget {
    Q_OBJECT
public:
    struct Contents {
        QIcon icon;
        QString picture; // whose small version is shown instead
        QString title;
        QString subtitle;
        struct Field {
            QString label;
            QString value;
            double part { -1 }; // of a bar, if not negative
        };
        QList<Field> fields;
    };
    DetailsPane();
    void Set(Contents);

protected:
    void paintEvent(QPaintEvent*) override;

private:
    void PaintVistaBack(QPainter&);
    Contents m_contents;
    Thumbnails m_thumbnails;
};

// A picture or the beginning of a text, at the right
class PreviewPane final : public QWidget {
    Q_OBJECT
public:
    PreviewPane();
    void Set(QString const& path);

protected:
    void paintEvent(QPaintEvent*) override;

private:
    QString m_path;
    QString m_text;
    Thumbnails m_thumbnails;
};

}
