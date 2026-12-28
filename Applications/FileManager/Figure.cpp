// SPDX-License-Identifier: BSD-2-Clause
#include "Figure.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/Sound.h>
#include <LibVitreCore/XdgPaths.h>

#include <QMouseEvent>
#include <QPainter>
#include <QRandomGenerator>

namespace Vitre {

static constexpr char const* s_all[] = { "Rover", "Merlin", "Earl", "Courtney" };

static std::optional<std::filesystem::path> FileOf(QString const& name, char const* file)
{
    return XdgPaths::FindResource("Characters/" + name.toStdString() + "/" + file);
}

Figure::Figure(QWidget* parent)
    : QWidget(parent)
{
    m_step.setSingleShot(true);
    m_step.setTimerType(Qt::PreciseTimer);
    connect(&m_step, &QTimer::timeout, this, &Figure::Next);
    m_idle.setSingleShot(true);
    connect(&m_idle, &QTimer::timeout, this, [this] {
        // Those of Microsoft Agent have several of them.
        QStringList names;
        for (auto it = m_motions.cbegin(); it != m_motions.cend(); ++it) {
            if (it.key().startsWith(QLatin1String("IDLE")) || it.key() == QLatin1String("BLINK"))
                names << it.key();
        }
        if (names.isEmpty())
            return;
        names.sort();
        Play(names[QRandomGenerator::global()->bounded(int(names.size()))]);
    });
    setToolTip(tr("Click here for more options"));
}

QStringList Figure::Names()
{
    QStringList names;
    for (auto const* name : s_all) {
        if (FileOf(QLatin1String(name), "Character.ini"))
            names << QLatin1String(name);
    }
    return names;
}

QString Figure::Description(QString const& name)
{
    auto const file = FileOf(name, "Character.ini");
    auto const text = file ? ConfigFile::Load(*file) : std::nullopt;
    return text ? QString::fromStdString(text->Get("Character", "Description").value_or("")) : QString();
}

bool Figure::Load(QString const& name)
{
    m_step.stop();
    m_idle.stop();
    m_motions.clear();
    m_frames = {};
    m_name = name;
    m_wanted.clear();
    auto const file = FileOf(name, "Character.ini");
    auto const picture = FileOf(name, "Frames.png");
    auto const text = file && picture ? ConfigFile::Load(*file) : std::nullopt;
    if (!text)
        return false;
    m_directory = QString::fromStdString(file->parent_path().string());
    m_frames.load(QString::fromStdString(picture->string()));
    m_columns = std::max(1, text->GetInt("Character", "Columns").value_or(32));
    setFixedSize(std::clamp(text->GetInt("Character", "Width").value_or(80), 16, 512), std::clamp(text->GetInt("Character", "Height").value_or(80), 16, 512));
    for (auto const& key : text->Keys("Motions")) {
        QList<Frame> frames;
        for (auto const& part : QString::fromStdString(text->Get("Motions", key).value_or("")).split(QLatin1Char(' '), Qt::SkipEmptyParts)) {
            auto const numbers = part.split(QLatin1Char(','));
            Frame frame { numbers.value(0).toInt(), numbers.value(1).toInt(), numbers.value(2).toInt(), numbers.value(3).toInt(), {} };
            for (qsizetype i = 4; i + 1 < numbers.size(); i += 2)
                frame.branches << std::pair { numbers[i].toInt(), numbers[i + 1].toInt() };
            frames << frame;
        }
        if (!frames.isEmpty())
            m_motions[QString::fromStdString(key).toUpper()] = frames;
    }
    if (m_frames.isNull() || m_motions.isEmpty()) {
        m_frames = {};
        return false;
    }
    Begin(QStringLiteral("RESTPOSE"));
    return true;
}

void Figure::Play(QString const& motion, bool isLasting, std::function<void()> then)
{
    auto const name = motion.toUpper();
    if (!m_motions.contains(name)) {
        if (then)
            then();
        return;
    }
    m_wanted = name;
    m_wantedLasts = isLasting;
    m_wantedThen = std::move(then);
    m_idle.stop();
    // What it does now comes to its end first, on the shortest way.
    if (!m_step.isActive())
        End();
}

void Figure::DoTrick()
{
    QStringList names;
    for (auto const* name : { "Greet", "Pleased", "Congratulate", "Congratulate_2", "GetAttention", "Sports", "Books", "Travel", "Money", "Celebrity", "Cooking", "Shopping", "DoMagic1", "Wave", "Announce", "Thinking", "Surprised", "Embarrassed" }) {
        if (Has(QLatin1String(name)) && m_now != QString::fromLatin1(name).toUpper())
            names << QLatin1String(name);
    }
    if (!names.isEmpty())
        Play(names[QRandomGenerator::global()->bounded(int(names.size()))]);
}

void Figure::Begin(QString const& motion)
{
    m_now = m_motions.contains(motion) ? motion : m_motions.cbegin().key();
    Show(0);
}

void Figure::Show(int frame)
{
    m_frame = frame;
    auto const& now = m_motions[m_now][frame];
    update();
    if (now.sound >= 0 && !m_isQuiet && isVisible())
        Sound::PlayFile((m_directory + QStringLiteral("/%1.wav").arg(now.sound)).toStdString());
    if (isVisible())
        m_step.start(std::max(10, now.milliseconds));
}

void Figure::Next()
{
    auto const& frames = m_motions[m_now];
    auto const& now = frames[m_frame];
    auto const go = [&](int to) {
        if (to < 0 || to >= frames.size())
            End();
        else
            Show(to);
    };
    // Whoever wants something else needn't wait for all of it.
    if (!m_wanted.isEmpty()) {
        bool const hasExits = std::ranges::any_of(frames, [](Frame const& frame) { return frame.exit >= 0; });
        if (now.exit >= 0) {
            go(now.exit > m_frame ? now.exit : m_frame + 1);
            return;
        }
        go(hasExits || m_frame + 1 < frames.size() ? m_frame + 1 : -1);
        return;
    }
    int chance = QRandomGenerator::global()->bounded(100);
    for (auto const& [to, percent] : now.branches) {
        if (chance < percent) {
            go(to);
            return;
        }
        chance -= percent;
    }
    go(m_frame + 1);
}

void Figure::End()
{
    auto const then = std::exchange(m_then, {});
    if (!m_wanted.isEmpty()) {
        auto const next = std::exchange(m_wanted, {});
        m_isLasting = m_wantedLasts;
        m_then = std::exchange(m_wantedThen, {});
        Begin(next);
    } else if (m_isLasting) {
        Show(0);
        m_then = then;
        return;
    } else {
        // It rests, with the picture that it always comes back to.
        bool const isGone = m_now == QLatin1String("HIDE") || m_now == QLatin1String("HIDEQUICK");
        if (!isGone && m_motions.contains(QStringLiteral("RESTPOSE"))) {
            m_now = QStringLiteral("RESTPOSE");
            m_frame = 0;
        }
        update();
        WaitForIdle();
    }
    if (then)
        then();
}

void Figure::WaitForIdle()
{
    if (isVisible())
        m_idle.start(3000 + QRandomGenerator::global()->bounded(9000));
}

void Figure::paintEvent(QPaintEvent*)
{
    if (m_frames.isNull() || !m_motions.contains(m_now))
        return;
    int const picture = m_motions[m_now][m_frame].picture;
    if (picture < 0)
        return;
    QPainter painter(this);
    painter.drawPixmap(0, 0, m_frames, picture % m_columns * width(), picture / m_columns * height(), width(), height());
}

void Figure::mousePressEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton)
        Q_EMIT Clicked();
}

void Figure::contextMenuEvent(QContextMenuEvent* event)
{
    event->accept();
    Q_EMIT Clicked();
}

void Figure::showEvent(QShowEvent*)
{
    if (!m_step.isActive())
        WaitForIdle();
}

// Nobody has to pay for what can't be seen.
void Figure::hideEvent(QHideEvent*)
{
    m_step.stop();
    m_idle.stop();
}

}
