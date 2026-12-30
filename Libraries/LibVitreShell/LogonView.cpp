// SPDX-License-Identifier: BSD-2-Clause
#include "LogonView.h"

#include <LibVitreCore/Policy.h>

#include "Banner.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/WelcomePicture.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/LanguageTexts.h>

#include <QGuiApplication>
#include <QIcon>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMenu>
#include <QPainter>
#include <QScreen>
#include <QStyle>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace Vitre {

// From authui.dll, whose layout is written there in plain text
static constexpr int Foot = 96;
static constexpr int Edge = 34;
static constexpr int FieldWidth = 225;
static constexpr int FieldHeight = 25;
static constexpr int FieldPitch = 31;
static constexpr int ButtonHeight = 28;
static constexpr int TilePitch = 180;
// From the middle of the area above the foot
static constexpr int ButtonY = 224;
static constexpr int PictureY = -108;
static constexpr int NameY = 86;
static constexpr int StateY = 114;
static constexpr int PasswordY = 138;
static constexpr int ChangePictureY = -165;
static constexpr int ChangeY = 29;
static constexpr int TileY = 78;
static constexpr int LinkY = -4;
static constexpr int MessageY = 152;
static constexpr int s_ringFrames = 18;

static QFont LogonFont(int points)
{
    QFont font(FamilyForLanguage("Segoe UI"));
    font.setPixelSize(points == 9 ? 12 : points == 11 ? 15 : points == 12 ? 16 : 24);
    return font;
}

// Since Windows 7, a soft shadow lies below all letters there. It was compared with a
// picture of the original.
static void DrawLetters(QPainter& painter, QRect const& area, int flags, QString const& text)
{
    if (XdgPaths::IsSince("7") && !text.isEmpty()) {
        auto const place = painter.fontMetrics().boundingRect(area, flags, text).adjusted(-5, -5, 7, 7);
        double const scale = painter.device()->devicePixelRatio();
        QImage shadow(place.size() * scale, QImage::Format_Alpha8);
        shadow.setDevicePixelRatio(scale);
        shadow.fill(0);
        {
            QPainter below(&shadow);
            below.setFont(painter.font());
            below.setPen(Qt::black);
            below.translate(-place.topLeft());
            below.drawText(area, flags, text);
        }
        // Two passes over three pixels in each direction are nearly a Gauss.
        auto const blur = [&shadow](int width, int height, auto const& pixel) {
            for (int line = 0; line < height; ++line) {
                int before = 0;
                for (int i = 0; i < width; ++i) {
                    int const now = pixel(i, line);
                    pixel(i, line) = uchar((before + 2 * now + (i + 1 < width ? pixel(i + 1, line) : 0)) / 4);
                    before = now;
                }
            }
        };
        auto* bits = shadow.bits();
        auto const stride = shadow.bytesPerLine();
        for (int pass = 0; pass < 2; ++pass) {
            blur(shadow.width(), shadow.height(), [=](int i, int line) -> uchar& { return bits[line * stride + i]; });
            blur(shadow.height(), shadow.width(), [=](int i, int line) -> uchar& { return bits[i * stride + line]; });
        }
        auto colored = QImage(shadow.size(), QImage::Format_ARGB32_Premultiplied);
        colored.setDevicePixelRatio(scale);
        for (int y = 0; y < shadow.height(); ++y) {
            auto const* from = shadow.constScanLine(y);
            auto* to = reinterpret_cast<QRgb*>(colored.scanLine(y));
            for (int x = 0; x < shadow.width(); ++x)
                to[x] = qRgba(0, 0, 0, std::min(255, from[x] * 9 / 10));
        }
        painter.drawImage(place.topLeft() + QPoint(1, 1), colored);
    }
    painter.drawText(area, flags, text);
}

static QPixmap Bitmap(QString const& name) { return ImportedBitmap(name.toLatin1().constData()); }

