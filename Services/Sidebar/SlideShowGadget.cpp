// SPDX-License-Identifier: BSD-2-Clause
#include "Gadget.h"
#include "GadgetOptions.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/Launcher.h>

#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDirIterator>
#include <QFileDialog>
#include <QImageReader>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QPushButton>
#include <QRandomGenerator>
#include <QStandardPaths>
#include <QThreadPool>
#include <QTimer>
#include <QVariantAnimation>

#include <algorithm>
#include <cmath>
#include <iterator>
#include <tuple>

namespace Vitre {

namespace {

// In the order of the original. The first is none at all.
constexpr char const* s_changes[] = { QT_TRANSLATE_NOOP("Vitre::Gadget", "None"), QT_TRANSLATE_NOOP("Vitre::Gadget", "Barn"), QT_TRANSLATE_NOOP("Vitre::Gadget", "Blinds"), QT_TRANSLATE_NOOP("Vitre::Gadget", "Checkerboard"),
    QT_TRANSLATE_NOOP("Vitre::Gadget", "Dissolve"), QT_TRANSLATE_NOOP("Vitre::Gadget", "Fade"), QT_TRANSLATE_NOOP("Vitre::Gadget", "Inset"), QT_TRANSLATE_NOOP("Vitre::Gadget", "Plus"), QT_TRANSLATE_NOOP("Vitre::Gadget", "Pixelate"),
    QT_TRANSLATE_NOOP("Vitre::Gadget", "Radial Wipe"), QT_TRANSLATE_NOOP("Vitre::Gadget", "Slide"), QT_TRANSLATE_NOOP("Vitre::Gadget", "Spiral"), QT_TRANSLATE_NOOP("Vitre::Gadget", "Stretch"), QT_TRANSLATE_NOOP("Vitre::Gadget", "Wipe"),
    QT_TRANSLATE_NOOP("Vitre::Gadget", "Wheel") };
enum Change { NoChange, Barn, Blinds, Checkerboard, Dissolve, Fade, Inset, Plus, Pixelate, RadialWipe, Slide, Spiral, Stretch, Wipe, Wheel };
constexpr int s_times[] = { 5, 10, 15, 30, 60, 120, 300 }; // seconds
constexpr int s_mostPictures = 5000;
constexpr int s_largestSide = 20000; // of a picture that is worth opening

enum Button { None = -1, Previous, Play, Next, Show };

class SlideShowGadget final : public Gadget {
public:
    explicit SlideShowGadget(int number)
        : Gadget(number, { 130, 100 }, { 360, 280 })
    {
        setMouseTracking(true);
        m_fade.setStartValue(0.0);
        m_fade.setEndValue(1.0);
        m_fade.setDuration(500);
        connect(&m_fade, &QVariantAnimation::valueChanged, this, qOverload<>(&QWidget::update));
        connect(&m_timer, &QTimer::timeout, this, [this] { Step(1); });
        Start();
    }

    bool HasOptions() const override { return true; }

    Options MakeOptions() override
    {
        auto* page = new QWidget;
        page->setFixedSize(300, 228);
        OptionLabel(page, tr("Folder:"), { 3, 0, 200, 16 });
        QStringList folders;
        auto const add = [&folders](QString const& folder) {
            if (!folder.isEmpty() && !folders.contains(folder))
                folders << folder;
        };
        add(Folder());
        add(QStandardPaths::writableLocation(QStandardPaths::PicturesLocation));
        for (auto const& own : XdgPaths::FindResource("Wallpapers") ? QStringList { QString::fromStdString(XdgPaths::FindResource("Wallpapers")->string()) } : QStringList {})
            add(own);
        auto* folder = OptionChoice(page, folders, 0, { 3, 17, 270, 22 });
        folder->lineEdit()->setReadOnly(false);
        folder->lineEdit()->setFocusPolicy(Qt::StrongFocus);
        auto* browse = new QPushButton(QStringLiteral("..."), page);
        browse->setAccessibleName(tr("Browse"));
        browse->setGeometry(276, 17, 22, 22);
        connect(browse, &QPushButton::clicked, page, [page, folder] {
            if (auto const chosen = QFileDialog::getExistingDirectory(page, tr("Browse"), folder->currentText()); !chosen.isEmpty())
                folder->setEditText(chosen);
        });
        auto* below = new QCheckBox(tr("&Include subfolders"), page);
        below->setGeometry(22, 42, 250, 18);
        below->setChecked(Option("Subfolders", QStringLiteral("true")) == QLatin1String("true"));
        OptionLabel(page, tr("Show each picture:"), { 3, 67, 200, 16 });
        QStringList times;
        for (int const time : s_times)
            times << (time < 60 ? tr("%1 seconds").arg(time) : time == 60 ? tr("1 minute") : tr("%1 minutes").arg(time / 60));
        auto* seconds = OptionChoice(page, times, int(std::ranges::find_if(s_times, [this](int time) { return time >= Seconds(); }) - std::begin(s_times)), { 3, 86, 150, 22 });
        OptionLabel(page, tr("Transition between pictures:"), { 3, 113, 250, 16 });
        QStringList changes;
        for (auto const* change : s_changes)
            changes << QCoreApplication::translate("Vitre::Gadget", change);
        auto* change = OptionChoice(page, changes, m_change, { 3, 132, 150, 22 });
        auto* shuffle = new QCheckBox(tr("&Shuffle pictures"), page);
        shuffle->setGeometry(7, 161, 250, 18);
        shuffle->setChecked(Option("Shuffle") == QLatin1String("true"));
        return { page, [this, folder, below, seconds, change, shuffle] {
                    auto const word = [](QCheckBox const& box) { return box.isChecked() ? QStringLiteral("true") : QStringLiteral("false"); };
                    SetOption("Folder", folder->currentText());
                    SetOption("Subfolders", word(*below));
                    SetOption("Seconds", QString::number(s_times[std::max(0, seconds->currentIndex())]));
                    SetOption("Change", QString::number(change->currentIndex()));
                    SetOption("Shuffle", word(*shuffle));
                    Start();
                } };
    }

