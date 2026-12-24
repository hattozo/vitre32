// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitre32Theme/BevelPainter.h>

#include <QProxyStyle>
#include <QStyleOption>

namespace Vitre32 {

// SerenityOS's look for Qt widgets. Whatever is not drawn here falls back to
// Qt's own classic "windows" style.
class Vitre32Style final : public QProxyStyle {
    Q_OBJECT
public:
    Vitre32Style();

    void drawPrimitive(PrimitiveElement, QStyleOption const*, QPainter*, QWidget const*) const override;
    void drawControl(ControlElement, QStyleOption const*, QPainter*, QWidget const*) const override;
    void drawComplexControl(ComplexControl, QStyleOptionComplex const*, QPainter*, QWidget const*) const override;
    int pixelMetric(PixelMetric, QStyleOption const*, QWidget const*) const override;
    int styleHint(StyleHint, QStyleOption const*, QWidget const*, QStyleHintReturn*) const override;
    QSize sizeFromContents(ContentsType, QStyleOption const*, QSize const&, QWidget const*) const override;
    QPalette standardPalette() const override;

    using QProxyStyle::polish;
    using QProxyStyle::unpolish;
    void polish(QWidget*) override;
    void unpolish(QWidget*) override;
    void polish(QApplication*) override;
    void unpolish(QApplication*) override;
    bool eventFilter(QObject*, QEvent*) override;

private:
    void LoadEffects();
    void ThemeChanged();
    void DrawMenuItem(QStyleOptionMenuItem const&, QPainter&, QWidget const*) const;
    bool DrawTab(QStyleOptionTab const&, QPainter&) const;
    void DrawScrollBarPart(ControlElement, QStyleOptionSlider const&, QPainter&) const;
    void DrawComboBox(QStyleOptionComboBox const&, QPainter&, QWidget const*) const;
    void DrawSpinBox(QStyleOptionSpinBox const&, QPainter&, QWidget const*) const;
    void DrawSlider(QStyleOptionSlider const&, QPainter&, QWidget const*) const;
    void DrawTreeBranch(QStyleOption const&, QPainter&) const;
    void DrawSplitter(QStyleOption const&, QPainter&) const;

    // From [Appearance] in the settings file.
    struct Effects {
        bool flashMenus { true };
        bool tabAccents { true };
        bool splitterKnurls { true };
        bool tooltips { true };
    } m_effects;
};

}
