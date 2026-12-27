// SPDX-License-Identifier: BSD-2-Clause
// "Sound Recorder": the small window with one button since Windows Vista, and the one with
// the wave and five buttons before. The sound server's own program records.
#include "Widgets.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/About.h>
#include <LibVitreShell/HelpMenu.h>
#include <LibVitreShell/MissingParts.h>
#include <LibVitreWayland/ShellClient.h>

#include <QApplication>
#include <QCloseEvent>
#include <QCoreApplication>
#include <QDateTime>
#include <QDialog>
#include <QFile>
#include <QFileDialog>
#include <QLocale>
#include <QMainWindow>
#include <QMenuBar>
#include <QMessageBox>
#include <QPainter>
#include <QProcess>
#include <QStandardPaths>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace Vitre {

namespace {

QString Tr(char const* text) { return QCoreApplication::translate("Vitre::Recorder", text); }

constexpr int s_rate = 44100;
constexpr qsizetype s_most = qsizetype(s_rate) * 2 * 60 * 60 * 3; // three hours

// Whole numbers of 16 bits, one channel
class Recording final : public QObject {
public:
    std::function<void()> changed;
    std::function<void(QString const&)> failed;

    explicit Recording(QObject* parent)
        : QObject(parent)
    {
        connect(&m_process, &QProcess::readyReadStandardOutput, this, [this] {
            m_samples += m_process.readAllStandardOutput();
            if (m_samples.size() > s_most)
                Stop();
            changed();
        });
        connect(&m_process, &QProcess::finished, this, [this] {
            if (m_isPlaying)
                m_isPlaying = false;
            else if (m_isWanted && failed)
                failed(QString::fromLocal8Bit(m_process.readAllStandardError()).trimmed());
            m_isWanted = false;
            changed();
        });
        m_clock.setInterval(50);
        connect(&m_clock, &QTimer::timeout, this, [this] {
            if (!m_isPlaying)
                m_clock.stop();
            changed();
        });
    }

    bool IsRecording() const { return m_process.state() != QProcess::NotRunning && !m_isPlaying; }
    bool IsPlaying() const { return m_isPlaying; }
    bool IsEmpty() const { return m_samples.isEmpty(); }
    double Length() const { return double(m_samples.size()) / 2 / s_rate; }
    double Position() const { return m_isPlaying ? std::min(Length(), m_from + double(QDateTime::currentMSecsSinceEpoch() - m_playedSince) / 1000) : m_from; }
    void SetPosition(double seconds) { m_from = std::clamp(seconds, 0.0, Length()); }
    bool IsSaved() const { return m_saved == m_samples.size(); }
    void Clear()
    {
        Stop();
        m_samples.clear();
        m_saved = 0;
        m_from = 0;
    }

    void Record()
    {
        Stop();
        // What was there from here on is recorded over, as in the original.
        m_samples.truncate(qsizetype(m_from * s_rate) * 2);
        Start({ { QStringLiteral("parec"), QStringLiteral("--raw"), QStringLiteral("--format=s16le"), QStringLiteral("--rate=%1").arg(s_rate), QStringLiteral("--channels=1"), QStringLiteral("--latency-msec=40") },
            { QStringLiteral("arecord"), QStringLiteral("-q"), QStringLiteral("-t"), QStringLiteral("raw"), QStringLiteral("-f"), QStringLiteral("S16_LE"), QStringLiteral("-r"), QString::number(s_rate), QStringLiteral("-c"), QStringLiteral("1") } });
        m_isWanted = true;
        m_saved = -1;
    }
    void Play()
    {
        Stop();
        if (m_from >= Length())
            m_from = 0;
        m_isPlaying = true;
        if (!Start({ { QStringLiteral("pacat"), QStringLiteral("--raw"), QStringLiteral("--format=s16le"), QStringLiteral("--rate=%1").arg(s_rate), QStringLiteral("--channels=1") }, { QStringLiteral("aplay"), QStringLiteral("-q"), QStringLiteral("-t"), QStringLiteral("raw"), QStringLiteral("-f"), QStringLiteral("S16_LE"), QStringLiteral("-r"), QString::number(s_rate), QStringLiteral("-c"), QStringLiteral("1") } })) {
            m_isPlaying = false;
            return;
        }
        m_playedSince = QDateTime::currentMSecsSinceEpoch();
        m_process.write(m_samples.constData() + qsizetype(m_from * s_rate) * 2, m_samples.size() - qsizetype(m_from * s_rate) * 2);
        m_process.closeWriteChannel();
        m_clock.start();
    }
    void Stop()
    {
        bool const wasRecording = IsRecording();
        auto const position = Position();
        m_isWanted = false;
        if (m_process.state() != QProcess::NotRunning) {
            m_process.terminate();
            if (!m_process.waitForFinished(1000))
                m_process.kill();
            m_process.waitForFinished(500);
            if (wasRecording)
                m_samples += m_process.readAllStandardOutput();
        }
        m_samples.truncate(m_samples.size() / 2 * 2);
        m_isPlaying = false;
        m_from = wasRecording ? Length() : position;
    }

