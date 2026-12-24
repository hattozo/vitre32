// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreTheme/Theme.h>

#include <QFrame>

namespace Vitre {

// Windows drawn with a color scheme that is not in use. Clicking a part of them
// chooses it.
class AppearancePreview final : public QFrame {
    Q_OBJECT
public:
    AppearancePreview();
    void Show(Theme const&);

Q_SIGNALS:
    void PartClicked(QString const& item); // one of AppearanceTab's

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;

private:
    void Add(QRect const&, char const* item);
    Theme m_theme;
    QList<std::pair<QRect, QString>> m_parts; // the last one is on top
};

QFont ToQFont(ThemeFont const&);

}