// The corners keep their size.
class LogonButton final : public QAbstractButton {
public:
    enum class Kind { Generic, Icon, Power, PowerMore, Go, Link };
    LogonButton(Kind kind, QString const& text, QWidget* parent)
        : QAbstractButton(parent)
        , m_kind(kind)
    {
        setText(text);
        setAttribute(Qt::WA_Hover);
        setFocusPolicy(Qt::StrongFocus);
        setAccessibleName(QString(text).remove(QLatin1Char('&')));
        if (kind == Kind::Icon || kind == Kind::Power || kind == Kind::PowerMore || kind == Kind::Go)
            setToolTip(accessibleName());
        setFont(LogonFont(11));
        resize(sizeHint());
    }

    // Its picture lets most of what is below shine through. Twice above each other, it is
    // as dark as on black in the original.
    void SetDense() { m_layers = 2; }

    QSize sizeHint() const override
    {
        switch (m_kind) {
        case Kind::Icon:
        case Kind::Power:
            return { 38, ButtonHeight };
        case Kind::PowerMore:
            return { 20, ButtonHeight };
        case Kind::Go:
            return { 30, 30 };
        case Kind::Link:
            return { std::max(190, 41 + fontMetrics().size(Qt::TextShowMnemonic, text()).width()), 31 };
        default:
            return { std::max(93, 31 + fontMetrics().size(Qt::TextShowMnemonic, text()).width()), ButtonHeight };
        }
    }

protected:
    void keyPressEvent(QKeyEvent* event) override
    {
        if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter)
            click();
        else
            QAbstractButton::keyPressEvent(event);
    }

    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        // In the order normal, focus, hovered, both, pressed
        int const state = isDown() ? 4 : underMouse() && hasFocus() ? 3 : underMouse() ? 2 : hasFocus() ? 1 : 0;
        auto const named = [&](char const* name, std::array<int, 5> const& numbers) { return Bitmap(QLatin1String(name) + QString::number(numbers[std::size_t(state)])); };
        if (!isEnabled())
            painter.setOpacity(0.5);
        switch (m_kind) {
        case Kind::Generic:
        case Kind::Icon:
            for (int i = 0; i < m_layers; ++i)
                DrawStretched(painter, rect(), named("LogonButton", { 11123, 11119, 11120, 11121, 11122 }), { 4, 3, 4, 3 });
            break;
        case Kind::Power:
            DrawStretched(painter, rect(), named("LogonPower", { 11129, 11126, 11127, 11124, 11128 }), { 4, 1, 4, 1 });
            break;
        case Kind::PowerMore:
            DrawStretched(painter, rect(), named("LogonPowerMore", { 11136, 11133, 11134, 11131, 11135 }), { 4, 3, 4, 3 });
            break;
        case Kind::Go:
            painter.drawPixmap(rect(), named("LogonGo", { 11153, 11151, 11151, 11151, 11152 }));
            return;
        case Kind::Link: {
            if (state > 0)
                DrawStretched(painter, rect(), named("LogonLink", { 11147, 11147, 11148, 11148, 11149 }), { 5, 5, 5, 4 });
            auto const arrow = named("LogonLink", { 11146, 11143, 11144, 11144, 11145 });
            painter.drawPixmap(6, (height() - arrow.height()) / 2, arrow);
            painter.setPen(Qt::white);
            painter.setFont(font());
            DrawLetters(painter, rect().adjusted(28, 0, 0, -1), int(Qt::AlignLeft) | int(Qt::AlignVCenter) | int(Qt::TextHideMnemonic), text());
            return;
        }
        }
        auto const glyph = m_kind == Kind::Power ? Bitmap(QStringLiteral("LogonShutDown")) : m_kind == Kind::PowerMore ? Bitmap(QStringLiteral("LogonMoreGlyph")) : m_kind == Kind::Icon ? Bitmap(QStringLiteral("LogonAccessibility")) : QPixmap();
        if (!glyph.isNull()) {
            painter.drawPixmap((width() - glyph.width()) / 2, (height() - glyph.height()) / 2, glyph);
        } else if (m_kind == Kind::Generic) {
            painter.setPen(Qt::white);
            painter.setFont(font());
            DrawLetters(painter, rect().adjusted(0, 0, 0, -2), int(Qt::AlignCenter) | int(Qt::TextHideMnemonic), text());
        }
    }

