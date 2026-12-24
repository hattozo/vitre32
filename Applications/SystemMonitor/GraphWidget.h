// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitre32Theme/Theme.h>

#include <QFrame>
#include <QList>

#include <functional>

namespace Vitre32 {

// Values over time. The newest is at the right.
class GraphWidget final : public QFrame {
    Q_OBJECT
public:
    struct Series {
        ColorRole color;
        std::function<QString(double)> describe;
    };
    GraphWidget(QList<Series>, QWidget* parent = nullptr);

    void SetMaximum(double maximum) { m_maximum = maximum; }
    void Add(QList<double> const& values); // one for each series
    qsizetype Count() const { return m_values.size(); }

    QSize sizeHint() const override { return { 150, 80 }; }

protected:
    void paintEvent(QPaintEvent*) override;

private:
    QList<Series> m_series;
    QList<QList<double>> m_values;
    double m_maximum { 100 };
};

}
