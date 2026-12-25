// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QCollator>
#include <QLocale>

namespace Vitre {

// For names of files: "2.png" comes before "10.png". Qt does not do that without
// a language ("C"), where everything goes by the numbers of the letters.
inline QCollator NaturalOrder(Qt::CaseSensitivity sensitivity = Qt::CaseInsensitive)
{
    auto const locale = QLocale::system().language() == QLocale::C || QLocale().language() == QLocale::C ? QLocale(QLocale::English) : QLocale();
    QCollator order(locale);
    order.setNumericMode(true);
    order.setCaseSensitivity(sensitivity);
    return order;
}

}