private:
    Kind const m_kind;
    int m_layers { 1 };
};

QAbstractButton* MakeLogonButton(QString const& text, QWidget* parent)
{
    auto* button = new LogonButton(LogonButton::Kind::Generic, text, parent);
    auto font = button->font();
    font.setPixelSize(13);
    button->setFont(font);
    button->SetDense();
    return button;
}

// A picture of a user with the name below
class LogonTile final : public QAbstractButton {
public:
    LogonTile(LogonView::User user, QWidget* parent)
        : QAbstractButton(parent)
        , m_user(std::move(user))
    {
        setFixedSize(TilePitch - 10, 123);
        setAttribute(Qt::WA_Hover);
        setFocusPolicy(Qt::StrongFocus);
        setText(m_user.name);
        setAccessibleName(m_user.name);
        setCursor(Qt::PointingHandCursor);
    }

protected:
    void keyPressEvent(QKeyEvent* event) override
    {
        if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter)
            click();
        else
            event->ignore(); // the arrows are up to the view
    }

    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        QRect const frame((width() - 80) / 2, 0, 80, 80);
        painter.drawPixmap(frame.adjusted(16, 16, -16, -16), m_user.picture);
        int const number = underMouse() && hasFocus() ? 11139 : underMouse() ? 11137 : hasFocus() ? 11138 : 11141;
        painter.drawPixmap(frame, Bitmap(QStringLiteral("LogonFrame%1").arg(number)));
        painter.setPen(Qt::white);
        painter.setFont(LogonFont(9));
        QFontMetrics const metrics(painter.font());
        DrawLetters(painter, QRect(0, 80, width(), 16), int(Qt::AlignHCenter) | int(Qt::AlignTop), metrics.elidedText(m_user.name, Qt::ElideRight, width()));
        DrawLetters(painter, QRect(0, 95, width(), 16), int(Qt::AlignHCenter) | int(Qt::AlignTop), metrics.elidedText(m_user.state, Qt::ElideRight, width()));
    }

private:
    LogonView::User const m_user;
};

bool LogonView::IsAvailable()
{
    // Whoever has pictures of an older import gets the classic window until it is
    // repeated.
    return XdgPaths::IsSince("Vista") && !Bitmap(QStringLiteral("LogonField11114")).isNull() && !Bitmap(QStringLiteral("LogonFrame11142")).isNull();
}

LogonView::LogonView(QWidget* parent)
    : QWidget(parent)
    , m_optionsButton(new LogonButton(LogonButton::Kind::Icon, tr("Options"), this))
    , m_power(new LogonButton(LogonButton::Kind::Power, tr("Shut down"), this))
    , m_powerMore(new LogonButton(LogonButton::Kind::PowerMore, tr("Shut down options"), this))
    , m_options(new QMenu(this))
{
    setAttribute(Qt::WA_OpaquePaintEvent);
    m_optionsButton->hide();
    m_power->hide();
    m_powerMore->hide();
    connect(m_optionsButton, &QAbstractButton::clicked, this, [this] {
        m_options->popup(m_optionsButton->mapToGlobal(QPoint(0, -m_options->sizeHint().height())));
    });
    connect(m_power, &QAbstractButton::clicked, this, [this] { Q_EMIT PowerChosen(Power::Action::ShutDown); });
    connect(m_powerMore, &QAbstractButton::clicked, this, &LogonView::ShowPowerMenu);
    // The ring turns once in a second and a half.
    m_ring.setInterval(50);
    connect(&m_ring, &QTimer::timeout, this, [this] { update(0, Middle() - 20, width(), 40); });
}

LogonView::~LogonView() = default;

