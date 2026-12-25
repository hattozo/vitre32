// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QColor>
#include <QFrame>
#include <QList>

namespace Vitre {

// Values over time, on a green grid that moves with them. The newest is at the
// right.
class GraphWidget final : public QFrame {
    Q_OBJECT
public:
    explicit GraphWidget(QList<QColor> lines, QWidget* parent = nullptr);

    void SetMaximum(double maximum) { m_maximum = maximum; }
    void Add(QList<double> const& values); // one for each line
    void SetShown(int line, bool);

    QSize sizeHint() const override { return { 60, 30 }; }

protected:
    void paintEvent(QPaintEvent*) override;

private:
    QList<QColor> m_lines;
    QList<bool> m_shown;
    QList<QList<double>> m_values;
    double m_maximum { 100 };
    int m_offset { 0 }; // of the grid
};

// The value of now: two bars that light up from below, and text as in Windows XP.
// Windows 2000 had the digits of a clock radio, which the user finds worse.
class MeterWidget final : public QFrame {
    Q_OBJECT
public:
    explicit MeterWidget(QWidget* parent = nullptr);
    void SetValue(double percent, QString const& text);

protected:
    void paintEvent(QPaintEvent*) override;

private:
    double m_percent { 0 };
    QString m_text;
};

}
