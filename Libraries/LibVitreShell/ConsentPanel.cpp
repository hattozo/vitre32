// SPDX-License-Identifier: BSD-2-Clause
#include "ConsentPanel.h"

#include "Account.h"
#include "Banner.h"

#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/QtTheme.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreTheme/Skin.h>
#include <LibVitreTheme/Theme.h>

#include <QKeyEvent>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>

#include <algorithm>

namespace Vitre {

static constexpr int LeastWidth = 423;
static constexpr int Band = 40;
static constexpr int Side = 16;
static constexpr int HeadingLeft = 45;
static constexpr int TextLeft = 94;
static constexpr int TileHeight = 68;
static constexpr int TilePitch = 72;
static constexpr int FieldLeft = 102; // of the text and the field in a tile
static constexpr int FieldWidth = 195;
static constexpr int FieldHeight = 23;

static bool DrawPart(QPainter& painter, QRect const& rect, char const* part)
{
    auto const* skin = ThemeWatcher::Instance().Current().GetSkin();
    QtCanvas canvas(painter);
    return skin && skin->Draw(canvas, FromQRect(rect), part);
}

// The round arrow with "Details" beside it
class Expando final : public QAbstractButton {
public:
    explicit Expando(QWidget* parent)
        : QAbstractButton(parent)
    {
        setText(PasswordDialog::tr("&Details"));
        setCheckable(true);
        setAttribute(Qt::WA_Hover);
        resize(30 + fontMetrics().horizontalAdvance(text()), 21);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        static constexpr char const* s_parts[] { "taskdialog.expandobutton(normal)", "taskdialog.expandobutton(hover)", "taskdialog.expandobutton(pressed)", "taskdialog.expandobutton(expandednormal)", "taskdialog.expandobutton(expandedhover)", "taskdialog.expandobutton(expandedpressed)" };
        QPainter painter(this);
        DrawPart(painter, { 0, 0, 19, 21 }, s_parts[(isChecked() ? 3 : 0) + (isDown() ? 2 : underMouse() ? 1 : 0)]);
        QRect const words(25, 0, width() - 25, 21);
        painter.drawText(words, Qt::AlignVCenter | Qt::AlignLeft | Qt::TextShowMnemonic, text());
        if (hasFocus() && window()->testAttribute(Qt::WA_KeyboardFocusChange)) {
            painter.setPen(QPen(Qt::black, 1, Qt::DotLine));
            painter.drawRect(words.adjusted(-2, 2, -2, -3));
        }
    }
};

ConsentPanel::ConsentPanel(PasswordDialog::Request const& request, QLineEdit& password, QPushButton& ok, QPushButton& cancel)
    : m_request(request)
    , m_password(password)
    , m_ok(ok)
    , m_cancel(cancel)
{
    for (auto* child : std::initializer_list<QWidget*> { &password, &ok, &cancel })
        child->setParent(this);
    for (auto* button : { &ok, &cancel }) {
        button->setFixedSize(75, 23);
        button->setAutoDefault(false);
    }
    if (request.needsPassword) {
        for (auto const& login : request.administrators.isEmpty() ? QStringList { QString() } : request.administrators)
            m_users.append({ login, UserName(login), UserPicture(login), {} });
        ok.setDefault(true);
        password.setFrame(false);
        auto colors = password.palette();
        colors.setColor(QPalette::Base, Qt::transparent);
        colors.setColor(QPalette::PlaceholderText, QColor(109, 109, 109));
        password.setPalette(colors);
        password.installEventFilter(this);
    } else {
        ok.setText(tr("&Continue"));
        // Who does not read shall not say yes.
        cancel.setDefault(true);
        cancel.setFocus();
    }
    if (!request.details.isEmpty()) {
        m_details = new Expando(this);
        connect(m_details, &QAbstractButton::toggled, this, &ConsentPanel::Arrange);
    }
    Arrange();
}

QString ConsentPanel::Administrator() const { return m_users.isEmpty() ? QString() : m_users[m_chosen].login; }

void ConsentPanel::ShowMessage(QString const& text, bool isError)
{
    m_message = text;
    m_isError = isError;
    Arrange();
}

static QString ActionText(PasswordDialog::Trust trust)
{
    switch (trust) {
    case PasswordDialog::Trust::System:
        break;
    case PasswordDialog::Trust::Program:
        return ConsentPanel::tr("If you started this program, continue.");
    case PasswordDialog::Trust::Unidentified:
        return ConsentPanel::tr("Don't run the program unless you know where it's from or you've used it before.");
    }
    return ConsentPanel::tr("If you started this action, continue.");
}

static QString Heading(PasswordDialog::Trust trust)
{
    switch (trust) {
    case PasswordDialog::Trust::System:
        break;
    case PasswordDialog::Trust::Program:
        return ConsentPanel::tr("A program needs your permission to continue");
    case PasswordDialog::Trust::Unidentified:
        return ConsentPanel::tr("An unidentified program wants access to your computer");
    }
    return ConsentPanel::tr("Windows needs your permission to continue");
}

static QFont Large(QFont font)
{
    font.setPixelSize(16);
    return font;
}

// Lines are a pixel lower than they are measured here, and would be cut off there.
static constexpr int s_wrap = int(Qt::TextDontClip) | int(Qt::AlignLeft) | int(Qt::AlignTop) | int(Qt::TextWordWrap);
// Paths have no spaces.
static constexpr int s_wrapAnywhere = int(Qt::TextDontClip) | int(Qt::AlignLeft) | int(Qt::AlignTop) | int(Qt::TextWrapAnywhere);

// With the pixel above and below that all texts have there, but one less, as lines are
// lower with GDI
int ConsentPanel::HeightOf(QString const& text, int width, int flags) const { return fontMetrics().boundingRect(QRect(0, 0, width, 10000), flags, text).height() + 1; }

void ConsentPanel::Arrange()
{
    // As wide as the heading needs
    int const full = std::max(LeastWidth, HeadingLeft + QFontMetrics(Large(font())).horizontalAdvance(Heading(m_request.trust)) + 10);
    int y = Band + 9;
    auto const place = [&](int left, int width, QString const& text, int flags = s_wrap) {
        QRect const rect(left, y + 1, width, HeightOf(text, width, flags) - 2);
        y += rect.height() + 2;
        return rect;
    };
    int const all = full - 2 * Side;
    int const beside = full - Side - TextLeft;
    m_action = place(Side, all, ActionText(m_request.trust));
    y += 4 + 5;
    m_icon = { 34, y };
    int const info = y;
    m_title = place(TextLeft, beside, m_request.title);
    m_purpose = place(TextLeft, beside, m_request.purpose);
    m_expanded = {};
    if (m_details && m_details->isChecked())
        m_expanded = place(TextLeft, beside, m_request.details, s_wrapAnywhere);
    y = std::max(y, info + 34) + 5;
    m_line = 0;
    if (!m_users.isEmpty()) {
        m_ask = place(Side, all, m_password.echoMode() == QLineEdit::Password ? tr("To continue, type an administrator password, and then click OK.") : m_password.placeholderText());
        m_line = y + 9;
        y = m_line + 2 + 9 + 2 + 5;
        for (int i = 0; i < m_users.size(); ++i)
            m_users[i].tile = { Side + 5, y + i * TilePitch, all - 10, TileHeight };
        auto const& chosen = m_users[m_chosen].tile;
        m_password.setGeometry(QRect(FieldLeft, chosen.y() + 36, FieldWidth, FieldHeight).adjusted(5, 4, -4, -3));
        y = m_users.back().tile.bottom() + 1 + 5 + 2 + 2;
    }
    m_note = {};
    if (!m_message.isEmpty()) {
        y += 2;
        m_note = place(Side + 31 + 5 + 21, all - 31 - 26 - 21, m_message);
        y += 2;
    }
    m_gray = y + 9;
    y = m_gray + 1 + 9;
    m_cancel.move(full - 10 - m_cancel.width(), y);
    m_ok.move(m_cancel.x() - 6 - m_ok.width(), y);
    if (m_details)
        m_details->move(10, y + 1);
    m_foot = y + 23 + 9;
    setFixedSize(full, m_foot + 2 + 9 + HeightOf(tr("User Account Control helps stop unauthorized changes to your computer."), full - 20, s_wrap) + 6);
    update();
}

void ConsentPanel::Choose(int index)
{
    if (index < 0 || index >= m_users.size() || index == m_chosen || !m_password.isEnabled())
        return;
    m_chosen = index;
    Arrange();
    m_password.setFocus();
    Q_EMIT Chosen();
}

void ConsentPanel::mousePressEvent(QMouseEvent* event)
{
    for (int i = 0; i < m_users.size(); ++i) {
        if (m_users[i].tile.contains(event->position().toPoint()))
            Choose(i);
    }
}

bool ConsentPanel::eventFilter(QObject* object, QEvent* event)
{
    if (event->type() == QEvent::KeyPress) {
        int const key = static_cast<QKeyEvent*>(event)->key();
        if (key == Qt::Key_Up || key == Qt::Key_Down) {
            Choose(m_chosen + (key == Qt::Key_Down ? 1 : -1));
            return true;
        }
    }
    if (event->type() == QEvent::FocusIn || event->type() == QEvent::FocusOut || event->type() == QEvent::EnabledChange || event->type() == QEvent::Enter || event->type() == QEvent::Leave)
        update();
    return QWidget::eventFilter(object, event);
}

void ConsentPanel::paintEvent(QPaintEvent*)
{
    using Trust = PasswordDialog::Trust;
    auto const trust = m_request.trust;
    QPainter painter(this);
    painter.fillRect(rect(), QColor(240, 240, 240));
    painter.fillRect(0, Band, width(), m_gray - Band, Qt::white);

    QLinearGradient band(0, 0, width(), 0);
    band.setColorAt(0, trust == Trust::System ? QColor(4, 80, 130) : trust == Trust::Program ? QColor(133, 143, 157) : QColor(242, 177, 0));
    band.setColorAt(1, trust == Trust::System ? QColor(29, 121, 134) : trust == Trust::Program ? QColor(166, 172, 179) : QColor(255, 206, 73));
    painter.fillRect(0, 0, width(), Band, band);
    QIcon::fromTheme(trust == Trust::System ? QStringLiteral("security-shield") : QStringLiteral("security-medium"), QIcon::fromTheme(QStringLiteral("dialog-password"))).paint(&painter, 10, 4, 32, 32);
    auto const large = Large(font());
    painter.setFont(large);
    painter.setPen(trust == Trust::Unidentified ? Qt::black : Qt::white);
    painter.drawText(QRect(HeadingLeft, 0, width() - HeadingLeft, Band), Qt::AlignVCenter | Qt::AlignLeft,
        Heading(trust));

    painter.setFont(font());
    painter.setPen(Qt::black);
    painter.drawText(m_action, s_wrap, ActionText(trust));
    (m_request.icon.isNull() ? QIcon::fromTheme(QStringLiteral("application-x-executable")) : m_request.icon).paint(&painter, QRect(m_icon, QSize(32, 32)));
    painter.drawText(m_title, s_wrap, m_request.title);
    painter.drawText(m_purpose, s_wrap, m_request.purpose);
    if (!m_expanded.isNull())
        painter.drawText(m_expanded, s_wrapAnywhere, m_request.details);

    if (!m_users.isEmpty()) {
        painter.drawText(m_ask, s_wrap, m_password.echoMode() == QLineEdit::Password ? tr("To continue, type an administrator password, and then click OK.") : m_password.placeholderText());
        DrawPart(painter, { Side, m_line, width() - 2 * Side, 2 }, "taskdialog.footnoteseparator");
        // Its picture is in the middle.
        auto const frame = ImportedBitmap("LogonFrame11141");
        for (int i = 0; i < m_users.size(); ++i) {
            auto const& [login, name, picture, tile] = m_users[i];
            bool const isChosen = i == m_chosen;
            if (isChosen)
                DrawPart(painter, tile, "explorer::listview.listitem(selected)");
            QPoint const at = tile.topLeft() + QPoint(12, 10);
            painter.drawPixmap(at, picture);
            painter.drawPixmap(at - QPoint((frame.width() - 48) / 2, (frame.height() - 48) / 2), frame);
            painter.setFont(large);
            painter.drawText(QRect(FieldLeft, tile.y() + (isChosen ? 8 : 0), tile.right() - FieldLeft, isChosen ? 22 : tile.height()), Qt::AlignVCenter | Qt::AlignLeft, name);
            if (!isChosen)
                continue;
            auto const field = ImportedBitmap(!m_password.isEnabled() ? "LogonField11111" : m_password.hasFocus() ? "LogonField11112" : m_password.underMouse() ? "LogonField11113" : "LogonField11114");
            DrawStretched(painter, QRect(FieldLeft, tile.y() + 36, FieldWidth, FieldHeight), field, { 4, 4, 4, 4 });
        }
        painter.setFont(font());
    }
    if (!m_note.isNull()) {
        QIcon::fromTheme(m_isError ? QStringLiteral("dialog-error") : QStringLiteral("dialog-information")).paint(&painter, m_note.x() - 21, m_note.y(), 16, 16);
        painter.drawText(m_note, s_wrap, m_message);
    }

    painter.fillRect(0, m_gray, width(), 1, QColor(223, 223, 223));
    DrawPart(painter, { 0, m_foot, width(), 2 }, "taskdialog.footnoteseparator");
    painter.drawText(QRect(10, m_foot + 12, width() - 20, height() - m_foot - 12), s_wrap, tr("User Account Control helps stop unauthorized changes to your computer."));
}

}