QMenu& LogonView::Options() { return *m_options; }

void LogonView::SetPower(bool hasPower)
{
    m_hasPower = hasPower;
    Arrange();
}

void LogonView::ShowPowerMenu()
{
    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    auto const add = [&](QString const& text, Power::Action action) {
        if (!Power::CommandFor(action).isEmpty())
            menu->addAction(text, this, [this, action] { Q_EMIT PowerChosen(action); });
    };
    add(tr("&Restart"), Power::Action::Restart);
    menu->addSeparator();
    add(tr("&Sleep"), Power::Action::StandBy);
    if (Power::CanHibernate())
        add(tr("&Hibernate"), Power::Action::Hibernate);
    add(tr("Sh&ut Down"), Power::Action::ShutDown);
    auto const size = menu->sizeHint();
    menu->popup(m_powerMore->mapToGlobal(QPoint(m_powerMore->width() - size.width(), -size.height())));
}

void LogonView::Clear(Page page)
{
    m_page = page;
    m_ring.stop();
    m_text.clear();
    m_asksName = false;
    // One of them may be what was just clicked.
    auto const remove = [](QWidget* widget) {
        if (!widget)
            return;
        widget->hide();
        widget->disconnect();
        widget->deleteLater();
    };
    for (auto* field : m_fields)
        remove(field);
    for (auto* tile : m_tiles)
        remove(tile);
    for (auto* link : m_links)
        remove(link);
    remove(m_go);
    remove(m_below);
    m_fields.clear();
    m_tiles.clear();
    m_links.clear();
    m_go = m_below = nullptr;
}

LogonButton* LogonView::AddButton(QString const& text)
{
    m_below = new LogonButton(LogonButton::Kind::Generic, text, this);
    m_below->show();
    return m_below;
}

QLineEdit* LogonView::AddField(QString const& hint, bool isSecret)
{
    auto* field = new QLineEdit(this);
    field->setFrame(false);
    field->setFont(LogonFont(9));
    field->setTextMargins(1, 0, 0, 3);
    field->setPlaceholderText(hint);
    field->setAccessibleName(hint);
    field->setContextMenuPolicy(Qt::NoContextMenu);
    if (isSecret)
        field->setEchoMode(QLineEdit::Password);
    // Its picture is painted behind it.
    auto colors = field->palette();
    colors.setColor(QPalette::Base, Qt::transparent);
    colors.setColor(QPalette::Text, Qt::black);
    colors.setColor(QPalette::PlaceholderText, QColor(90, 90, 90));
    field->setPalette(colors);
    field->setAttribute(Qt::WA_Hover);
    field->installEventFilter(this);
    connect(field, &QLineEdit::returnPressed, this, [this, field] { Submit(field); });
    m_fields << field;
    field->show();
    return field;
}

void LogonView::ShowUsers(QList<User> const& users, int selected)
{
    Clear(Page::Users);
    for (int i = 0; i < users.size(); ++i) {
        auto* tile = new LogonTile(users[i], this);
        connect(tile, &QAbstractButton::clicked, this, [this, i] { Q_EMIT UserChosen(i); });
        m_tiles << tile;
        tile->show();
    }
    Arrange();
    if (!m_tiles.isEmpty())
        m_tiles[std::clamp(selected, 0, int(m_tiles.size()) - 1)]->setFocus();
}

void LogonView::ShowPassword(User const& user, QString const& back)
{
    Clear(Page::Password);
    m_user = user;
    m_asksName = user.name.isEmpty();
    if (m_asksName)
        AddField(tr("User name"), false);
    AddField(tr("Password"), true);
    m_go = new LogonButton(LogonButton::Kind::Go, tr("Log on"), this);
    connect(m_go, &QAbstractButton::clicked, this, [this] { Submit(nullptr); });
    m_go->show();
    if (!back.isEmpty())
        connect(AddButton(back), &QAbstractButton::clicked, this, [this] { Q_EMIT Canceled(true); });
    Arrange();
    m_fields.first()->setFocus();
}

