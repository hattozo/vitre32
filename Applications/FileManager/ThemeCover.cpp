// SPDX-License-Identifier: BSD-2-Clause
#include "ThemeCover.h"

#include <LibVitreCapture/Grab.h>
#include <LibVitreWayland/LayerShell.h>
#include <LibVitreWayland/MainScreen.h>

#include <QCoreApplication>
#include <QGuiApplication>
#include <QHash>
#include <QPainter>
#include <QPointer>
#include <QScreen>
#include <QTimer>
#include <QVariantAnimation>
#include <QWidget>

namespace Vitre {

namespace {

constexpr int s_fade = 1100;  // milliseconds
constexpr int s_change = 900; // after the start, as filmed
constexpr int s_after = 350;  // until all programs have painted themselves anew
constexpr QSize s_box { 254, 93 };

class Cover final : public QWidget {
public:
    Cover(QImage picture, bool hasBox)
        : m_colored(std::move(picture))
        , m_gray(m_colored.convertToFormat(QImage::Format_Grayscale8).convertToFormat(QImage::Format_RGB32))
        , m_hasBox(hasBox)
    {
        setWindowTitle(QStringLiteral("Please Wait"));
        setAttribute(Qt::WA_OpaquePaintEvent);
        setAttribute(Qt::WA_ShowWithoutActivating);
        setCursor(Qt::WaitCursor);
        m_fade.setStartValue(0.0);
        m_fade.setEndValue(1.0);
        m_fade.setDuration(s_fade);
        connect(&m_fade, &QVariantAnimation::valueChanged, this, qOverload<>(&QWidget::update));
        m_fade.start();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        double const part = m_fade.currentValue().toDouble();
        painter.drawImage(rect(), m_colored);
        // Most of it goes at once.
        painter.setOpacity(0.88 * (1 - (1 - part) * (1 - part) * (1 - part)));
        painter.drawImage(rect(), m_gray);
        painter.setOpacity(1);
        if (m_hasBox)
            PaintBox(painter, { (width() - s_box.width()) / 2 + 1, (height() - s_box.height()) / 2, s_box.width(), s_box.height() });
    }

private:
    // The frame of a window in the basic look, without a title. The colors are measured.
    static void PaintBox(QPainter& painter, QRect const& box)
    {
        auto const inner = box.adjusted(1, 1, -1, -1);
        QLinearGradient side(0, inner.top(), 0, inner.bottom());
        side.setColorAt(0, QColor(215, 229, 237));
        side.setColorAt(0.49, QColor(236, 241, 246));
        side.setColorAt(0.5, QColor(207, 224, 235));
        side.setColorAt(1, QColor(203, 224, 236));
        painter.fillRect(inner, side);
        for (int const y : { inner.top(), inner.bottom() - 4 }) {
            QLinearGradient bar(inner.left(), 0, inner.right(), 0);
            bool const isTop = y == inner.top();
            bar.setColorAt(0, isTop ? QColor(216, 229, 237) : QColor(205, 224, 236));
            bar.setColorAt(0.4, isTop ? QColor(196, 218, 232) : QColor(183, 208, 223));
            bar.setColorAt(0.56, isTop ? QColor(190, 214, 228) : QColor(188, 212, 227));
            bar.setColorAt(0.62, isTop ? QColor(200, 221, 235) : QColor(193, 217, 231));
            bar.setColorAt(1, isTop ? QColor(212, 228, 237) : QColor(201, 222, 235));
            painter.fillRect(inner.left(), y, inner.width(), isTop ? 4 : 5, bar);
        }
        auto const line = [&painter](QRect const& area, QColor const& color, int radius) {
            painter.setPen(color);
            painter.setBrush(Qt::NoBrush);
            painter.drawRoundedRect(area.adjusted(0, 0, -1, -1), radius, radius);
        };
        line(box.adjusted(5, 5, -5, -5), QColor(237, 244, 248), 1);
        painter.fillRect(box.adjusted(6, 6, -6, -6), QColor(242, 242, 242));
        line(box.adjusted(6, 6, -6, -6), QColor(121, 134, 142), 1);
        painter.fillRect(box.x(), box.y(), box.width(), 1, Qt::white);
        painter.fillRect(box.x(), box.y(), 1, box.height(), Qt::white);
        painter.fillRect(box.right(), box.y(), 1, box.height(), QColor(20, 194, 220));
        painter.fillRect(box.x(), box.bottom(), box.width(), 1, QColor(20, 194, 220));
        auto bold = painter.font();
        bold.setBold(true);
        bold.setPixelSize(12);
        painter.setFont(bold);
        painter.setPen(Qt::black);
        painter.drawText(box, Qt::AlignCenter, QCoreApplication::translate("Vitre::SettingsPage", "Please Wait"));
    }

    QImage m_colored;
    QImage m_gray;
    bool m_hasBox;
    QVariantAnimation m_fade;
};

}

void ChangeBehindCover(std::function<void()> change)
{
    QHash<QScreen*, QImage> pictures;
    if (QGuiApplication::platformName().startsWith(QLatin1String("wayland"))) {
        CaptureDisplay display;
        if (display.IsUsable()) {
            for (auto* screen : QGuiApplication::screens()) {
                if (auto image = Grab(display, false, screen->name(), false); !image.isNull())
                    pictures.insert(screen, image.convertToFormat(QImage::Format_RGB32));
            }
        }
    }
    auto* const main = MainScreen::Instance().Get();
    QList<QPointer<QWidget>> covers;
    for (auto const& [screen, picture] : pictures.asKeyValueRange()) {
        auto* cover = new Cover(picture, screen == main || pictures.size() == 1);
        cover->setAttribute(Qt::WA_DeleteOnClose);
        cover->resize(screen->size());
        LayerOptions options;
        options.screen = screen;
        options.layer = LayerOptions::Layer::Overlay;
        options.anchors = Qt::TopEdge | Qt::BottomEdge | Qt::LeftEdge | Qt::RightEdge;
        options.exclusiveZone = -1; // over the taskbar
        options.name = QStringLiteral("please-wait");
        options.closed = [cover = QPointer<QWidget>(cover)] {
            if (cover)
                cover->close();
        };
        if (!MakeLayerSurface(*cover, options)) {
            delete cover;
            continue;
        }
        cover->show();
        covers << cover;
    }
    if (covers.isEmpty()) {
        change();
        return;
    }
    QTimer::singleShot(s_change, qApp, [change = std::move(change), covers] {
        change();
        QTimer::singleShot(s_after, qApp, [covers] {
            for (auto const& cover : covers) {
                if (cover)
                    cover->close();
            }
        });
    });
}

}
