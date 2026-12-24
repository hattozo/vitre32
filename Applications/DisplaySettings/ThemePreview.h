// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibSereneTheme/Theme.h>

#include <QFrame>

namespace Serene {

// Three windows drawn with a theme that is not in use.
class ThemePreview final : public QFrame {
    Q_OBJECT
public:
    ThemePreview();
    void Show(Theme const&);

protected:
    void paintEvent(QPaintEvent*) override;

private:
    Theme m_theme;
};

}
