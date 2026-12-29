// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreQtTheme/LanguageTexts.h>
#include <LibVitreQtTheme/SoftText.h>

#include <QPainter>
#include <QPushButton>

#include <algorithm>

namespace Vitre::Welcome {

// White words that are underlined below the pointer, maybe with a picture
class Link final : public QPushButton {
public:
    Link(QString const& text, QPixmap picture, bool isLarge, QWidget* parent)
        : QPushButton(text, parent)
        , m_picture(std::move(picture))
        , m_font(isLarge ? SoftFont(FamilyForLanguage("Tahoma"), 19) : font())
    {
        setAttribute(Qt::WA_Hover);
        setCursor(Qt::PointingHandCursor);
        setAutoDefault(false);
        int const left = m_picture.isNull() ? 0 : m_picture.width() + 5;
        resize(left + QFontMetrics(m_font).horizontalAdvance(text) + 4, std::max(m_picture.height(), 20));
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.drawPixmap(0, (height() - m_picture.height()) / 2, m_picture);
        auto used = m_font;
        used.setUnderline(underMouse() || hasFocus());
        painter.setFont(used);
        painter.setPen(Qt::white);
        painter.drawText(rect().adjusted(m_picture.isNull() ? 0 : m_picture.width() + 5, 0, 0, 0), Qt::AlignVCenter | Qt::AlignLeft, text());
    }

private:
    QPixmap const m_picture;
    QFont const m_font;
};

}
