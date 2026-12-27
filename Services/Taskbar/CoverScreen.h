// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QImage>
#include <QPointer>
#include <QVariantAnimation>
#include <QWidget>

namespace Vitre {

class CoverScreen;
class LogonView;

// The pictures of a screen for Background::Fade
struct FadingPicture {
    QImage colored;
    QImage gray;
};

// A window that is drawn here and not by the compositor, as it belongs to the
// picture that covers the screen. Its content comes from the subclass.
class CoverWindow : public QWidget {
    Q_OBJECT
public:
    CoverWindow(QString const& title, QSize content, bool canClose);

    // Goes back to the window below, or closes the screen after the last one.
    void Leave();

Q_SIGNALS:
    void Left();

protected:
    QWidget* Content() const { return m_content; }
    CoverScreen& Screen() const;
    // Escape and the button in the titlebar
    virtual void Cancel() { Leave(); }

    bool focusNextPrevChild(bool next) override;
    void keyPressEvent(QKeyEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void paintEvent(QPaintEvent*) override;

private:
    friend class CoverScreen;
    QRect CloseButton() const;
    void SetActive(bool);

    QWidget* m_content;
    QPointer<QWidget> m_lastFocus;
    bool const m_canClose;
    bool m_active { true };
    bool m_closePressed { false };
};

// Covers all screens, so that nothing else can be used, and has windows of its
// own on the main one, of which only the top one works.
class CoverScreen final : public QWidget {
    Q_OBJECT
public:
    enum class Background {
        Dots,  // black ones, above the desktop
        Fade,  // what was on the screen slowly loses its colors, as in Windows XP
        Plain, // where Windows asks for passwords
        Status, // the Welcome screen of Windows XP, which only says something
        Logon, // the logon screen of Windows Vista, see View()
        Dimmed, // the desktop, but nearly black, as while programs are closing since Windows Vista
    };

    // Null if there is no screen, or if one is open already.
    static CoverScreen* Open(Background, QString const& name);
    static CoverScreen* Current();
    // Replaces the one that may be open.
    static CoverScreen* OpenStatus(QString const& text);
    // The same in all versions, also those that normally show nothing then. Only the text
    // changes if it is open already.
    static CoverScreen* OpenVerbose(QString const& text);
    ~CoverScreen() override;

    void Push(CoverWindow*);
    // What Background::Logon shows, or null for others. The caller fills it.
    LogonView* View() const { return m_view; }
    // Fills all of the main screen.
    void SetContent(QWidget*);
    // With one button.
    void Tell(QString const& title, QString const& text, bool isWarning);

protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void keyPressEvent(QKeyEvent*) override;

private:
    friend class CoverWindow;
    CoverScreen(Background, FadingPicture);
    void Pop(CoverWindow*);
    void Arrange();

    Background const m_background;
    FadingPicture const m_picture;
    QVariantAnimation m_fade;
    LogonView* m_view { nullptr };
    QWidget* m_content { nullptr };
    QList<CoverWindow*> m_windows;
    QList<QPointer<QWidget>> m_others; // on the other screens
};

}
