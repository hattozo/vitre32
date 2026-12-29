// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QDialog>

#include <functional>

class QAbstractButton;
class QLabel;
class QPushButton;
class QStackedWidget;

namespace Vitre {

QString BackupText(char const* text);

// A wizard as Backup has them since Windows Vista: glass above with a button to go back, a
// white page with a blue title, and a gray strip with the buttons. In the versions before,
// its pages have the head that wizards had then. All measures are those of Windows 7.
class WizardFrame : public QDialog {
    Q_OBJECT
public:
    WizardFrame(QString const& title, char const* icon, QSize page, QWidget* parent = nullptr);

    QWidget* AddPage(QString const& title);
    void Go(int page); // which one can come back from
    void Replace(int page); // without that
    int Current() const;
    // What the first button does, if it isn't to go on
    void SetNext(QString const& text, bool isEnabled = true);
    void SetNextEnabled(bool);
    void SetCancel(QString const& text); // none for no button
    void SetBackEnabled(bool);

    static QLabel* Text(QWidget* page, QString const& text, int x, int y, int width, bool isGray = false);
    static QAbstractButton* Link(QWidget* page, QString const& text, int x, int y);
    static QPushButton* Button(QWidget* page, QString const& text, int x, int y, int width);
    // A name with a line behind it
    static void Heading(QWidget* page, QString const& text, int x, int y, int width);
    // The box with a warning below the lists
    static QLabel* Note(QWidget* page, int x, int y, int width, int height);

Q_SIGNALS:
    void Entered(int page);
    void NextClicked(int page);

protected:
    void paintEvent(QPaintEvent*) override;

private:
    void Show(int page);

    QStackedWidget* m_pages;
    QAbstractButton* m_back;
    QPushButton* m_next;
    QPushButton* m_cancel;
    QStringList m_titles;
    QList<int> m_before;
    int m_head;
};

}