void LogonView::ShowChange(User const& user)
{
    Clear(Page::Change);
    m_user = user;
    auto* name = AddField(tr("User name"), false);
    name->setText(user.name);
    name->setReadOnly(true); // only one's own
    name->setFocusPolicy(Qt::NoFocus);
    AddField(tr("Old password"), true);
    AddField(tr("New password"), true);
    AddField(tr("Confirm password"), true);
    m_go = new LogonButton(LogonButton::Kind::Go, tr("Change"), this);
    connect(m_go, &QAbstractButton::clicked, this, [this] { Submit(nullptr); });
    m_go->show();
    connect(AddButton(tr("Cancel")), &QAbstractButton::clicked, this, [this] { Q_EMIT Canceled(true); });
    Arrange();
    m_fields[1]->setFocus();
}

void LogonView::ShowSecurity(bool canSwitch)
{
    Clear(Page::Security);
    auto const add = [this](QString const& text, Choice choice) {
        auto* link = new LogonButton(LogonButton::Kind::Link, text, this);
        connect(link, &QAbstractButton::clicked, this, [this, choice] { Q_EMIT Chosen(choice); });
        m_links << link;
        link->show();
    };
    if (!Policy::IsEnabled("NoLock"))
        add(tr("Loc&k this computer"), Choice::Lock);
    if (canSwitch)
        add(tr("S&witch User"), Choice::SwitchUser);
    if (!Policy::IsEnabled("NoLogOff"))
        add(tr("&Log off"), Choice::LogOff);
    if (!Policy::IsEnabled("NoPasswordChange"))
        add(tr("&Change a password..."), Choice::ChangePassword);
    if (!Policy::IsEnabled("NoTaskManager"))
        add(tr("Start &Task Manager"), Choice::TaskManager);
    connect(AddButton(tr("Cancel")), &QAbstractButton::clicked, this, [this] { Q_EMIT Canceled(true); });
    Arrange();
    if (!m_links.isEmpty())
        m_links.first()->setFocus();
}

void LogonView::ShowMessage(QString const& text, bool isError)
{
    Clear(Page::Message);
    m_text = text;
    m_isError = isError;
    connect(AddButton(tr("OK")), &QAbstractButton::clicked, this, &LogonView::MessageClosed);
    Arrange();
    m_below->setFocus();
}

void LogonView::ShowStatus(QString const& text)
{
    Clear(Page::Status);
    m_text = text;
    m_ring.start();
    Arrange();
    setFocus();
}

QPoint LogonView::RingPlace() const { return { width() / 2 - (25 + QFontMetrics(LogonFont(18)).horizontalAdvance(m_text)) / 2, Middle() - 10 }; }

void LogonView::LeaveToSession(bool playsStart)
{
    WelcomePicture picture;
    picture.playsStart = playsStart;
    m_leavesRingOut = true;
    auto const shown = grab().toImage().convertToFormat(QImage::Format_ARGB32_Premultiplied);
    m_leavesRingOut = false;
    picture.output = screen() ? screen()->name().toStdString() : std::string();
    picture.width = shown.width();
    picture.height = shown.height();
    picture.pixels.resize(std::size_t(shown.width()) * std::size_t(shown.height()));
    for (int y = 0; y < shown.height(); ++y)
        std::memcpy(picture.pixels.data() + std::size_t(y) * std::size_t(shown.width()), shown.constScanLine(y), std::size_t(shown.width()) * 4);
    double const scale = shown.devicePixelRatio();
    int const size = int(std::lround(20 * scale));
    auto const ring = Bitmap(QStringLiteral("Ring20")).toImage().copy(0, 0, 20, 20 * s_ringFrames).scaled(size, size * s_ringFrames, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_ARGB32_Premultiplied);
    if (m_page == Page::Status && !ring.isNull()) {
        picture.ringX = int(std::lround(RingPlace().x() * scale));
        picture.ringY = int(std::lround(RingPlace().y() * scale));
        picture.ringSize = size;
        picture.ringCount = s_ringFrames;
        picture.ring.resize(std::size_t(size) * std::size_t(size) * s_ringFrames);
        for (int y = 0; y < size * s_ringFrames; ++y)
            std::memcpy(picture.ring.data() + std::size_t(y) * std::size_t(size), ring.constScanLine(y), std::size_t(size) * 4);
    }
    picture.Save(WelcomePicture::File());
}