    // The loudest one of each piece, from 0 to 1
    QList<double> Wave(double from, double until, int pieces) const
    {
        QList<double> wave;
        for (int i = 0; i < pieces; ++i) {
            auto at = qsizetype((from + (until - from) * i / pieces) * s_rate);
            auto const end = std::min(qsizetype((from + (until - from) * (i + 1) / pieces) * s_rate), m_samples.size() / 2);
            int most = 0;
            for (at = std::max<qsizetype>(at, 0); at < end; ++at)
                most = std::max(most, std::abs(int(Sample(at))));
            wave << double(most) / 32768;
        }
        return wave;
    }

    bool Load(QString const& path)
    {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly) || file.size() > s_most)
            return false;
        auto const data = file.readAll();
        auto const number = [&](qsizetype at, int bytes) {
            quint32 value = 0;
            for (int i = 0; i < bytes && at + i < data.size(); ++i)
                value |= quint32(uchar(data[at + i])) << (8 * i);
            return value;
        };
        if (!data.startsWith("RIFF") || data.mid(8, 4) != "WAVE")
            return false;
        int channels = 0;
        int rate = 0;
        int bits = 0;
        for (qsizetype at = 12; at + 8 <= data.size();) {
            auto const size = qsizetype(number(at + 4, 4));
            if (data.mid(at, 4) == "fmt " && number(at + 8, 2) == 1) {
                channels = int(number(at + 10, 2));
                rate = int(number(at + 12, 4));
                bits = int(number(at + 22, 2));
            } else if (data.mid(at, 4) == "data") {
                if (channels < 1 || channels > 8 || rate < 4000 || rate > 200000 || (bits != 8 && bits != 16))
                    return false;
                Clear();
                auto const frame = channels * bits / 8;
                auto const frames = std::min(size, data.size() - at - 8) / frame;
                auto const count = qsizetype(double(frames) * s_rate / rate);
                if (count * 2 > s_most)
                    return false;
                m_samples.resize(count * 2);
                for (qsizetype i = 0; i < count; ++i) {
                    auto const from = at + 8 + std::min(frames - 1, qsizetype(double(i) * rate / s_rate)) * frame;
                    auto const value = bits == 8 ? qint16((int(static_cast<unsigned char>(data[from])) - 128) * 256) : qint16(number(from, 2));
                    std::memcpy(m_samples.data() + i * 2, &value, 2);
                }
                m_saved = m_samples.size();
                return true;
            }
            at += 8 + size + size % 2;
        }
        return false;
    }
    bool Save(QString const& path)
    {
        QByteArray head = "RIFF";
        auto const put = [&](quint32 value, int bytes) {
            for (int i = 0; i < bytes; ++i)
                head += char(value >> (8 * i));
        };
        put(quint32(36 + m_samples.size()), 4);
        head += "WAVEfmt ";
        put(16, 4);
        put(1, 2);
        put(1, 2);
        put(s_rate, 4);
        put(s_rate * 2, 4);
        put(2, 2);
        put(16, 2);
        head += "data";
        put(quint32(m_samples.size()), 4);
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate) || file.write(head) != head.size() || file.write(m_samples) != m_samples.size() || !file.flush())
            return false;
        m_saved = m_samples.size();
        return true;
    }

