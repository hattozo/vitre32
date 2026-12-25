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

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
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
        int const state = isDown() ? 1 : underMouse() || hasFocus() ? 2 : 0;
        painter.drawPixmap((width() - 32) / 2, 0, m_strip, 0, (m_first + state) * 32, 32, 32);
        auto bold = font();
        bold.setBold(true);
        painter.setFont(bold);
        painter.setPen(Qt::white);
        painter.drawText(QRect(0, 37, width(), 16), Qt::AlignCenter | Qt::TextShowMnemonic, text());
    }

private:
    QPixmap const m_strip;
    int const m_first;
};

}

bool TurnOffWindow::IsAvailable()
{
    return ThemeWatcher::Instance().Current().GetSkin() && XdgPaths::Edition() == "XP" && !ImportedBitmap("ShutDownBackground").isNull() && !ImportedBitmap("ShutDownButtons").isNull() && !ImportedBitmap("LogOffButtons").isNull();
}

TurnOffWindow::TurnOffWindow(ShellClient& shell, Question question)
    : CoverWindow(question == Question::LogOff ? tr("Log Off Windows") : tr("Turn off computer"), ImportedBitmap("ShutDownBackground").size(), false)
    , m_background(ImportedBitmap("ShutDownBackground"))
    , m_flag(ImportedBitmap("ShutDownFlag"))
{
    // It has no frame.
    setFixedSize(m_background.size());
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
                QDBusConnection::sessionBus().asyncCall(QDBusMessage::createMethodCall(QStringLiteral("org.vitre32.LockScreen"), QStringLiteral("/Lock"), QStringLiteral("org.vitre32.LockScreen"), QStringLiteral("SwitchUser")));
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
        if (!Power::CommandFor(Power::Action::StandBy).isEmpty())
            add(3, tr("&Stand By"), act(Power::Action::StandBy));
        usual = add(0, tr("T&urn Off"), act(Power::Action::ShutDown));
        add(6, tr("&Restart"), act(Power::Action::Restart));
    }
    int const space = width() / int(buttons.size() + 1);
    int const pitch = std::min(space, 85);
    int const left = (width() - pitch * int(buttons.size() - 1)) / 2;
    for (int i = 0; i < buttons.size(); ++i)
        buttons[i]->setGeometry(left + i * pitch - 40, 76, 80, 54);
    auto* cancel = new QPushButton(tr("Cancel"), Content());
    cancel->setGeometry(width() - 70, height() - 31, 60, 21);
    connect(cancel, &QPushButton::clicked, this, &TurnOffWindow::Leave);
    usual->setFocus();
}

void TurnOffWindow::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.drawPixmap(0, 0, m_background);
    painter.drawPixmap(width() - m_flag.width() - 1, 1, m_flag);
    painter.setFont(SoftFont(QStringLiteral("Franklin Gothic Medium"), 19));
    painter.setPen(Qt::white);
    painter.drawText(QRect(11, 0, width() - 70, 42), Qt::AlignVCenter | Qt::AlignLeft, windowTitle());
    painter.setPen(Qt::black);
    painter.drawRect(rect().adjusted(0, 0, -1, -1));
}

}
