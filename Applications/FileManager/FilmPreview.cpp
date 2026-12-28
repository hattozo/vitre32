// SPDX-License-Identifier: BSD-2-Clause
#include "FilmPreview.h"

#include "ShellStyle.h"

#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreShell/Banner.h>
#include <LibVitreShell/Thumbnails.h>
#include <LibVitreTheme/StylePainter.h>

#include <QCoreApplication>
#include <QHelpEvent>
#include <QImageReader>
#include <QImageWriter>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>
#include <QThreadPool>
#include <QToolTip>

namespace Vitre {

static constexpr int s_foot = 47; // where the buttons are

FilmPreview::FilmPreview(QWidget* parent)
    : QWidget(parent)
{
    setMouseTracking(true);
}

void FilmPreview::SetPicture(QFileInfo const& file)
{
    if (file == m_file && file.lastModified() == m_file.lastModified())
        return;
    m_file = file;
    int const number = ++m_wanted;
    if (!Thumbnails::IsPicture(file)) {
        m_picture = {};
        update();
        return;
    }
    // Large ones take a moment, in which the one before stays.
    QThreadPool::globalInstance()->start([that = QPointer(this), path = file.filePath(), number] {
        QImageReader reader(path);
        reader.setAutoTransform(true);
        if (auto const size = reader.size(); size.width() > 2048 || size.height() > 2048)
            reader.setScaledSize(size.scaled(2048, 2048, Qt::KeepAspectRatio));
        auto picture = reader.read();
        QMetaObject::invokeMethod(qApp, [that, picture, number] {
            if (!that || that->m_wanted != number)
                return;
            that->m_picture = picture;
            that->update();
        });
    });
}

QRect FilmPreview::PlaceOf(int button) const
{
    static constexpr int lefts[] = { -52, -28, 5, 29 };
    return { width() / 2 + lefts[button], height() - s_foot + 7, 24, 24 };
}

QRect FilmPreview::PictureArea() const { return rect().adjusted(5, 5, -5, -s_foot); }

int FilmPreview::At(QPoint point) const
{
    for (int i = 0; i < Count; ++i) {
        if (PlaceOf(i).contains(point))
            return i;
    }
    return -1;
}

void FilmPreview::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    auto const& theme = ThemeWatcher::Instance().Current();
    painter.fillRect(rect(), theme.GetSkin() ? ShellStyle::Current().strip : ToQColor(theme[ColorRole::ButtonFace]));
    auto const area = PictureArea();
    if (m_picture.isNull()) {
        painter.setPen(ToQColor(theme[ColorRole::GrayText]));
        painter.drawText(area, Qt::AlignCenter, !m_file.filePath().isEmpty() && !m_file.isDir() ? tr("No preview available.") : tr("Select a picture to see it here."));
    } else {
        auto size = m_picture.size() / m_picture.devicePixelRatio();
        if (size.width() > area.width() - 2 || size.height() > area.height() - 2)
            size = size.scaled(area.size() - QSize(2, 2), Qt::KeepAspectRatio);
        QRect place({}, size);
        place.moveCenter(area.center());
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.drawImage(place, m_picture);
        painter.setPen(Qt::black);
        painter.drawRect(place.adjusted(-1, -1, 0, 0));
    }
    auto const strip = ImportedBitmap("Filmstrip");
    static constexpr int numbers[] = { 0, 1, 11, 12 };
    static constexpr char const* icons[] = { "go-previous", "go-next", "object-rotate-right", "object-rotate-left" };
    bool const canTurn = !m_picture.isNull() && QFileInfo(m_file.path()).isWritable();
    for (int i = 0; i < Count; ++i) {
        auto const place = PlaceOf(i);
        bool const isOn = i < TurnRight || canTurn;
        if (isOn && m_hovered == i) {
            QtCanvas canvas(painter);
            bool const isDown = m_pressed == i;
            if (auto const* skin = theme.GetSkin(); !skin || !skin->Draw(canvas, FromQRect(place), "toolbar.button", isDown ? 2 : 1))
                StylePainter::DrawFrame(canvas, FromQRect(place), theme, isDown ? FrameStyle::SunkenPanel : FrameStyle::RaisedPanel);
        }
        painter.setOpacity(isOn ? 1 : 0.4);
        QRect const inside(place.x() + 4, place.y() + 4, 16, 16);
        if (strip.isNull())
            QIcon::fromTheme(QLatin1String(icons[i])).paint(&painter, inside);
        else
            painter.drawPixmap(inside, strip, QRect(numbers[i] * 16, 0, 16, 16));
        painter.setOpacity(1);
    }
    painter.fillRect(width() / 2, height() - s_foot + 9, 1, 19, ToQColor(theme[ColorRole::ButtonShadow]));
}