private:
    qint16 Sample(qsizetype at) const
    {
        qint16 value = 0;
        std::memcpy(&value, m_samples.constData() + at * 2, 2);
        return value;
    }
    bool Start(QList<QStringList> const& commands)
    {
        for (auto const& command : commands) {
            if (QStandardPaths::findExecutable(command.first()).isEmpty())
                continue;
            m_process.start(command.first(), command.mid(1));
            return true;
        }
        if (failed)
            failed(Tr("Neither the tools of PulseAudio nor those of ALSA are installed."));
        return false;
    }

    QProcess m_process;
    QTimer m_clock;
    QByteArray m_samples;
    qsizetype m_saved { 0 };
    double m_from { 0 };
    qint64 m_playedSince { 0 };
    bool m_isPlaying { false };
    bool m_isWanted { false };
};

// "0:00:07"
QString TimeOf(double seconds)
{
    auto const whole = qint64(seconds);
    return QStringLiteral("%1:%2:%3").arg(whole / 3600).arg(whole / 60 % 60, 2, 10, QLatin1Char('0')).arg(whole % 60, 2, 10, QLatin1Char('0'));
}

bool SaveAs(QWidget& window, Recording& recording)
{
    auto path = QFileDialog::getSaveFileName(&window, Tr("Save As"), QStandardPaths::writableLocation(QStandardPaths::MusicLocation) + QLatin1Char('/') + Tr("Untitled.wav"), Tr("Sounds (*.wav)"));
    if (path.isEmpty())
        return false;
    if (QFileInfo(path).suffix().isEmpty())
        path += QStringLiteral(".wav");
    if (recording.Save(path))
        return true;
    QMessageBox::warning(&window, Tr("Sound Recorder"), Tr("\"%1\" could not be saved.").arg(path));
    return false;
}

void ShowFailure(QWidget& window, QString const& what)
{
    QMessageBox::warning(&window, Tr("Sound Recorder"), what.isEmpty() ? Tr("Nothing could be recorded. Make sure that a microphone is connected.") : Tr("Nothing could be recorded:\n\n%1").arg(what));
}

// How loud it is, as the bar in the window of Windows Vista
class Meter final : public QWidget {
public:
    using QWidget::QWidget;
    void Set(double level)
    {
        m_level = std::max(level, m_level * 0.8); // sinks slowly
        update();
    }
    void Clear()
    {
        m_level = 0;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        QLinearGradient back(0, 0, 0, height());
        back.setColorAt(0, QColor(203, 203, 203));
        back.setColorAt(1, QColor(222, 222, 222));
        painter.fillRect(rect(), back);
        painter.setPen(QColor(178, 178, 178));
        painter.drawRect(rect().adjusted(0, 0, -1, -1));
        // The ear hears powers of ten.
        double const part = m_level > 0.001 ? std::clamp(1 + std::log10(m_level) / 3, 0.0, 1.0) : 0;
        int const wide = int((width() - 2) * part);
        QLinearGradient green(1, 0, width() - 1, 0);
        green.setColorAt(0, QColor(45, 175, 45));
        green.setColorAt(0.8, QColor(140, 220, 60));
        green.setColorAt(1, QColor(240, 210, 40));
        painter.fillRect(1, 1, wide, height() - 2, green);
    }

private:
    double m_level { 0 };
};

