// SPDX-License-Identifier: BSD-2-Clause
#include "WelcomeWindow.h"
#include "LoginWindow.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreQtTheme/SoftText.h>
#include <LibVitreShell/Account.h>
#include <LibVitreShell/Welcome.h>

#include <QCloseEvent>
#include <QComboBox>
#include <QInputDialog>
#include <QLineEdit>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QTimer>
#include <QToolButton>

namespace Vitre {

static constexpr int s_pitch = 80; // from one person to the next

namespace {

// White words that are underlined below the pointer, maybe with a picture
class Link final : public QPushButton {
public:
    Link(QString const& text, QPixmap picture, bool isLarge, QWidget* parent)
        : QPushButton(text, parent)
        , m_picture(std::move(picture))
        , m_font(isLarge ? SoftFont(QStringLiteral("Tahoma"), 19) : font())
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

WelcomeWindow::WelcomeWindow(GreetdClient& client, QList<Session> sessions, QStringList const& users, QString state)
    : m_client(client)
    , m_sessions(std::move(sessions))
    , m_state(std::move(state))
    , m_password(new QLineEdit(this))
    , m_go(new QToolButton(this))
    , m_session(new QComboBox(this))
    , m_turnOff(new Link(tr("Turn off computer"), Welcome::Picture("WelcomeOff"), true, this))
    , m_classic(new Link(tr("Use the classic logon window"), {}, false, this))
{
    setWindowTitle(tr("Welcome"));
    setMouseTracking(true);
    for (auto const& user : users)
        m_users << User { user, UserName(user), UserPicture(user) };
    m_password->setEchoMode(QLineEdit::Password);
    m_password->setContextMenuPolicy(Qt::NoContextMenu);
    m_password->setAccessibleName(tr("Password"));
    m_password->setFrame(false);
    m_password->installEventFilter(this);
    m_go->setAccessibleName(tr("Log on"));
    m_go->setIcon(Welcome::Picture("WelcomeGo"));
    m_go->setIconSize(Welcome::Go.size());
    m_go->setStyleSheet(QStringLiteral("QToolButton { border: none; background: transparent; padding: 0; }"));
    m_session->setAccessibleName(tr("Log on to"));
    m_session->setFocusPolicy(Qt::TabFocus);
    for (auto const& session : m_sessions)
        m_session->addItem(session.name);
    m_session->setVisible(m_sessions.size() > 1);

    // Who was here last
    auto const last = ConfigFile::Load(m_state.toStdString()).value_or(ConfigFile {});
    for (int i = 0; i < m_sessions.size(); ++i) {
        if (m_sessions[i].id == QString::fromStdString(last.Get("Last", "Session").value_or("")))
            m_session->setCurrentIndex(i);
    }
    int before = m_users.size() == 1 ? 0 : -1;
    for (int i = 0; i < m_users.size(); ++i) {
        if (m_users[i].id == QString::fromStdString(last.Get("Last", "User").value_or("")))
            before = i;
    }
    Select(before);

    connect(m_password, &QLineEdit::returnPressed, this, &WelcomeWindow::Submit);
    connect(m_password, &QLineEdit::textEdited, this, [this] { Say(tr("Type your password")); });
    connect(m_go, &QToolButton::clicked, this, &WelcomeWindow::Submit);
    connect(m_turnOff, &QPushButton::clicked, this, [this] { LoginWindow::ShutDown(this); });
    connect(m_classic, &QPushButton::clicked, this, &WelcomeWindow::ClassicWanted);
    connect(&client, &GreetdClient::Told, this, &WelcomeWindow::Say);
    connect(&client, &GreetdClient::Asked, this, [this](QString const& question, bool isSecret) {
        bool ok = false;
        auto const answer = QInputDialog::getText(this, windowTitle(), question, isSecret ? QLineEdit::Password : QLineEdit::Normal, {}, &ok);
        if (ok) {
            m_client.Answer(answer);
        } else {
            m_client.Cancel();
            SetBusy(false);
        }
    }, Qt::QueuedConnection);
    connect(&client, &GreetdClient::Refused, this, [this] {
        SetBusy(false);
        m_password->clear();
        m_password->setFocus();
        Say(tr("The password is wrong. Please try again."));
    }, Qt::QueuedConnection);
    connect(&client, &GreetdClient::Failed, this, [this](QString const& why) {
        SetBusy(false);
        m_password->clear();
        m_password->setFocus();
        Say(tr("Type your password"));
        QMessageBox::critical(this, tr("Logon Message"), tr("You could not be logged on: %1").arg(why));
    }, Qt::QueuedConnection);
    connect(&client, &GreetdClient::Started, this, [this] {
        ConfigFile state;
        state.Set("Last", "User", m_users.value(m_selected).id.toStdString());
        state.Set("Last", "Session", m_sessions.value(m_session->currentIndex()).id.toStdString());
        state.Save(m_state.toStdString());
        // Long enough to be read. The session starts once this one has ended.
        m_isDone = true;
        for (auto* child : findChildren<QWidget*>(Qt::FindDirectChildrenOnly))
            child->hide();
        update();
        QTimer::singleShot(700, this, &WelcomeWindow::LoggedOn);
    });
}

void WelcomeWindow::Say(QString const& message)
{
    m_message = message;
    update();
}

void WelcomeWindow::Select(int index)
{
    if (!m_password->isEnabled()) // it is being checked
        return;
    m_selected = index;
    m_password->clear();
    m_message = tr("Type your password");
    if (index >= 0) {
        if (index < m_first)
            m_first = index;
        else if (index >= m_first + Visible())
            m_first = index - Visible() + 1;
    }
    Arrange();
    if (index >= 0)
        m_password->setFocus();
    else
        setFocus();
}

void WelcomeWindow::Submit()
{
    if (m_selected < 0 || m_client.IsBusy())
        return;
    if (m_sessions.isEmpty()) {
        QMessageBox::critical(this, tr("Logon Message"), tr("There is no desktop to log on to. Its file belongs into wayland-sessions."));
        return;
    }
    auto const& session = m_sessions[std::max(0, m_session->currentIndex())];
    SetBusy(true);
    Say(tr("Checking..."));
    // Never null, which would mean that it was already used.
    m_client.LogIn(m_users[m_selected].id, m_password->text().isNull() ? QStringLiteral("") : m_password->text(), session.command, session.Environment());
}

void WelcomeWindow::SetBusy(bool busy)
{
    // PAM waits a moment after a wrong password.
    for (QWidget* widget : { static_cast<QWidget*>(m_password), static_cast<QWidget*>(m_go), static_cast<QWidget*>(m_session), static_cast<QWidget*>(m_turnOff), static_cast<QWidget*>(m_classic) })
        widget->setEnabled(!busy);
}

int WelcomeWindow::Visible() const { return std::max(1, (height() - 78 - Welcome::Foot - 20) / s_pitch); }

QRect WelcomeWindow::Tile(int index) const
{
    int const shown = std::min(int(m_users.size()), Visible());
    auto const middle = Welcome::Middle(size());
    return { QPoint(middle.x() + 30, middle.y() - shown * s_pitch / 2 + 4 + (index - m_first) * s_pitch), Welcome::TileSize };
}

int WelcomeWindow::At(QPoint point) const
{
    if (m_isDone)
        return -1;
    for (int i = m_first; i < std::min(int(m_users.size()), m_first + Visible()); ++i) {
        if (Tile(i).contains(point))
            return i;
    }
    return -1;
}

void WelcomeWindow::Arrange()
{
    if (m_isDone)
        return;
    m_first = std::clamp(m_first, 0, std::max(0, int(m_users.size()) - Visible()));
    bool const isShown = m_selected >= m_first && m_selected < m_first + Visible();
    m_password->setVisible(isShown);
    m_go->setVisible(isShown);
    if (isShown) {
        auto const corner = Tile(m_selected).topLeft();
        m_password->setGeometry(Welcome::Field.translated(corner));
        m_go->setGeometry(Welcome::Go.translated(corner));
    }
    int const foot = height() - Welcome::Foot;
    m_turnOff->move(24, foot + 21);
    m_classic->move(width() - m_classic->width() - 24, foot + 24);
    m_session->setGeometry(width() - 24 - 180, foot + 50, 180, 21);
    update();
}

void WelcomeWindow::resizeEvent(QResizeEvent*) { Arrange(); }

void WelcomeWindow::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    if (m_isDone) {
        Welcome::PaintGreeting(painter, size());
        return;
    }
    Welcome::PaintBackground(painter, size(), tr("To begin, click your user name"));
    for (int i = m_first; i < std::min(int(m_users.size()), m_first + Visible()); ++i)
        Welcome::PaintTile(painter, Tile(i).topLeft(), { m_users[i].name, m_users[i].picture, m_message, i == m_selected, i == m_hovered });
    if (m_session->isVisible()) {
        painter.setPen(Qt::white);
        painter.setFont(font());
        painter.drawText(QRect(0, m_session->y(), m_session->x() - 6, m_session->height()), Qt::AlignVCenter | Qt::AlignRight, tr("Log on to:"));
    }
}

void WelcomeWindow::mouseMoveEvent(QMouseEvent* event)
{
    int const over = At(event->position().toPoint());
    if (over != m_hovered) {
        m_hovered = over;
        setCursor(over >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
        update();
    }
}

void WelcomeWindow::leaveEvent(QEvent*)
{
    m_hovered = -1;
    update();
}

void WelcomeWindow::mousePressEvent(QMouseEvent* event)
{
    int const index = At(event->position().toPoint());
    if (index != m_selected)
        Select(index);
    else if (index >= 0)
        m_password->setFocus();
}

void WelcomeWindow::wheelEvent(QWheelEvent* event)
{
    m_first -= event->angleDelta().y() > 0 ? 1 : event->angleDelta().y() < 0 ? -1 : 0;
    Arrange();
}

// The arrows choose somebody else, also from the field for the password.
bool WelcomeWindow::eventFilter(QObject* object, QEvent* event)
{
    if (event->type() == QEvent::KeyPress) {
        auto const key = static_cast<QKeyEvent*>(event)->key();
        if (key == Qt::Key_Up || key == Qt::Key_Down || key == Qt::Key_Escape) {
            keyPressEvent(static_cast<QKeyEvent*>(event));
            return true;
        }
    }
    return QWidget::eventFilter(object, event);
}

void WelcomeWindow::keyPressEvent(QKeyEvent* event)
{
    int const count = int(m_users.size());
    if (m_isDone)
        return;
    if (event->key() == Qt::Key_Escape) {
        m_client.Cancel();
        SetBusy(false);
        Select(-1);
    } else if (count > 0 && (event->key() == Qt::Key_Up || event->key() == Qt::Key_Down)) {
        Select(m_selected < 0 ? 0 : std::clamp(m_selected + (event->key() == Qt::Key_Down ? 1 : -1), 0, count - 1));
    } else {
        QWidget::keyPressEvent(event);
    }
}

void WelcomeWindow::closeEvent(QCloseEvent* event) { event->ignore(); }

}
