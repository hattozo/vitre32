// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Gadget.h"

#include <QPointer>

class QComboBox;
class QLabel;

namespace Vitre {

// The window with the options of a gadget, which has a frame of its own and the gadget
// itself in miniature at the corner
class GadgetOptions final : public QWidget {
    Q_OBJECT
public:
    GadgetOptions(Gadget&, QString const& name);
    QPoint Margins() const; // of the shadow

Q_SIGNALS:
    void Done();

protected:
    void paintEvent(QPaintEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;

private:
    void Finish(bool accept);

    QPointer<Gadget> m_gadget;
    Gadget::Options m_options;
    QString m_name;
    QRect m_inner;
    QPixmap m_miniature;
    QPoint m_from;
};

// Parts of such pages, which look like those of Internet Explorer. The places are those
// of the page.
QLabel* OptionLabel(QWidget* page, QString const& text, QRect const&);
QComboBox* OptionChoice(QWidget* page, QStringList const& texts, int current, QRect const&);

// The box with one picture out of several, between two arrows, as in the options of Clock,
// Notes and Picture Puzzle
class PictureChoice final : public QWidget {
    Q_OBJECT
public:
    PictureChoice(QWidget* page, QString const& directory, int count, int current, std::function<void(QPainter&, QRect const&, int)> paint, QSize = { 278, 203 });
    int Current() const { return m_current; }

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void leaveEvent(QEvent*) override;
    void keyPressEvent(QKeyEvent*) override;

private:
    QRect Arrow(bool isNext) const;
    void Turn(int by);

    QString m_directory;
    int m_count;
    int m_current;
    std::function<void(QPainter&, QRect const&, int)> m_paint;
    int m_hot { -1 }; // 0 for back, 1 for next
    int m_pressed { -1 };
};

}