void FilmPreview::mouseMoveEvent(QMouseEvent* event)
{
    if (int const over = At(event->position().toPoint()); std::exchange(m_hovered, over) != over)
        update();
}

void FilmPreview::leaveEvent(QEvent*)
{
    m_hovered = -1;
    update();
}

void FilmPreview::mousePressEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton)
        m_pressed = At(event->position().toPoint());
    update();
}

void FilmPreview::mouseReleaseEvent(QMouseEvent* event)
{
    int const over = At(event->position().toPoint());
    if (std::exchange(m_pressed, -1) == over && over >= 0) {
        if (over == Before || over == After)
            Q_EMIT StepWanted(over == Before ? -1 : 1);
        else if (!m_picture.isNull() && QFileInfo(m_file.path()).isWritable())
            TurnIt(over == TurnRight);
    }
    update();
}

void FilmPreview::mouseDoubleClickEvent(QMouseEvent* event)
{
    if (At(event->position().toPoint()) >= 0)
        mousePressEvent(event); // quick clicks
    else if (PictureArea().contains(event->position().toPoint()))
        Q_EMIT OpenWanted();
}

bool FilmPreview::event(QEvent* event)
{
    if (event->type() == QEvent::ToolTip) {
        auto const* help = static_cast<QHelpEvent*>(event);
        QString const texts[] = { tr("Previous Image (Left Arrow)"), tr("Next Image (Right Arrow)"), tr("Rotate Clockwise (Ctrl+K)"), tr("Rotate Counterclockwise (Ctrl+L)") };
        int const over = At(help->pos());
        QToolTip::showText(help->globalPos(), over >= 0 ? texts[over] : QString(), this);
        return true;
    }
    return QWidget::event(event);
}

bool FilmPreview::Turn(QString const& path, bool clockwise)
{
    QImageReader reader(path);
    auto const format = reader.format();
    // The blocks of a JPEG file can change places without being packed again.
    if (format == "jpeg" && reader.transformation() == QImageIOHandler::TransformationNone && !QStandardPaths::findExecutable(QStringLiteral("jpegtran")).isEmpty()) {
        QProcess process;
        process.setStandardErrorFile(QProcess::nullDevice());
        process.start(QStringLiteral("jpegtran"), { QStringLiteral("-copy"), QStringLiteral("all"), QStringLiteral("-perfect"), QStringLiteral("-rotate"), clockwise ? QStringLiteral("90") : QStringLiteral("270"), path });
        if (process.waitForFinished(20000) && process.exitCode() == 0) {
            auto const data = process.readAllStandardOutput();
            QSaveFile file(path);
            return data.startsWith("\xff\xd8") && file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit();
        }
    }
    if (reader.imageCount() > 1 || !QImageWriter::supportedImageFormats().contains(format))
        return false;
    reader.setAutoTransform(true);
    auto const picture = reader.read();
    if (picture.isNull())
        return false;
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    QImageWriter writer(&file, format);
    writer.setQuality(95);
    return writer.write(picture.transformed(QTransform().rotate(clockwise ? 90 : -90))) && file.commit();
}

void FilmPreview::TurnIt(bool clockwise)
{
    if (!Turn(m_file.filePath(), clockwise)) {
        QMessageBox::warning(this, tr("Rotate"), tr("\"%1\" could not be rotated.").arg(m_file.fileName()));
        return;
    }
    m_file = QFileInfo(); // it has changed
    Q_EMIT Turned();
}

}