    bool CanDragFrom(QPoint point) const override { return ButtonAt(point) == None; }

    void SetHovered(bool isHovered) override
    {
        m_isHovered = isHovered;
        m_button = None;
        update();
    }

protected:
    void Resized() override
    {
        m_picture = m_before = {};
        Open();
    }

    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        // Its middle is black.
        painter.drawPixmap(0, 0, GadgetPicture(IsLarge() ? QStringLiteral("SlideShow/on_desktop/slideshow_glass_frame.png") : QStringLiteral("SlideShow/in_sidebar/slideshow_glass_frame.png")));
        auto const inside = Inside();
        painter.save();
        painter.setClipRect(inside);
        if (m_fade.state() == QAbstractAnimation::Running)
            PaintChange(painter, inside, m_fade.currentValue().toDouble());
        else
            painter.drawPixmap(PlaceOf(m_picture), m_picture);
        painter.restore();
        if (m_picture.isNull() && m_files.isEmpty() && m_hasLooked) {
            painter.setFont(ToQFont({ 12, Qt::white }));
            painter.setPen(Qt::white);
            painter.drawText(inside.adjusted(4, 0, -4, 0), Qt::AlignCenter | Qt::TextWordWrap, tr("There are no pictures in this folder."));
        }
        if (!m_isHovered || m_files.isEmpty())
            return;
        painter.drawPixmap(Bar().topLeft(), GadgetPicture(QStringLiteral("SlideShow/in_sidebar/bg_sidebar.png")));
        for (int button : { Previous, Play, Next, Show }) {
            static constexpr char const* names[] = { "prev", "play", "next", "reveal" };
            auto const name = QLatin1String(button == Play && !m_isPaused ? "pause" : names[button]);
            auto const* state = button != m_button ? "rest" : m_isPressed ? "down" : "hov";
            painter.drawPixmap(AreaOf(button).topLeft(), GadgetPicture(QStringLiteral("SlideShow/%1_%2.png").arg(name, QLatin1String(state))));
        }
    }

    void mouseMoveEvent(QMouseEvent* event) override
    {
        int const button = ButtonAt(event->position().toPoint());
        if (button != m_button) {
            m_button = button;
            update();
        }
    }

    void mousePressEvent(QMouseEvent* event) override
    {
        m_button = ButtonAt(event->position().toPoint());
        m_isPressed = event->button() == Qt::LeftButton && m_button != None;
        update();
    }

    void mouseReleaseEvent(QMouseEvent*) override
    {
        if (!std::exchange(m_isPressed, false))
            return;
        if (m_button == Previous || m_button == Next)
            Step(m_button == Next ? 1 : -1);
        else if (m_button == Play)
            m_isPaused = !m_isPaused;
        else if (m_button == Show && m_index < m_files.size())
            m_launcher.OpenFile(QFileInfo(m_files[m_index]));
        Schedule();
        update();
    }

    void mouseDoubleClickEvent(QMouseEvent* event) override
    {
        if (ButtonAt(event->position().toPoint()) == None && m_index < m_files.size())
            m_launcher.OpenFile(QFileInfo(m_files[m_index]));
    }

private:
    QRect Inside() const { return IsLarge() ? QRect(17, 16, 320, 240) : QRect(4, 5, 120, 90); } // of the frame
    QRect Bar() const { return IsLarge() ? QRect(119, 220, 112, 23) : QRect(8, 68, 112, 23); }

