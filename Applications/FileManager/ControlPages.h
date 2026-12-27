// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreShell/Launcher.h>

#include <QAbstractScrollArea>
#include <QVariantAnimation>
#include <QIcon>

#include <functional>

class QProcess;

namespace Vitre {

class SettingsPage;

// The Control Panel of Windows Vista: its home with the categories, a page for
// each of them, and those pages that take the place of a dialog. Which one is
// shown is what comes after "control:/" in the address.
class ControlPages final : public QAbstractScrollArea {
    Q_OBJECT
public:
    explicit ControlPages(Launcher&);
    ~ControlPages() override;

    struct Category {
        QString id;
        QString name;
        QIcon icon;
    };
    static QList<Category> Categories();
    static QString NameOf(QString const& page);
    static QString ParentOf(QString const& page);
    static QIcon IconOf(QString const& page);
    static bool Exists(QString const& page);
    // Pages that belong to Explorer itself, such as its libraries
    static bool IsElsewhere(QString const& page);

    void SetPage(QString const& page);
    // Shows what fits to it, from all categories.
    void SetFilter(QString const&);
    // For the classic view, which has other icons beside it
    void ShowOnlyPane();
    int ItemCount() const;
    void AddLibrary(); // in the page with all of them // of a page that looks like a folder

Q_SIGNALS:
    void Chosen(QString const& page);
    void ClassicViewWanted();
    void FolderOptionsWanted();

protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override { Arrange(); }
    void mouseMoveEvent(QMouseEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    bool viewportEvent(QEvent*) override;
    void scrollContentsBy(int, int) override;

private:
    using Action = std::function<void()>;
    struct Task {
        QString text;
        Action action;
        bool needsRoot { false }; // has the shield
    };
    struct Applet {
        QString category;
        QString name;
        QIcon icon;
        Action action;
        QList<Task> tasks;
    };
    // Everything on a page is one of these.
    struct Item {
        enum class Kind { Text, Icon, Line, Picture } kind { Kind::Text };
        QRect area;
        QString text {};
        QFont font {};
        QColor color {};
        QColor hot {}; // of a link
        QIcon icon {};
        Action action {};
        bool isInPane { false }; // at the left, which doesn't scroll
    };
    QList<Applet> Applets() const;
    void Arrange();
    void ArrangePane();
    void ArrangeHome();
    void ArrangeAll();
    void AddTriangle(int x, int y);
    void OpenViewMenu();
    bool HasPaneNow() const;
    int Aside() const;
    void ArrangeApplets(QList<Applet> const&);
    void ArrangePersonalization();
    void ArrangeSystem();
    void ArrangeInner();
    void ArrangeDevices();
    void ArrangeDefaults();
    int PaneSpace() const;
    void ArrangeNetwork();
    void AskNetwork();
    // Adds text that may take several lines, and returns the row below it.
    int Write(QString const&, int x, int y, int width, QFont const&, QColor const&, Action = {}, QColor const& hot = {});
    void AddPaneLinks(QString const& title, QList<Task> const&, QString const& below, QList<Task> const&);
    int AddTitle(QString const&);
    int AddHeading(QString const&, int y);
    int ItemAt(QPoint) const;
    QPoint OnPage(QPoint at) const;
    Action Page(char const*);
    static Action Run(QStringList);

    Launcher& m_launcher;
    QString m_page;
    QString m_filter;
    QList<Item> m_items;
    QList<QRect> m_sections; // of the home, which light up as a whole
    int m_height { 0 };
    int m_hovered { -1 };
    int m_pressed { -1 };
    int m_focused { -1 };
    int m_section { -1 };
    QVariantAnimation m_slide;
    QProcess* m_asking { nullptr };
    bool m_hasInternet { false };
    bool m_onlyPane { false };
    SettingsPage* m_inner { nullptr }; // a page with controls
};

}
