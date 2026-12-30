// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Power.h"

#include <QAbstractButton>
#include <QElapsedTimer>
#include <QPixmap>
#include <QTimer>
#include <QWidget>

#include <array>

class QLineEdit;
class QMenu;

namespace Vitre {

class LogonButton;
class LogonTile;

// A blue button as on that screen, with letters of 13 pixels
QAbstractButton* MakeLogonButton(QString const& text, QWidget* parent);

// The whole screen of Windows Vista where one logs on. The login screen, the
// locked screen, Ctrl+Alt+Del and the end of a session all show it, each with
// other things in the middle. All sizes come from the original.
class LogonView : public QWidget {
    Q_OBJECT
public:
    // With its pictures. There is no classic window to choose instead, as Windows
    // Vista has none.
    static bool IsAvailable();

    explicit LogonView(QWidget* parent = nullptr);
    ~LogonView() override;

    struct User {
        QString name;
        QPixmap picture;
        QString state; // "Logged on", "Locked"
    };
    void ShowUsers(QList<User> const&, int selected);
    // `back` is the text of the button below, or empty for none. Without a name,
    // the user has to type one.
    void ShowPassword(User const&, QString const& back);
    void ShowChange(User const&);
    void ShowSecurity(bool canSwitch);
    void ShowMessage(QString const& text, bool isError);
    void ShowStatus(QString const& text); // with the ring that turns

    // The session goes on with this picture, and with its ring, until its desktop is there.
    void LeaveToSession(bool playsStart = false);

    // The red button at the lower right
    void SetPower(bool);
    // What the button at the lower left opens, if anything is in it
    QMenu& Options();

    QString TypedName() const;
    QString Password() const;

    enum class Choice { Lock, SwitchUser, LogOff, ChangePassword, TaskManager };

Q_SIGNALS:
    void UserChosen(int index);
    void PasswordEntered();
    void PasswordsEntered(QString const& old, QString const& wanted, QString const& again);
    void Chosen(Vitre::LogonView::Choice);
    void Canceled(bool withButton); // the one below, or Escape
    void MessageClosed(); // OK
    void PowerChosen(Vitre::Power::Action);

protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    bool eventFilter(QObject*, QEvent*) override;
    bool focusNextPrevChild(bool next) override;

private:
    enum class Page { None, Users, Password, Change, Security, Message, Status };
    void Clear(Page);
    void Arrange();
    QPoint RingPlace() const;
    int Middle() const { return (height() - 96) / 2; }
    QLineEdit* AddField(QString const& hint, bool isSecret);
    LogonButton* AddButton(QString const& text);
    void ShowPowerMenu();
    void Submit(QLineEdit const* from); // null for the button with the arrow

    Page m_page { Page::None };
    QPixmap m_background;
    User m_user;
    QString m_text;
    bool m_isError { false };
    QList<QLineEdit*> m_fields;
    QList<LogonTile*> m_tiles;
    QList<LogonButton*> m_links;
    LogonButton* m_go { nullptr };
    LogonButton* m_below { nullptr };
    LogonButton* m_optionsButton;
    LogonButton* m_power;
    LogonButton* m_powerMore;
    QMenu* m_options;
    bool m_hasPower { false };
    bool m_asksName { false };
    QTimer m_ring;
    bool m_leavesRingOut { false };
};

}
