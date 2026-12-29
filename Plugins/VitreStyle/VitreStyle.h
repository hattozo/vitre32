// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreTheme/StylePainter.h>

#include "VistaControls.h"

#include <QProxyStyle>
#include <QStyleOption>

namespace Vitre {

// The look of Windows for Qt widgets. Whatever is not drawn here falls back to
// Qt's own classic "windows" style.
class VitreStyle final : public QProxyStyle {
    Q_OBJECT
public:
    VitreStyle();

    void drawPrimitive(PrimitiveElement, QStyleOption const*, QPainter*, QWidget const*) const override;
    void drawItemText(QPainter*, QRect const&, int flags, QPalette const&, bool enabled, QString const& text, QPalette::ColorRole) const override;
    void drawControl(ControlElement, QStyleOption const*, QPainter*, QWidget const*) const override;
    void drawComplexControl(ComplexControl, QStyleOptionComplex const*, QPainter*, QWidget const*) const override;
    QRect subControlRect(ComplexControl, QStyleOptionComplex const*, SubControl, QWidget const*) const override;
    int pixelMetric(PixelMetric, QStyleOption const*, QWidget const*) const override;
    int styleHint(StyleHint, QStyleOption const*, QWidget const*, QStyleHintReturn*) const override;
    QSize sizeFromContents(ContentsType, QStyleOption const*, QSize const&, QWidget const*) const override;
    QRect subElementRect(SubElement, QStyleOption const*, QWidget const*) const override;
    QPalette standardPalette() const override;

    using QProxyStyle::polish;
    using QProxyStyle::unpolish;
    void polish(QWidget*) override;
    void unpolish(QWidget*) override;
    void polish(QApplication*) override;
    void unpolish(QApplication*) override;
    bool eventFilter(QObject*, QEvent*) override;

private:
    bool m_showsMenuKeys { false };
    void LoadEffects();
    void ThemeChanged();
    void DrawMenuItem(QStyleOptionMenuItem const&, QPainter&, QWidget const*) const;
    void DrawSlider(QStyleOptionSlider const&, QPainter&, QWidget const*) const;
    bool DrawTab(QStyleOptionTab const&, QPainter&) const;
    void DrawScrollBarPart(ControlElement, QStyleOptionSlider const&, QPainter&, QWidget const*) const;
    void DrawComboBox(QStyleOptionComboBox const&, QPainter&, QWidget const*) const;
    void DrawSpinBox(QStyleOptionSpinBox const&, QPainter&, QWidget const*) const;
    void DrawTreeBranch(QStyleOption const&, QPainter&) const;

    mutable Fader m_fader;
    mutable Progress m_progress;

    // From [Appearance] in the settings file.
    struct Effects {
        bool tooltips { true };
    } m_effects;
};

}
