// SPDX-License-Identifier: BSD-2-Clause
#include "TurnOffWindow.h"
#include "SessionEnd.h"
#include "ShutDownWindow.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/SoftText.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreShell/Banner.h>
#include <LibVitreShell/Power.h>
#include <LibVitreShell/SwitchUser.h>
#include <LibVitreShell/Welcome.h>
#include <LibVitreWayland/ShellClient.h>

#include <QKeyEvent>
#include <QPainter>
#include <QPushButton>

namespace Vitre {

namespace {

// A picture with its name below. The states are above each other: as usual,
// pressed, and with the pointer.
class PictureButton final : public QPushButton {
public:
    PictureButton(QPixmap const& strip, int first, QString const& text, QWidget* parent)
        : QPushButton(text, parent)
        , m_strip(strip)
        , m_first(first)
    {
        setAttribute(Qt::WA_Hover);
        setCursor(Qt::PointingHandCursor);
        setAutoDefault(false);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        if (!isEnabled())
            painter.setOpacity(0.35);
        int const state = isDown() ? 1 : underMouse() || hasFocus() ? 2 : 0;
        painter.drawPixmap((width() - 32) / 2, 0, m_strip, 0, (m_first + state) * 32, 32, 32);
        auto bold = font();
        bold.setBold(true);
        painter.setFont(bold);
        painter.setPen(Qt::white);
        // The letter to press isn't shown.
        painter.drawText(QRect(0, 38, width(), 16), Qt::AlignCenter | Qt::TextHideMnemonic, text());
    }

private:
    QPixmap const m_strip;
    int const m_first;
};

}

bool TurnOffWindow::IsAvailable()
{
    // Also with a classic scheme, but not beside the classic logon.
    return Welcome::IsWanted() && XdgPaths::Edition() == "XP" && !ImportedBitmap("ShutDownBackground").isNull() && !ImportedBitmap("ShutDownButtons").isNull() && !ImportedBitmap("LogOffButtons").isNull();
}

TurnOffWindow::TurnOffWindow(ShellClient& shell, Question question)
    : CoverWindow(question == Question::LogOff ? tr("Log Off Windows") : tr("Turn off computer"), ImportedBitmap("ShutDownBackground").size(), false)
    , m_background(ImportedBitmap("ShutDownBackground"))
    , m_flag(ImportedBitmap("ShutDownFlag"))
{
    // It has no frame.
    setFixedSize(m_background.size() + QSize(0, 1)); // with a line above the picture
    Content()->move(0, 0);
    QList<PictureButton*> buttons;
    auto const strip = Welcome::Picture(question == Question::LogOff ? "LogOffButtons" : "ShutDownButtons");
    auto const add = [&](int first, QString const& text, std::function<void()> action) {
        auto* button = new PictureButton(strip, first, text, Content());
        connect(button, &QPushButton::clicked, this, std::move(action));
        buttons << button;
        return button;
    };
    PictureButton* usual = nullptr;
    if (question == Question::LogOff) {
        if (SwitchUser::IsAvailable()) {
            // It locks this session first, and only then shows the login screen.
            add(0, tr("&Switch User"), [this] {
                SwitchUser::LockAndLeave();
                Screen().close();
            });
        }
        usual = add(3, tr("&Log Off"), [this, &shell] {
            SessionEnd::Start(shell, {});
            Screen().close();
        });
    } else {
        auto const act = [this, &shell](Power::Action action) {
            return [this, &shell, action] {
                ShutDownWindow::Do(shell, action);
                Screen().close();
            };
        };
        add(3, tr("&Stand By"), act(Power::Action::StandBy))->setEnabled(!Power::CommandFor(Power::Action::StandBy).isEmpty());
        usual = add(0, tr("T&urn Off"), act(Power::Action::ShutDown));
        add(6, tr("&Restart"), act(Power::Action::Restart));
    }
    int const space = width() / int(buttons.size() + 1);
    int const pitch = std::min(space + 8, 86);
    int const left = (width() - pitch * int(buttons.size() - 1)) / 2;
    for (int i = 0; i < buttons.size(); ++i)
        buttons[i]->setGeometry(left + i * pitch - 40, 81, 80, 55);
    auto* cancel = new QPushButton(tr("Cancel"), Content());
    cancel->setGeometry(width() - 70, height() - 31, 60, 21);
    connect(cancel, &QPushButton::clicked, this, &TurnOffWindow::Leave);
    usual->setFocus();
}

// A bare letter is enough, as nothing can be typed here.
void TurnOffWindow::keyPressEvent(QKeyEvent* event)
{
    auto const typed = event->text().toUpper();
    for (auto* button : Content()->findChildren<QPushButton*>()) {
        auto const at = button->text().indexOf(QLatin1Char('&'));
        if (!typed.isEmpty() && at >= 0 && button->isEnabled() && button->text().mid(at + 1, 1).toUpper() == typed) {
            button->click();
            return;
        }
    }
    CoverWindow::keyPressEvent(event);
}

void TurnOffWindow::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.drawPixmap(0, 0, m_background, 0, 0, width(), 1);
    painter.drawPixmap(0, 1, m_background);
    painter.drawPixmap(width() - m_flag.width() - 1, 2, m_flag);
    painter.setFont(SoftFont(QStringLiteral("Franklin Gothic Medium"), 20));
    painter.setPen(Qt::white);
    painter.drawText(QRect(11, 1, width() - 70, 42), Qt::AlignVCenter | Qt::AlignLeft, windowTitle());
    painter.setPen(Qt::black);
    painter.drawRect(rect().adjusted(0, 0, -1, -1));
}

}
