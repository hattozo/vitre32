// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QIcon>
#include <QList>
#include <QString>
#include <QWidget>

// Printers are those of CUPS, and devices what the user has in front of them.
namespace Vitre::Printers {

struct Printer {
    QString name;
    QString about;
    QString state;
    bool isDefault { false };
    bool isPaused { false };
    int jobs { 0 };
};
struct Device {
    QString name;
    QString icon;
};

bool IsPossible(); // whether CUPS is there
// From what `lpstat -l -p -d` and `lpstat -o` say in English
QList<Printer> Parse(QString const& printers, QString const& jobs);
QList<Printer> All();
QList<Device> Devices();
void Add(QWidget*);
void MakeDefault(QWidget*, QString const& name);
void Remove(QWidget*, QString const& name);
void ShowProperties(QString const& name);
void ShowQueue(QWidget*, QString const& name); // what is being printed

// Both of them as large pictures in two groups, with a menu for each
class View final : public QWidget {
    Q_OBJECT
public:
    explicit View(QWidget* parent = nullptr);
    void Refresh();
    int ItemCount() const;
    int HeightFor(int width) const;

Q_SIGNALS:
    void Changed();

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void leaveEvent(QEvent*) override;
    void contextMenuEvent(QContextMenuEvent*) override;

private:
    struct Cell {
        QRect area;
        int device { -1 };
        int printer { -1 };
    };
    QList<Cell> Cells(int width, int* height = nullptr) const;
    int CellAt(QPoint) const;
    QList<Device> m_devices;
    QList<Printer> m_printers;
    int m_chosen { -1 };
    int m_hot { -1 };
};

}