    // Pictures keep their shape, and what remains stays black.
    QPoint PlaceOf(QPixmap const& picture) const
    {
        auto const inside = Inside();
        auto const size = picture.deviceIndependentSize().toSize();
        return { inside.x() + (inside.width() - size.width()) / 2, inside.y() + (inside.height() - size.height()) / 2 };
    }

    // From the last picture to this one
    void PaintChange(QPainter& painter, QRect const& inside, double part)
    {
        auto const all = [&](QPixmap const& picture) {
            QPixmap whole(inside.size());
            whole.fill(Qt::black);
            QPainter on(&whole);
            on.drawPixmap(PlaceOf(picture) - inside.topLeft(), picture);
            return whole;
        };
        auto const before = all(m_before);
        auto const after = all(m_picture);
        int const w = inside.width();
        int const h = inside.height();
        painter.translate(inside.topLeft());
        QRectF const area(0, 0, w, h);
        painter.drawPixmap(0, 0, before);
        QPainterPath seen;
        switch (m_change) {
        case Barn: seen.addRect(w * (1 - part) / 2, 0, w * part, h); break;
        case Blinds:
            for (int i = 0; i < 12; ++i)
                seen.addRect(0, i * h / 12.0, w, h / 12.0 * part);
            break;
        case Checkerboard:
            for (int i = 0; i < 12 * 9; ++i)
                seen.addRect((i % 12 - (i / 12 % 2) * 0.5) * w / 12.0, i / 12 * h / 8.0, w / 12.0 * part, h / 8.0);
            break;
        case Dissolve: {
            // The same places for all of the time
            QRandomGenerator random(1);
            static constexpr int dot = 4;
            for (int y = 0; y < h; y += dot) {
                for (int x = 0; x < w; x += dot) {
                    if (random.generateDouble() < part)
                        painter.drawPixmap(QPoint(x, y), after, QRect(x, y, dot, dot));
                }
            }
            return;
        }
        case Inset: seen.addRect(0, 0, w * part, h * part); break;
        case Plus:
            seen.setFillRule(Qt::WindingFill);
            seen.addRect(w * (1 - part) / 2, 0, w * part, h);
            seen.addRect(0, h * (1 - part) / 2, w, h * part);
            break;
        case Pixelate: {
            int const square = std::max(1, int(16 * (1 - std::abs(2 * part - 1))));
            auto const image = (part < 0.5 ? before : after).toImage();
            painter.drawImage(area, image.scaled(std::max(1, w / square), std::max(1, h / square), Qt::IgnoreAspectRatio, Qt::SmoothTransformation).scaled(w, h));
            return;
        }
        case RadialWipe:
            seen.moveTo(w / 2.0, h / 2.0);
            seen.arcTo(QRectF(w / 2.0 - w, h / 2.0 - w, 2.0 * w, 2.0 * w), 90, -360 * part);
            seen.closeSubpath();
            break;
        case Wheel:
            for (int i = 0; i < 4; ++i) {
                seen.moveTo(w / 2.0, h / 2.0);
                seen.arcTo(QRectF(w / 2.0 - w, h / 2.0 - w, 2.0 * w, 2.0 * w), 90 - i * 90, -90 * part);
                seen.closeSubpath();
            }
            break;
        case Slide: painter.drawPixmap(QPointF(-w * (1 - part), 0), after); return;
        case Stretch: painter.drawPixmap(QRectF(0, 0, w * part, h), after, area); return;
        case Spiral: {
            // Fields around the middle, from outside
            static constexpr int side = 8;
            int x = 0, y = 0, dx = 1, dy = 0;
            bool taken[side][side] {};
            for (int i = 0; i < side * side && i < part * side * side; ++i) {
                taken[y][x] = true;
                seen.addRect(x * w / double(side), y * h / double(side), w / double(side) + 0.5, h / double(side) + 0.5);
                int const nextX = x + dx, nextY = y + dy;
                if (nextX < 0 || nextY < 0 || nextX >= side || nextY >= side || taken[nextY][nextX])
                    std::tie(dx, dy) = std::pair(-dy, dx);
                x = std::clamp(x + dx, 0, side - 1);
                y = std::clamp(y + dy, 0, side - 1);
            }
            break;
        }
        case Wipe: seen.addRect(0, 0, w * part, h); break;
        default:
            painter.setOpacity(part);
            painter.drawPixmap(0, 0, after);
            return;
        }
        painter.setClipPath(seen, Qt::IntersectClip);
        painter.drawPixmap(0, 0, after);
    }

