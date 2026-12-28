// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QIcon>
#include <QList>
#include <QMainWindow>
#include <QPointer>
#include <QWidget>

#include <functional>

class QFrame;
class QLabel;
class QMenu;
class QSplitter;
class QStackedWidget;
class QTabBar;
class QToolBar;
class QTreeWidget;
class QTreeWidgetItem;
class QVBoxLayout;

namespace Vitre {

// What a place in the tree shows. Its actions() are those of the "Action" menu and of the
// pane at the right, where the ones with OfItem are listed below the chosen item.
class ConsolePage : public QWidget {
    Q_OBJECT
public:
    static constexpr char OfItem[] = "vitreOfItem";
    static constexpr char OnBar[] = "vitreOnBar"; // also in the toolbar

    // An extended one has the band with its name, a description at the left, and tabs to
    // leave that out.
    explicit ConsolePage(bool isExtended);
    void SetContent(QWidget*);
    void SetTitle(QString const&, QIcon const&);
    void SetExtended(bool);
    bool HasDescription() const { return m_tabs; }
    virtual void Refresh() { }
    virtual bool HasRefresh() const { return false; } // as a button
    virtual bool HasOwnTools() const { return false; } // after which there is no other
    void SetRowHeights(QTreeWidget&) const;
    virtual QString ItemName() const { return {}; }

Q_SIGNALS:
    void Changed();                // its actions, or what is chosen
    void Says(QString const&);     // in the status bar
    void Wants(QString const& id); // another place

protected:
    void SetAbout(QString const& html);
    void RemoveFrame(); // for content that has frames of its own
    virtual void Clicked(QString const&) { } // a link of the description
    QAction* Add(QString const& text, char const* icon, std::function<void()>, char const* property = nullptr);
    void AddSeparator(char const* property = nullptr);
    bool eventFilter(QObject*, QEvent*) override;
    // Shows it when the right button is clicked there
    void GiveMenu(QWidget&, std::function<bool(QPoint)> isItem);

private:
    QString m_title;
    QIcon m_icon;
    QFrame* m_frame { nullptr };
    QWidget* m_sheet; // within the frame
    QVBoxLayout* m_column;
    QWidget* m_middle;
    QLabel* m_about { nullptr };
    QTabBar* m_tabs { nullptr };
};

struct ConsoleNode {
    QString id;
    QString name;
    QIcon icon;
    std::function<ConsolePage*()> make {}; // without one, it lists what is in it
    QList<ConsoleNode> children {};
    bool isOpen { false };
    QString about {};
    std::function<void(QWidget*)> properties {};
};

class ConsoleWindow final : public QMainWindow {
    Q_OBJECT
public:
    ConsoleWindow(QString const& title, QIcon const&, ConsoleNode root, bool hasActions);
    void Show(QString const& id);
    // One of 16x16 in a strip of the original, or else one of the icon theme
    static QIcon Small(char const* strip, int index, char const* fallback, int width = 16);
    static QString MenuText(QString text) { return text.replace(QLatin1Char('&'), QLatin1String("&&")); }

private:
    QTreeWidgetItem* AddNode(QTreeWidgetItem* parent, ConsoleNode const&);
    void Open(QTreeWidgetItem*);
    void Go(int step);
    void ShowActions();
    ConsolePage* Page() const;

    ConsoleNode m_root;
    QHash<QTreeWidgetItem*, ConsoleNode const*> m_nodes;
    QHash<QString, QTreeWidgetItem*> m_items;
    QHash<QTreeWidgetItem*, ConsolePage*> m_pages;
    QTreeWidget* m_tree;
    QSplitter* m_middle;
    QStackedWidget* m_stack;
    QWidget* m_actions;
    QMenu* m_actionMenu;
    QToolBar* m_bar;
    QList<QAction*> m_ofPage; // in the toolbar
    QAction* m_back;
    QAction* m_forward;
    QAction* m_up;
    QAction* m_refresh;
    QAction* m_properties;
    QAction* m_export;
    QAction* m_ownGap; // after what follows
    QAction* m_pageGap; // before those of the page
    void Export();
    QList<QTreeWidgetItem*> m_history;
    int m_place { -1 };
    bool m_isGoing { false };
};

// What can be in one
ConsolePage* MakeServicesPage();
ConsolePage* MakeEventsPage(QString const& log); // an overview without
ConsolePage* MakeTasksPage(bool isLibrary);
ConsolePage* MakeUsersPage(bool groups);
ConsolePage* MakeDisksPage();
ConsolePage* MakePerformancePage();
ConsolePage* MakeLinkPage(QString const& text, QString const& link, QStringList const& program);
ConsoleNode PolicyNode();

}