class SmallRecorder final : public QDialog {
public:
    SmallRecorder()
        : m_recording(this)
    {
        setAttribute(Qt::WA_DeleteOnClose);
        setWindowTitle(Tr("Sound Recorder"));
        setWindowIcon(QIcon::fromTheme(QStringLiteral("sound-recorder"), QIcon::fromTheme(QStringLiteral("audio-input-microphone"))));
        MarkAsDialog(*this);
        m_button = new QPushButton(this);
        m_button->setGeometry(2, 2, 112, 26);
        m_time = Text(this, TimeOf(0), 116, 7, 66, 17);
        m_time->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        m_meter = new Meter(this);
        m_meter->setGeometry(188, 3, 147, 25);
        auto* help = new QToolButton(this);
        help->setAutoRaise(true);
        help->setIcon(QIcon::fromTheme(QStringLiteral("help"), QIcon::fromTheme(QStringLiteral("help-contents"))));
        help->setIconSize({ 16, 16 });
        help->setGeometry(345, 3, 38, 24);
        help->setAccessibleName(Tr("Help"));
        connect(help, &QToolButton::clicked, this, [this] { CreateAboutDialog(this, Tr("Sound Recorder"), windowIcon())->show(); });
        m_recording.changed = [this] { Show(); };
        m_recording.failed = [this](QString const& what) {
            QTimer::singleShot(0, this, [this, what] {
                Show();
                ShowFailure(*this, what);
            });
        };
        connect(m_button, &QPushButton::clicked, this, &SmallRecorder::Press);
        setFixedSize(388, 31);
        Show();
    }

private:
    void Press()
    {
        if (!m_recording.IsRecording()) {
            m_recording.Record();
            Show();
            return;
        }
        m_recording.Stop();
        Show();
        if (m_recording.IsEmpty())
            return;
        // Without a file, it can go on, as in the original.
        if (SaveAs(*this, m_recording))
            m_recording.Clear();
        Show();
    }
    void Show()
    {
        bool const is = m_recording.IsRecording();
        QPixmap sign(16, 16);
        sign.fill(Qt::transparent);
        QPainter painter(&sign);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(is ? QColor(30, 90, 200) : QColor(224, 0, 0));
        is ? painter.drawRect(4, 4, 8, 8) : painter.drawEllipse(QRectF(4, 4, 8, 8));
        painter.end();
        m_button->setIcon(sign);
        m_button->setText(is ? Tr("&Stop Recording") : m_recording.IsEmpty() ? Tr("&Start Recording") : Tr("&Resume Recording"));
        m_button->resize(is || m_recording.IsEmpty() ? 112 : 122, 26);
        m_time->setText(TimeOf(m_recording.Length()));
        is ? m_meter->Set(m_recording.Wave(m_recording.Length() - 0.1, m_recording.Length(), 1).first()) : m_meter->Clear();
    }
    void closeEvent(QCloseEvent* event) override
    {
        m_recording.Stop();
        if (!m_recording.IsEmpty() && !m_recording.IsSaved()) {
            auto const answer = QMessageBox::question(this, windowTitle(), Tr("Do you want to save what you have recorded?"), QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel);
            if (answer == QMessageBox::Cancel || (answer == QMessageBox::Yes && !SaveAs(*this, m_recording))) {
                event->ignore();
                return;
            }
        }
        QDialog::closeEvent(event);
    }

    Recording m_recording;
    QPushButton* m_button;
    QLabel* m_time;
    Meter* m_meter;
};

// The green line on black
class WaveView final : public QWidget {
public:
    explicit WaveView(Recording const& recording)
        : m_recording(recording)
    {
        setFixedSize(108, 40);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.fillRect(rect(), Qt::black);
        painter.setPen(QColor(0, 255, 0));
        double const at = m_recording.IsRecording() ? m_recording.Length() : m_recording.Position();
        auto const wave = m_recording.Wave(at - 0.1, at, width());
        for (int x = 0; x < width(); ++x) {
            int const high = int(wave[x] * (height() / 2 - 2));
            painter.drawLine(x, height() / 2 - high, x, height() / 2 + high);
        }
    }

private:
    Recording const& m_recording;
};

