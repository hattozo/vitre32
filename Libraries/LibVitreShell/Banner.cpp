// SPDX-License-Identifier: BSD-2-Clause
#include "Banner.h"

#include <LibVitreCore/XdgPaths.h>

#include <QIcon>
#include <QPainter>

#include <algorithm>

namespace Vitre {

static constexpr int s_width = 413;
static constexpr int s_lineHeight = 5;

QPixmap ImportedBitmap(char const* name)
{
    for (auto const* ending : { ".png", ".jpg" }) {
        if (auto const path = XdgPaths::FindResource(std::string("Bitmaps/") + name + ending))
            return QPixmap(QString::fromStdString(path->string()));
    }
    return {};
}

Banner::Banner(char const* bitmap)
    : m_picture(ImportedBitmap(bitmap))
    , m_line(ImportedBitmap("BannerLine"))
{
    setFixedSize(std::max(s_width, m_picture.width()), (m_picture.isNull() ? 72 : m_picture.height()) + s_lineHeight);
}

void Banner::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    int const height = this->height() - s_lineHeight;
    if (m_picture.isNull()) {
        painter.fillRect(0, 0, width(), height, Qt::white);
        QIcon::fromTheme(QStringLiteral("computer")).paint(&painter, QRect(72, (height - 48) / 2, 48, 48));
        auto large = font();
        large.setPixelSize(36);
        large.setBold(true);
        painter.setFont(large);
        painter.setPen(Qt::black);
        painter.drawText(QRect(134, 0, width() - 134, height), Qt::AlignVCenter | Qt::AlignLeft, QString::fromStdString(XdgPaths::EditionName()));
    } else {
        painter.drawPixmap(0, 0, m_picture);
    }
    QRect const line(0, height, width(), s_lineHeight);
    if (!m_picture.isNull() && XdgPaths::IsSince("Vista")) {
        // As measured in Windows Vista
        QLinearGradient gradient(line.topLeft(), line.topRight());
        gradient.setColorAt(0, QColor(247, 111, 0));
        gradient.setColorAt(0.27, QColor(251, 176, 0));
        gradient.setColorAt(0.5, QColor(253, 208, 0));
        gradient.setColorAt(0.71, QColor(251, 172, 0));
        gradient.setColorAt(1, QColor(247, 112, 0));
        painter.fillRect(line, gradient);
    } else if (m_line.isNull()) {
        QLinearGradient gradient(line.topLeft(), line.topRight());
        gradient.setColorAt(0, QColor(0, 60, 110));
        gradient.setColorAt(0.5, QColor(160, 200, 240));
        gradient.setColorAt(1, QColor(0, 60, 110));
        painter.fillRect(line, gradient);
    } else {
        painter.drawPixmap(line.topLeft(), m_line);
    }
}

void DrawStretched(QPainter& painter, QRect const& to, QPixmap const& picture, QMargins const& m)
{
    if (picture.isNull())
        return;
    int const fromX[] { 0, m.left(), picture.width() - m.right(), picture.width() };
    int const fromY[] { 0, m.top(), picture.height() - m.bottom(), picture.height() };
    int const toX[] { to.left(), to.left() + m.left(), to.right() + 1 - m.right(), to.right() + 1 };
    int const toY[] { to.top(), to.top() + m.top(), to.bottom() + 1 - m.bottom(), to.bottom() + 1 };
    for (int row = 0; row < 3; ++row) {
        for (int column = 0; column < 3; ++column) {
            QRect const source(QPoint(fromX[column], fromY[row]), QPoint(fromX[column + 1] - 1, fromY[row + 1] - 1));
            QRect const target(QPoint(toX[column], toY[row]), QPoint(toX[column + 1] - 1, toY[row + 1] - 1));
            if (source.isValid() && target.isValid())
                painter.drawPixmap(target, picture, source);
        }
    }
}

}