QString LogonView::TypedName() const { return m_asksName && !m_fields.isEmpty() ? m_fields.first()->text().trimmed() : QString(); }
QString LogonView::Password() const { return m_page == Page::Password ? m_fields.last()->text() : QString(); }

void LogonView::Submit(QLineEdit const* from)
{
    if (m_page == Page::Password) {
        // The name comes first.
        if (m_asksName && (TypedName().isEmpty() || (m_fields.first() == from && Password().isEmpty())))
            m_fields[TypedName().isEmpty() ? 0 : 1]->setFocus();
        else
            Q_EMIT PasswordEntered();
    } else if (m_page == Page::Change) {
        for (int i = 1; i < 3; ++i) {
            if (m_fields[i] == from) {
                m_fields[i + 1]->setFocus();
                return;
            }
        }
        Q_EMIT PasswordsEntered(m_fields[1]->text(), m_fields[2]->text(), m_fields[3]->text());
    }
}

void LogonView::Arrange()
{
    int const x = width() / 2;
    int const y = Middle();
    int const foot = height() - Foot / 2 - ButtonHeight / 2;
    bool const isBusy = m_page == Page::Status || m_page == Page::Message;
    m_optionsButton->move(Edge, foot);
    m_optionsButton->setVisible(!isBusy && !m_options->isEmpty());
    m_powerMore->move(width() - Edge - 20, foot);
    m_power->move(width() - Edge - 58, foot);
    for (auto* button : { m_power, m_powerMore })
        button->setVisible(!isBusy && m_hasPower);

    if (m_below)
        m_below->move(x - m_below->width() / 2, y + ButtonY);
    for (int i = 0; i < m_links.size(); ++i)
        m_links[i]->move(x - 95, y + LinkY + i * 37);
    // Several rows if there are many
    if (!m_tiles.isEmpty()) {
        int const columns = std::clamp((width() - 40) / TilePitch, 1, int(m_tiles.size()));
        int const rows = (int(m_tiles.size()) + columns - 1) / columns;
        int const top = std::max(10, y + TileY - (rows - 1) * 133);
        for (int i = 0; i < m_tiles.size(); ++i) {
            int const row = i / columns;
            int const inRow = row + 1 < rows ? columns : int(m_tiles.size()) - row * columns;
            m_tiles[i]->move(x - inRow * TilePitch / 2 + (i % columns) * TilePitch + 5, top + row * 133);
        }
    }
    int const first = m_page == Page::Change ? ChangeY : PasswordY - (m_asksName ? FieldPitch : 0);
    int const left = x - FieldWidth / 2 - 1;
    for (int i = 0; i < m_fields.size(); ++i)
        m_fields[i]->setGeometry(QRect(left, y + first + i * FieldPitch, FieldWidth, FieldHeight).adjusted(4, 4, -4, -4));
    if (m_go)
        m_go->move(left + FieldWidth + 4, y + first + int(m_fields.size() - 1) * FieldPitch - 3);
    update();
}

void LogonView::resizeEvent(QResizeEvent*)
{
    m_background = {};
    Arrange();
}