class ClassicRecorder final : public QMainWindow {
public:
    ClassicRecorder()
        : m_recording(this)
    {
        setAttribute(Qt::WA_DeleteOnClose);
        setWindowIcon(QIcon::fromTheme(QStringLiteral("sound-recorder"), QIcon::fromTheme(QStringLiteral("audio-input-microphone"))));
        auto* content = new QWidget;
        auto* column = new QVBoxLayout(content);
        column->setContentsMargins(8, 6, 8, 8);
        column->setSpacing(8);
        auto* top = new QHBoxLayout;
        m_position = new QLabel;
        m_length = new QLabel;
        m_wave = new WaveView(m_recording);
        top->addWidget(m_position);
        top->addWidget(m_wave);
        top->addWidget(m_length);
        column->addLayout(top);
        m_slider = new QSlider(Qt::Horizontal);
        m_slider->setAccessibleName(Tr("Position"));
        column->addWidget(m_slider);
        auto* row = new QHBoxLayout;
        row->setSpacing(2);
        auto const add = [&](char const* icon, QString const& name, auto&& act) {
            auto* button = new QPushButton(QIcon::fromTheme(QLatin1String(icon)), {});
            button->setIconSize({ 16, 16 });
            button->setFixedSize(46, 26);
            button->setToolTip(name);
            button->setAccessibleName(name);
            connect(button, &QPushButton::clicked, this, act);
            row->addWidget(button);
            return button;
        };
        m_start = add("media-seek-backward", Tr("Seek To Start"), [this] { Seek(0); });
        m_end = add("media-seek-forward", Tr("Seek To End"), [this] { Seek(m_recording.Length()); });
        m_play = add("media-playback-start", Tr("Play"), [this] {
            m_recording.Play();
            Show();
        });
        m_stop = add("media-playback-stop", Tr("Stop"), [this] {
            m_recording.Stop();
            Show();
        });
        m_record = add("media-record", Tr("Record"), [this] {
            m_recording.Record();
            Show();
        });
        column->addLayout(row);
        setCentralWidget(content);
        auto* file = menuBar()->addMenu(Tr("&File"));
        file->addAction(Tr("&New"), QKeySequence::New, this, [this] {
            if (MayLose()) {
                m_recording.Clear();
                m_path.clear();
                Show();
            }
        });
        file->addAction(Tr("&Open..."), QKeySequence::Open, this, [this] {
            auto const path = MayLose() ? QFileDialog::getOpenFileName(this, Tr("Open"), {}, Tr("Sounds (*.wav)")) : QString();
            if (path.isEmpty())
                return;
            if (m_recording.Load(path))
                m_path = path;
            else
                QMessageBox::warning(this, Tr("Sound Recorder"), Tr("\"%1\" is not a sound that can be opened here.").arg(QFileInfo(path).fileName()));
            Show();
        });
        file->addAction(Tr("&Save"), QKeySequence::Save, this, [this] { Save(); });
        file->addAction(Tr("Save &As..."), this, [this] {
            SaveAs(*this, m_recording);
            Show();
        });
        file->addSeparator();
        file->addAction(Tr("E&xit"), this, &QWidget::close);
        AddHelpMenu(*this, Tr("Sound Recorder"));
        connect(m_slider, &QSlider::sliderMoved, this, [this](int value) { Seek(double(value) / 100); });
        m_recording.changed = [this] { Show(); };
        m_recording.failed = [this](QString const& what) { QTimer::singleShot(0, this, [this, what] { ShowFailure(*this, what); }); };
        Show();
        setFixedSize(sizeHint());
    }

private:
    void Seek(double seconds)
    {
        m_recording.Stop();
        m_recording.SetPosition(seconds);
        Show();
    }
    bool Save()
    {
        bool const isSaved = m_path.isEmpty() ? SaveAs(*this, m_recording) : m_recording.Save(m_path);
        Show();
        return isSaved;
    }
    bool MayLose()
    {
        m_recording.Stop();
        if (m_recording.IsEmpty() || m_recording.IsSaved())
            return true;
        auto const answer = QMessageBox::question(this, Tr("Sound Recorder"), Tr("The sound has been changed. Do you want to save the changes?"), QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel);
        return answer == QMessageBox::No || (answer == QMessageBox::Yes && Save());
    }
    void Show()
    {
        setWindowTitle(Tr("%1 - Sound Recorder").arg(m_path.isEmpty() ? Tr("Sound") : QFileInfo(m_path).fileName()));
        QLocale const locale;
        double const at = m_recording.IsRecording() ? m_recording.Length() : m_recording.Position();
        m_position->setText(Tr("Position:\n%1 sec.").arg(locale.toString(at, 'f', 2)));
        m_length->setText(Tr("Length:\n%1 sec.").arg(locale.toString(m_recording.Length(), 'f', 2)));
        m_slider->setRange(0, int(m_recording.Length() * 100));
        if (!m_slider->isSliderDown())
            m_slider->setValue(int(at * 100));
        bool const isBusy = m_recording.IsRecording() || m_recording.IsPlaying();
        bool const hasSound = !m_recording.IsEmpty() && !m_recording.IsRecording();
        m_start->setEnabled(hasSound);
        m_end->setEnabled(hasSound);
        m_play->setEnabled(hasSound && !isBusy);
        m_stop->setEnabled(isBusy);
        m_record->setEnabled(!isBusy);
        m_wave->update();
    }
    void closeEvent(QCloseEvent* event) override { MayLose() ? event->accept() : event->ignore(); }

    Recording m_recording;
    QString m_path;
    QLabel* m_position;
    QLabel* m_length;
    WaveView* m_wave;
    QSlider* m_slider;
    QPushButton* m_start;
    QPushButton* m_end;
    QPushButton* m_play;
    QPushButton* m_stop;
    QPushButton* m_record;
};

}

void ShowRecorder()
{
    if (XdgPaths::IsSince("Vista"))
        (new SmallRecorder)->show();
    else
        (new ClassicRecorder)->show();
}

}
