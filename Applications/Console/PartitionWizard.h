// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Partitions.h"

#include <QDialog>

#include <functional>

class QLabel;
class QPushButton;
class QStackedWidget;

namespace Vitre {

// The frame of the wizards of that time: a picture beside the first and the last page, and
// a head with a title above all others. The measures are those of each version.
class ClassicWizard : public QDialog {
public:
    ClassicWizard(QWidget* parent, QString const& title);

protected:
    // A page whose content is at places of its own. Without a subtitle, it has the picture.
    QWidget* AddPage(QString const& title, QString const& subTitle);
    // The text beside the picture
    QLabel* AddText(QWidget* page, QString const& text, int y, int height);
    void Go(int page); // only to it
    int Current() const;
    void SetNextEnabled(bool);
    // Which one follows, or -1 after the last. Called with the page that is left
    virtual int Next(int page) = 0;
    virtual void Entered(int) { }
    virtual bool Finish() = 0; // true to close it
    static QFont Letters();
    static int Shift(); // how much further to the right things are than in XP

    void paintEvent(QPaintEvent*) override;

private:
    void Forward();
    void Back();

    struct Head {
        QString title;
        QString subTitle;
    };
    QList<Head> m_heads;
    QList<int> m_before;
    QStackedWidget* m_pages;
    QPushButton* m_back;
    QPushButton* m_next;
};

// "New Simple Volume Wizard", "New Partition Wizard" or "Create Partition Wizard"
void ShowPartitionWizard(QWidget* parent, PhysicalDisk const&, DiskRegion const&, std::function<void()> done);
// "Format": the small window of this console, the same in all versions
void ShowFormat(QWidget* parent, PhysicalDisk const&, DiskRegion const&, std::function<void()> done);
// "Extend Volume Wizard"
void ShowExtendWizard(QWidget* parent, PhysicalDisk const&, DiskRegion const&, std::function<void()> done);
// "Shrink"
void ShowShrink(QWidget* parent, PhysicalDisk const&, DiskRegion const&, std::function<void()> done);
// "Initialize Disk"
void ShowInitialize(QWidget* parent, PhysicalDisk const&, std::function<void()> done);

}
