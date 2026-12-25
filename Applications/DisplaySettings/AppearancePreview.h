// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreTheme/Theme.h>

#include <QFrame>
#include <QPixmap>

namespace Vitre {

// Windows drawn with a color scheme that is not in use. Clicking a part of them
// chooses it.
class AppearancePreview final : public QFrame {
    Q_OBJECT
public:
    AppearancePreview();
    void Show(Theme const&);
    // One window on this wallpaper, as for the themes of Windows XP
    void ShowOn(QPixmap const& wallpaper);

Q_SIGNALS:
    void PartClicked(QString const& item); // one of AppearanceTab's

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;

private:
    void Add(QRect const&, char const* item);
    Theme m_theme;
    QPixmap m_wallpaper;
    bool m_isTheme { false };
    QList<std::pair<QRect, QString>> m_parts; // the last one is on top
};

QFont ToQFont(ThemeFont const&);

}