    QRect AreaOf(int button) const
    {
        static constexpr int middles[] = { 16, 41, 63, 92 };
        static constexpr int widths[] = { 20, 17, 17, 23 };
        return { Bar().x() + middles[button] - widths[button] / 2, Bar().y() + 3, widths[button], 17 };
    }

    int ButtonAt(QPoint point) const
    {
        for (int button : { Previous, Play, Next, Show }) {
            if (m_isHovered && !m_files.isEmpty() && AreaOf(button).contains(point))
                return button;
        }
        return None;
    }

    QString Folder() const { return Option("Folder", QStandardPaths::writableLocation(QStandardPaths::PicturesLocation)); }
    int Seconds() const { return std::clamp(Option("Seconds", QStringLiteral("15")).toInt(), 3, 3600); }
    void Schedule() { m_isPaused ? m_timer.stop() : m_timer.start(Seconds() * 1000); }

    static QStringList Look(QString const& folder, bool below)
    {
        QStringList filters;
        for (auto const& format : QImageReader::supportedImageFormats())
            filters << QStringLiteral("*.") + QString::fromLatin1(format);
        QStringList files;
        QDirIterator it(folder, filters, QDir::Files, below ? QDirIterator::Subdirectories : QDirIterator::NoIteratorFlags);
        while (it.hasNext() && files.size() < s_mostPictures)
            files << it.next();
        files.sort(Qt::CaseInsensitive);
        return files;
    }

    // Looking and opening may take a while.
    void Start()
    {
        bool const below = Option("Subfolders", QStringLiteral("true")) == QLatin1String("true");
        bool const shuffle = Option("Shuffle") == QLatin1String("true");
        m_change = std::clamp(Option("Change").toInt(), 0, int(Wheel));
        QStringList folders { Folder() };
        // Without any of the user's, those of Windows
        if (Option("Folder").isEmpty()) {
            if (auto const own = XdgPaths::FindResource("Wallpapers"))
                folders << QString::fromStdString(own->string());
        }
        QThreadPool::globalInstance()->start([self = QPointer<SlideShowGadget>(this), folders, below, shuffle] {
            QStringList files;
            for (auto const& folder : folders) {
                if (files.isEmpty())
                    files = Look(folder, below);
            }
            if (shuffle)
                std::shuffle(files.begin(), files.end(), *QRandomGenerator::global());
            QMetaObject::invokeMethod(qApp, [self, files = std::move(files)] {
                if (!self)
                    return;
                self->m_files = files;
                self->m_hasLooked = true;
                self->m_index = 0;
                self->Open();
                self->Schedule();
                self->update();
            });
        });
    }

    void Step(int by)
    {
        if (m_files.isEmpty())
            return;
        m_index = (m_index + by + m_files.size()) % m_files.size();
        Open();
    }

    void Open()
    {
        if (m_index >= m_files.size())
            return;
        auto const path = m_files[m_index];
        auto const ratio = devicePixelRatioF();
        auto const size = Inside().size() * ratio;
        QThreadPool::globalInstance()->start([self = QPointer<SlideShowGadget>(this), path, size, ratio] {
            QImageReader reader(path);
            reader.setAutoTransform(true);
            auto const full = reader.size();
            QImage image;
            // A damaged file could claim any size.
            if (!full.isValid() || (full.width() <= s_largestSide && full.height() <= s_largestSide)) {
                if (full.isValid()) {
                    bool const isTurned = reader.transformation() & QImageIOHandler::TransformationRotate90;
                    reader.setScaledSize(full.scaled(isTurned ? size.transposed() : size, Qt::KeepAspectRatio));
                }
                image = reader.read();
            }
            if (!image.isNull() && (image.width() > size.width() || image.height() > size.height()))
                image = image.scaled(size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            image.setDevicePixelRatio(ratio);
            QMetaObject::invokeMethod(qApp, [self, path, image, size, ratio] {
                if (!self || self->m_files.value(self->m_index) != path || self->Inside().size() * ratio != size)
                    return;
                self->m_before = self->m_picture;
                self->m_picture = QPixmap::fromImage(image);
                self->setToolTip(QFileInfo(path).fileName());
                self->m_fade.stop();
                if (!self->m_before.isNull() && self->m_change != NoChange)
                    self->m_fade.start();
                self->update();
            });
        });
    }

    Launcher m_launcher;
    QStringList m_files;
    qsizetype m_index { 0 };
    QPixmap m_picture;
    QPixmap m_before;
    QVariantAnimation m_fade;
    QTimer m_timer;
    bool m_isPaused { false };
    bool m_hasLooked { false };
    int m_change { NoChange };
    bool m_isHovered { false };
    bool m_isPressed { false };
    int m_button { None };
};

}

Gadget* MakeSlideShowGadget(int number) { return new SlideShowGadget(number); }

}