// The one whose shape fits best, and of those the next larger one
static QPixmap BackgroundFor(QSize size)
{
    // Only the settings of the login screen have one of their own.
    if (auto const own = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}).Get("Login", "Background"); own && !own->empty()) {
        if (QPixmap const picture(QString::fromStdString(*own)); !picture.isNull()) {
            auto const large = picture.scaled(size, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
            return large.copy((large.width() - size.width()) / 2, (large.height() - size.height()) / 2, size.width(), size.height());
        }
    }
    static constexpr QSize s_sizes[] { { 1024, 768 }, { 1280, 960 }, { 1600, 1200 }, { 1280, 1024 }, { 1280, 768 }, { 1360, 768 }, { 1440, 900 }, { 1920, 1200 }, { 768, 1280 }, { 768, 1360 }, { 900, 1440 }, { 960, 1280 }, { 1024, 1280 } };
    double const wanted = double(size.width()) / std::max(1, size.height());
    QSize best = s_sizes[0];
    auto const badness = [&](QSize other) {
        double const shape = std::abs(std::log(double(other.width()) / other.height() / wanted));
        return shape * 10 + (other.width() < size.width() ? 1 - double(other.width()) / size.width() : 0);
    };
    for (auto const& other : s_sizes) {
        if (badness(other) < badness(best))
            best = other;
    }
    auto const path = XdgPaths::FindResource(QStringLiteral("Bitmaps/Logon%1x%2.jpg").arg(best.width()).arg(best.height()).toStdString());
    QPixmap const picture(path ? QString::fromStdString(path->string()) : QString());
    return picture.isNull() ? picture : picture.scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
}

void LogonView::paintEvent(QPaintEvent*)
{
    if (m_background.isNull())
        m_background = BackgroundFor(size());
    QPainter painter(this);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    if (m_background.isNull()) {
        QLinearGradient back(0, 0, 0, height()); // that of authui.dll
        back.setColorAt(0, QColor(0, 132, 217));
        back.setColorAt(1, QColor(0, 36, 58));
        painter.fillRect(rect(), back);
    } else {
        painter.drawPixmap(0, 0, m_background);
    }
    int const x = width() / 2;
    int const y = Middle();
    auto const brand = Bitmap(QStringLiteral("Brand"));
    painter.drawPixmap(x - brand.width() / 2, height() - Foot / 2 - brand.height() / 2, brand);

    painter.setPen(Qt::white);
    auto const write = [&](int top, int height, QFont const& font, QString const& text) {
        painter.setFont(font);
        DrawLetters(painter, QRect(20, top, width() - 40, height), int(Qt::AlignHCenter) | int(Qt::AlignVCenter), QFontMetrics(font).elidedText(text, Qt::ElideRight, width() - 40));
    };
    if (m_page == Page::Password || m_page == Page::Change) {
        int const lift = m_asksName ? FieldPitch : 0;
        // Without a line for that, everything above the field is nearer to it.
        bool const isShort = m_page == Page::Password && m_user.state.isEmpty();
        QRect const frame(x - 95, y - lift + (m_page == Page::Change ? ChangePictureY : PictureY) + (isShort ? 16 : 0), 190, 190);
        painter.drawPixmap(frame.adjusted(32, 32, -32, -32), m_user.picture);
        painter.drawPixmap(frame, Bitmap(QStringLiteral("LogonFrame11142")));
        if (m_page == Page::Password && !m_asksName) {
            write(y + NameY + (isShort ? 13 : 0), 28, LogonFont(18), m_user.name);
            write(y + StateY, 16, LogonFont(9), m_user.state);
        }
        for (auto const* field : m_fields) {
            int const number = !field->isEnabled() ? 11111 : field->hasFocus() ? 11112 : field->underMouse() ? 11113 : 11114;
            DrawStretched(painter, field->geometry().adjusted(-4, -4, 4, 4), Bitmap(QStringLiteral("LogonField%1").arg(number)), { 4, 4, 4, 4 });
        }
        // Below the field, where the hint would be
        if (m_page == Page::Password && !m_text.isEmpty())
            write(y + PasswordY + FieldHeight + 6, 16, LogonFont(9), m_text);
    } else if (m_page == Page::Message) {
        painter.setFont(LogonFont(9));
        int const space = std::min(width() - 120, 520);
        auto const area = painter.fontMetrics().boundingRect(QRect(0, 0, space, 1000), Qt::TextWordWrap, m_text);
        int const whole = 32 + 8 + area.width();
        int const left = x - whole / 2 - 8;
        int const high = std::max(32, area.height());
        int const top = y + MessageY + 32 - high;
        style()->standardIcon(m_isError ? QStyle::SP_MessageBoxCritical : QStyle::SP_MessageBoxInformation).paint(&painter, left, top + (high - 32) / 2, 32, 32);
        DrawLetters(painter, QRect(left + 40, top, area.width() + 2, high), int(Qt::AlignLeft) | int(Qt::AlignVCenter) | int(Qt::TextWordWrap), m_text);
    } else if (m_page == Page::Status) {
        painter.setFont(LogonFont(18));
        int const wide = painter.fontMetrics().horizontalAdvance(m_text);
        int const left = RingPlace().x();
        if (!m_leavesRingOut)
            painter.drawPixmap(RingPlace(), Bitmap(QStringLiteral("Ring20")), QRect(0, WelcomePicture::Frame(s_ringFrames) * 20, 20, 20));
        DrawLetters(painter, QRect(left + 25, y - 20, wide + 10, 38), int(Qt::AlignLeft) | int(Qt::AlignVCenter), m_text);
    }
}

