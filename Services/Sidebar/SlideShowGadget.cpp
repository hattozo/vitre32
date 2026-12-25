// SPDX-License-Identifier: BSD-2-Clause
#include "Gadget.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/Launcher.h>
#include <LibVitreWayland/ShellClient.h>

#include <QCheckBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDirIterator>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QImageReader>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QPainterPath>
#include <QPushButton>
#include <QRandomGenerator>
#include <QSpinBox>
#include <QStandardPaths>
#include <QThreadPool>
#include <QTimer>
#include <QVariantAnimation>

#include <algorithm>

namespace Vitre {

namespace {

constexpr QRect s_inside(4, 5, 120, 90); // of the frame
constexpr QRect s_bar(8, 68, 112, 23);
constexpr int s_mostPictures = 5000;
constexpr int s_largestSide = 20000; // of a picture that is worth opening

enum Button { None = -1, Previous, Play, Next, Show };

class SlideShowGadget final : public Gadget {
public:
    explicit SlideShowGadget(int number)
        : Gadget(number, { 130, 100 })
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

    void ShowOptions() override
    {
        QDialog dialog;
        dialog.setWindowTitle(tr("Slide Show"));
        MarkAsDialog(dialog);
        auto* form = new QFormLayout(&dialog);
        auto* folder = new QLineEdit(Folder());
        folder->setMinimumWidth(220);
        auto* browse = new QPushButton(tr("&Browse..."));
        auto* row = new QHBoxLayout;
        row->addWidget(folder);
        row->addWidget(browse);
        connect(browse, &QPushButton::clicked, &dialog, [&] {
            if (auto const chosen = QFileDialog::getExistingDirectory(&dialog, tr("Browse"), folder->text()); !chosen.isEmpty())
                folder->setText(chosen);
        });
        auto* below = new QCheckBox(tr("&Include subfolders"));
        below->setChecked(Option("Subfolders", QStringLiteral("true")) == QLatin1String("true"));
        auto* seconds = new QSpinBox;
        seconds->setRange(3, 3600);
        seconds->setSuffix(tr(" seconds"));
        seconds->setValue(Seconds());
        auto* shuffle = new QCheckBox(tr("&Shuffle pictures"));
        shuffle->setChecked(Option("Shuffle") == QLatin1String("true"));
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        form->addRow(tr("&Folder:"), row);
        form->addRow(below);
        form->addRow(tr("Show &each picture:"), seconds);
        form->addRow(shuffle);
        form->addRow(buttons);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        QPointer<SlideShowGadget> const self(this);
        if (dialog.exec() != QDialog::Accepted || !self)
            return;
        auto const word = [](QCheckBox const& box) { return box.isChecked() ? QStringLiteral("true") : QStringLiteral("false"); };
        SetOption("Folder", folder->text());
        SetOption("Subfolders", word(*below));
        SetOption("Seconds", QString::number(seconds->value()));
        SetOption("Shuffle", word(*shuffle));
        Start();
    }

    void SetHovered(bool isHovered) override
    {
        m_isHovered = isHovered;
        m_button = None;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        // Its middle is black.
        painter.drawPixmap(0, 0, GadgetPicture(QStringLiteral("SlideShow/slideshow_glass_frame.png")));
        double const part = m_fade.state() == QAbstractAnimation::Running ? m_fade.currentValue().toDouble() : 1;
        painter.setClipRect(s_inside);
        if (part < 1)
            painter.drawPixmap(s_inside, m_before);
        painter.setOpacity(part);
        painter.drawPixmap(s_inside, m_picture);
        painter.setOpacity(1);
        if (m_picture.isNull() && m_files.isEmpty()) {
            painter.setPen(Qt::white);
            painter.drawText(s_inside.adjusted(4, 0, -4, 0), Qt::AlignCenter | Qt::TextWordWrap, tr("There are no pictures in this folder."));
        }
        painter.setClipping(false);
        if (!m_isHovered || m_files.isEmpty())
            return;
        painter.drawPixmap(s_bar.topLeft(), GadgetPicture(QStringLiteral("SlideShow/bg_sidebar.png")));
        painter.fillRect(s_bar.x() + 78, s_bar.y() + 5, 1, 13, QColor(255, 255, 255, 110));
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
    static QRect AreaOf(int button)
    {
        static constexpr int middles[] = { 16, 41, 63, 92 };
        static constexpr int widths[] = { 20, 17, 17, 23 };
        return { s_bar.x() + middles[button] - widths[button] / 2, s_bar.y() + 3, widths[button], 17 };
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
        auto const size = s_inside.size() * devicePixelRatioF();
        QThreadPool::globalInstance()->start([self = QPointer<SlideShowGadget>(this), path, size] {
            QImageReader reader(path);
            reader.setAutoTransform(true);
            auto const full = reader.size();
            QImage image;
            // A damaged file could claim any size.
            if (!full.isValid() || (full.width() <= s_largestSide && full.height() <= s_largestSide)) {
                if (full.isValid()) {
                    bool const isTurned = reader.transformation() & QImageIOHandler::TransformationRotate90;
                    reader.setScaledSize(full.scaled(isTurned ? size.transposed() : size, Qt::KeepAspectRatioByExpanding));
                }
                image = reader.read();
            }
            if (!image.isNull()) {
                image = image.scaled(size, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
                image = image.copy((image.width() - size.width()) / 2, (image.height() - size.height()) / 2, size.width(), size.height());
            }
            QMetaObject::invokeMethod(qApp, [self, path, image] {
                if (!self || self->m_files.value(self->m_index) != path)
                    return;
                self->m_before = self->m_picture;
                self->m_picture = QPixmap::fromImage(image);
                self->setToolTip(QFileInfo(path).fileName());
                self->m_fade.stop();
                if (!self->m_before.isNull())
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
    bool m_isHovered { false };
    bool m_isPressed { false };
    int m_button { None };
};

}

Gadget* MakeSlideShowGadget(int number) { return new SlideShowGadget(number); }

}