bool LogonView::eventFilter(QObject* object, QEvent* event)
{
    switch (event->type()) {
    case QEvent::FocusIn:
    case QEvent::FocusOut:
    case QEvent::HoverEnter:
    case QEvent::HoverLeave:
        update();
        break;
    case QEvent::KeyPress:
        if (static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape) {
            keyPressEvent(static_cast<QKeyEvent*>(event));
            return true;
        }
        break;
    default:
        break;
    }
    return QWidget::eventFilter(object, event);
}

// The arrows go from one to the next, and the letters of the choices work without
// Alt, as nothing else can be typed there.
void LogonView::keyPressEvent(QKeyEvent* event)
{
    int const key = event->key();
    if (key == Qt::Key_Escape) {
        if (m_page == Page::Message)
            Q_EMIT MessageClosed();
        else if (m_page != Page::Status && m_page != Page::Users)
            Q_EMIT Canceled(false);
        return;
    }
    int const step = key == Qt::Key_Right || key == Qt::Key_Down ? 1 : key == Qt::Key_Left || key == Qt::Key_Up ? -1 : 0;
    auto const go = [&](auto const& items) {
        for (int i = 0; i < items.size(); ++i) {
            if (items[i]->hasFocus()) {
                items[std::clamp(i + step, 0, int(items.size()) - 1)]->setFocus();
                return;
            }
        }
        if (!items.isEmpty())
            items.first()->setFocus();
    };
    if (step != 0 && m_page == Page::Users) {
        go(m_tiles);
        return;
    }
    if (step != 0 && m_page == Page::Security) {
        go(m_links);
        return;
    }
    for (auto* link : m_links) {
        if (QKeySequence::mnemonic(link->text()) == QKeySequence(Qt::ALT | Qt::Key(key))) {
            link->click();
            return;
        }
    }
    event->accept();
}

// Tab stays here.
bool LogonView::focusNextPrevChild(bool next)
{
    QWidgetList all;
    for (auto* tile : m_tiles)
        all << tile;
    for (auto* field : m_fields) {
        if (!field->isReadOnly())
            all << field;
    }
    for (auto* link : m_links)
        all << link;
    for (auto* button : { m_go, m_below, m_optionsButton, m_power, m_powerMore }) {
        if (button && button->isVisible())
            all << button;
    }
    if (all.isEmpty())
        return true;
    auto const now = all.indexOf(focusWidget());
    all[now < 0 ? 0 : (now + (next ? 1 : all.size() - 1)) % all.size()]->setFocus(next ? Qt::TabFocusReason : Qt::BacktabFocusReason);
    return true;
}

}
