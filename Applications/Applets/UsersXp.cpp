// SPDX-License-Identifier: BSD-2-Clause
// User Accounts of Windows XP: pages in a window of their own. All places are those of
// the original, and its texts come from there where they are true here.
#include "Widgets.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreShell/Account.h>
#include <LibVitreShell/Accounts.h>
#include <LibVitreShell/Launcher.h>
#include <LibVitreShell/PasswordChanger.h>
#include <LibVitreShell/RootDialog.h>
#include <LibVitreTheme/StylePainter.h>

#include <QAbstractButton>
#include <QCheckBox>
#include <QCoreApplication>
#include <QFileDialog>
#include <QFileInfo>
#include <QImageReader>
#include <QLineEdit>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QRadioButton>
#include <QScrollArea>
#include <QStandardPaths>
#include <QTemporaryFile>

#include <functional>

namespace Vitre {

namespace {

constexpr int s_bar = 34;
constexpr int s_side = 200;
constexpr int s_left = 21;   // of what stands at the right
constexpr int s_width = 480; // of that

bool HasSkin() { return ThemeWatcher::Instance().Current().GetSkin(); }

// Blue, olive green, silver, or white and gray with a classic scheme
struct Colors {
    QColor paneTop, paneBottom, page, banner, titleOnPage, title, link, hotLink, boxBody, boxTitleEnd;
    static Colors Current()
    {
        auto const& theme = ThemeWatcher::Instance().Current();
        if (!theme.GetSkin()) {
            auto const window = ToQColor(theme[ColorRole::Window]);
            auto const text = ToQColor(theme[ColorRole::WindowText]);
            auto const face = ToQColor(theme[ColorRole::ButtonFace]);
            return { window, window, window, face, text, text, text, text, window, face };
        }
        auto const name = QString::fromStdString(theme.SkinName());
        if (name.contains(QLatin1String("homestead"), Qt::CaseInsensitive))
            return { 0xccd9ad, 0xa5bd84, 0xa5bd84, 0x96a867, 0xe0e7b8, 0x8fa35f, 0x56662d, 0x72921d, 0xf6f6ec, 0xe0e7b8 };
        if (name.contains(QLatin1String("metallic"), Qt::CaseInsensitive))
            return { 0xc4c8d4, 0xb1b3c8, 0xb1b3c8, 0x777792, 0xdfe5f7, 0x8c8ea8, 0x3f3d3d, 0x7e7c7c, 0xf0f1f5, 0xd6d7e0 };
        return { 0x7ba2e7, 0x6375d6, 0x6375d6, 0x3366cc, 0xd6dff5, 0x7294df, 0x215dc6, 0x428eff, 0xeff3ff, 0xc6d3f7 };
    }
};

// A text that does something, with a picture if it has one
class LinkButton final : public QAbstractButton {
public:
    LinkButton(QIcon const& icon, QString const& text, QColor const& color, std::function<void()> action, QWidget* parent)
        : QAbstractButton(parent)
        , m_color(color)
    {
        setIcon(icon);
        setText(text);
        setCursor(Qt::PointingHandCursor);
        setAttribute(Qt::WA_Hover);
        connect(this, &QAbstractButton::clicked, this, action);
        auto const box = fontMetrics().boundingRect(QRect(0, 0, 400, 100), Qt::TextWordWrap, text);
        resize(box.width() + (icon.isNull() ? 2 : 22), std::max(icon.isNull() ? 14 : 18, box.height()));
    }
    void SetHotColor(QColor const& color) { m_hot = color; }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        int x = 0;
        if (!icon().isNull()) {
            icon().paint(&painter, 0, 1, 16, 16);
            x = 20;
        }
        auto used = font();
        used.setUnderline(underMouse() || hasFocus());
        painter.setFont(used);
        painter.setPen(underMouse() && m_hot.isValid() ? m_hot : m_color);
        painter.drawText(rect().adjusted(x, 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter | Qt::TextWordWrap, text());
    }

private:
    QColor m_color;
    QColor m_hot;
};

// The picture of somebody with the name beside it
class PersonButton final : public QAbstractButton {
public:
    PersonButton(UserEntry const& user, QColor const& color, QWidget* parent)
        : QAbstractButton(parent)
        , m_user(user)
        , m_picture(UserPicture(user.login))
        , m_color(color)
    {
        setAccessibleName(user.name);
        setAttribute(Qt::WA_Hover);
        resize(225, 50);
    }
    void SetPicture(QPixmap const& picture)
    {
        m_picture = picture;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        bool const isHot = isEnabled() && (underMouse() || hasFocus()) && focusPolicy() != Qt::NoFocus;
        if (isHot) {
            painter.setPen(ToQColor(ThemeWatcher::Instance().Current()[ColorRole::Hilight]));
            painter.drawRect(0, 0, width() - 1, height() - 1);
        }
        painter.drawPixmap(QRect(1, 1, 48, 48), m_picture);
        painter.setPen(m_color);
        auto bold = font();
        bold.setBold(true);
        painter.setFont(bold);
        painter.drawText(QRect(62, 0, width() - 64, 15), Qt::AlignLeft | Qt::AlignVCenter, painter.fontMetrics().elidedText(m_user.name, Qt::ElideRight, width() - 64));
        painter.setFont(font());
        painter.drawText(QRect(62, 13, width() - 64, 15), Qt::AlignLeft | Qt::AlignVCenter, m_user.isAdministrator ? QObject::tr("Computer administrator") : QObject::tr("Limited account"));
    }

private:
    UserEntry m_user;
    QPixmap m_picture;
    QColor m_color;
};

class PictureButton final : public QAbstractButton {
public:
    PictureButton(QString const& path, QWidget* parent)
        : QAbstractButton(parent)
        , m_picture(QPixmap(path).scaled(48, 48, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation))
    {
        setCheckable(true);
        setAutoExclusive(true);
        setAttribute(Qt::WA_Hover);
        setAccessibleName(QFileInfo(path).completeBaseName());
        setCursor(Qt::PointingHandCursor);
        resize(54, 54);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.drawPixmap(3, 3, m_picture);
        if (isChecked() || underMouse()) {
            painter.setPen(QPen(ToQColor(ThemeWatcher::Instance().Current()[ColorRole::Hilight]), isChecked() ? 2 : 1));
            painter.drawRect(isChecked() ? rect().adjusted(1, 1, -1, -1) : rect().adjusted(0, 0, -1, -1));
        }
    }

private:
    QPixmap m_picture;
};

class UsersWindow final : public QWidget {
    Q_OBJECT
public:
    explicit UsersWindow(QString const& page)
        : m_area(new QScrollArea(this))
    {
        setAttribute(Qt::WA_DeleteOnClose);
        setWindowTitle(tr("User Accounts"));
        setWindowIcon(QIcon::fromTheme(QStringLiteral("system-users")));
        setMinimumSize(560, 320);
        resize(722, 496);
        setMouseTracking(true);
        m_area->setFrameStyle(QFrame::NoFrame);
        m_area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_area->setWidgetResizable(true);
        connect(&ThemeWatcher::Instance(), &ThemeWatcher::Changed, this, &UsersWindow::Build);
        connect(&m_changer, &PasswordChanger::Changed, this, [this] { Return(); });
        connect(&m_changer, &PasswordChanger::OldIsWrong, this, [this] {
            Complain(tr("The current password is not correct."));
            m_fields[0]->clear();
            m_fields[0]->setFocus();
            m_do->setEnabled(true);
        });
        connect(&m_changer, &PasswordChanger::Failed, this, [this](QString const& why) {
            Complain(why.isEmpty() ? tr("The password could not be changed.") : why);
            m_do->setEnabled(true);
        });
        m_history << QStringLiteral("main");
        if (!page.isEmpty())
            m_history << page;
        m_position = int(m_history.size()) - 1;
        Build();
    }

protected:
    void resizeEvent(QResizeEvent*) override { m_area->setGeometry(s_side, s_bar, width() - s_side, height() - s_bar); }
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        auto const colors = Colors::Current();
        painter.fillRect(0, 0, width(), s_bar, palette().color(QPalette::Window));
        // Back, forward and home
        auto const file = XdgPaths::FindResource("Bitmaps/AccountButtons.png");
        QPixmap const pictures = file ? QPixmap(QString::fromStdString(file->string())) : QPixmap();
        for (int i = 0; i < 3; ++i) {
            bool const isOn = IsOn(i);
            auto const place = PlaceOf(i);
            if (isOn && i == m_hovered) {
                QtCanvas canvas(painter);
                auto const& theme = ThemeWatcher::Instance().Current();
                if (auto const* skin = theme.GetSkin(); !skin || !skin->Draw(canvas, FromQRect(place), "toolbar.button", 1))
                    StylePainter::DrawFrame(canvas, FromQRect(place), theme, FrameStyle::RaisedPanel);
            }
            QIcon icon;
            if (!pictures.isNull())
                icon.addPixmap(pictures.copy(i * 24, 0, 24, 24));
            else
                icon = QIcon::fromTheme(i == 0 ? QStringLiteral("go-previous") : i == 1 ? QStringLiteral("go-next") : QStringLiteral("system-users"));
            icon.paint(&painter, place.x() + 2, 3, 24, 24, Qt::AlignCenter, isOn ? QIcon::Normal : QIcon::Disabled);
            painter.setPen(palette().color(isOn ? QPalette::Active : QPalette::Disabled, QPalette::WindowText));
            if (i != 1)
                painter.drawText(QRect(place.x() + 28, 1, 60, 28), Qt::AlignLeft | Qt::AlignVCenter, i == 0 ? tr("Back") : tr("Home"));
        }
        QLinearGradient side(0, s_bar, 0, height());
        side.setColorAt(0, colors.paneTop);
        side.setColorAt(1, colors.paneBottom);
        painter.fillRect(0, s_bar, s_side, height() - s_bar, side);
        // The boxes with links
        auto bold = font();
        bold.setBold(true);
        for (auto const& [title, box] : std::as_const(m_boxes)) {
            painter.fillRect(box, colors.boxBody);
            QRect const head(box.x(), box.y(), box.width(), 22);
            QLinearGradient light(head.topLeft(), head.topRight());
            light.setColorAt(0, HasSkin() ? QColor(Qt::white) : colors.boxTitleEnd);
            light.setColorAt(0.3, HasSkin() ? QColor(Qt::white) : colors.boxTitleEnd);
            light.setColorAt(1, colors.boxTitleEnd);
            painter.fillRect(head, light);
            painter.fillRect(head.x(), head.bottom(), head.width(), 1, colors.boxTitleEnd);
            painter.setPen(HasSkin() ? QColor(Qt::white) : colors.boxTitleEnd);
            painter.drawRect(box.adjusted(0, 0, -1, -1));
            painter.setFont(bold);
            painter.setPen(colors.link);
            painter.drawText(head.adjusted(11, 0, 0, -1), Qt::AlignLeft | Qt::AlignVCenter, title);
        }
    }
    void mouseMoveEvent(QMouseEvent* event) override
    {
        int const over = At(event->position().toPoint());
        if (std::exchange(m_hovered, over) != over)
            update(0, 0, width(), s_bar);
    }
    void leaveEvent(QEvent*) override
    {
        m_hovered = -1;
        update(0, 0, width(), s_bar);
    }
    void mouseReleaseEvent(QMouseEvent* event) override
    {
        int const over = At(event->position().toPoint());
        if (event->button() != Qt::LeftButton || over < 0 || !IsOn(over))
            return;
        if (over == 2) {
            Go(QStringLiteral("main"));
            return;
        }
        m_position += over == 0 ? -1 : 1;
        Build();
    }
    void keyPressEvent(QKeyEvent* event) override
    {
        if (event->key() == Qt::Key_Escape && m_cancel)
            m_cancel->click();
        else if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && m_do && m_do->isEnabled())
            m_do->click();
        else
            QWidget::keyPressEvent(event);
    }

private:
    static QRect PlaceOf(int button) { return button == 0 ? QRect(2, 2, 59, 27) : button == 1 ? QRect(63, 2, 28, 27) : QRect(97, 2, 66, 27); }
    int At(QPoint point) const
    {
        for (int i = 0; i < 3; ++i) {
            if (PlaceOf(i).contains(point))
                return i;
        }
        return -1;
    }
    bool IsOn(int button) const { return button == 0 ? m_position > 0 : button == 1 ? m_position + 1 < m_history.size() : m_history[m_position] != QLatin1String("main"); }

    void Go(QString const& page)
    {
        m_history = m_history.mid(0, m_position + 1);
        m_history << page;
        ++m_position;
        Build();
    }
    // After a change: to the account that it was about, without what led here
    void Return()
    {
        bool const isGone = m_history[m_position] == QLatin1String("delete") || m_history[m_position] == QLatin1String("create2");
        Go(isGone ? QStringLiteral("main") : m_history[m_position] == QLatin1String("logon") ? QStringLiteral("main") : QStringLiteral("account"));
    }

    // ---- What pages are made of

    QLabel* AddText(QString const& text, int x, int y, int width, QColor const& color = Qt::black)
    {
        auto* label = new QLabel(text, m_page);
        label->setWordWrap(true);
        label->setAlignment(Qt::AlignLeft | Qt::AlignTop);
        label->setGeometry(x, y, width, label->fontMetrics().boundingRect(QRect(0, 0, width, 1000), Qt::TextWordWrap, text).height() + 2);
        auto colors = label->palette();
        colors.setColor(QPalette::WindowText, HasSkin() ? color : palette().color(QPalette::WindowText));
        label->setPalette(colors);
        return label;
    }
    int AddTitle(QString const& text, bool isMain = false, int y = 24)
    {
        auto* label = new QLabel(text, m_page);
        QFont large(QStringLiteral("Franklin Gothic Medium"));
        large.setPixelSize(isMain ? 27 : 24);
        large.setStyleStrategy(QFont::PreferAntialias);
        label->setFont(large);
        label->setWordWrap(true);
        label->setAlignment(Qt::AlignLeft | Qt::AlignTop);
        auto const now = Colors::Current();
        auto colors = label->palette();
        colors.setColor(QPalette::WindowText, m_isMain ? now.titleOnPage : now.title);
        label->setPalette(colors);
        int const height = QFontMetrics(large).boundingRect(QRect(0, 0, s_width, 1000), Qt::TextWordWrap, text).height();
        label->setGeometry(s_left, y, s_width, height + 4);
        return y + height;
    }
    void AddTask(QString const& text, int x, int y, std::function<void()> action)
    {
        auto const now = Colors::Current();
        auto* link = new LinkButton(QIcon::fromTheme(QStringLiteral("task-arrow"), QIcon::fromTheme(QStringLiteral("go-next"))), text, m_isMain && HasSkin() ? QColor(Qt::white) : now.link, std::move(action), m_page);
        if (!m_isMain)
            link->SetHotColor(now.hotLink);
        link->move(x, y);
    }
    QLineEdit* AddField(QString const& label, int y, int width, bool isSecret)
    {
        AddText(label, s_left, y, s_width);
        auto* field = new QLineEdit(m_page);
        field->setGeometry(s_left, y + 16, width, 19);
        field->setAccessibleName(label);
        if (isSecret)
            field->setEchoMode(QLineEdit::Password);
        m_fields << field;
        return field;
    }
    QFrame* AddLine(int y)
    {
        class Line final : public QFrame {
        public:
            using QFrame::QFrame;

        protected:
            void paintEvent(QPaintEvent*) override
            {
                QPainter painter(this);
                QLinearGradient light(0, 0, width(), 0);
                light.setColorAt(0, Qt::transparent);
                light.setColorAt(1, QColor(0x316ac5));
                painter.fillRect(0, 0, width(), 1, light);
            }
        };
        auto* line = new Line(m_page);
        line->setGeometry(s_left, y, s_width, 1);
        return line;
    }
    // Below a line at that height, from the right
    void AddButtons(int y, QString const& accept, std::function<void()> action, bool canGoBack = false)
    {
        AddLine(y);
        auto const add = [&](QString const& text, int right) {
            auto* button = new QPushButton(text, m_page);
            int const width = std::max(47, button->fontMetrics().horizontalAdvance(QString(text).remove(QLatin1Char('&'))) + 26);
            button->setGeometry(right - width, y + 11, width, 20);
            button->setAutoDefault(false);
            return button;
        };
        m_cancel = add(tr("Cancel"), s_left + s_width);
        connect(m_cancel, &QPushButton::clicked, this, [this] {
            // To where this began
            int back = m_position - 1;
            while (back > 0 && (m_history[back].startsWith(QLatin1String("create"))))
                --back;
            Go(back >= 0 ? QString(m_history[back]) : QStringLiteral("main"));
        });
        m_do = add(accept, m_cancel->x() - 10);
        m_do->setDefault(true);
        connect(m_do, &QPushButton::clicked, this, action);
        if (canGoBack) {
            auto* back = add(tr("< &Back"), m_do->x() - 10);
            connect(back, &QPushButton::clicked, this, [this] {
                --m_position;
                Build();
            });
        }
        for (auto* field : std::as_const(m_fields))
            connect(field, &QLineEdit::returnPressed, m_do, &QPushButton::click);
    }
    void Complain(QString const& text) { QMessageBox::warning(this, tr("User Accounts"), text); }

    struct SideLink {
        QString text;
        std::function<void()> action;
        bool isHelp { false };
    };
    void AddBox(QString const& title, QList<SideLink> const& links)
    {
        int const top = m_boxes.isEmpty() ? s_bar + 11 : m_boxes.last().second.bottom() + 12;
        int y = top + 29;
        auto const now = Colors::Current();
        for (auto const& link : links) {
            auto* button = new LinkButton(link.isHelp ? QIcon::fromTheme(QStringLiteral("account-help"), QIcon::fromTheme(QStringLiteral("help"))) : QIcon(), link.text, now.link, link.action, this);
            button->SetHotColor(now.hotLink);
            button->move(link.isHelp ? 24 : 19, y);
            button->show();
            m_side << button;
            y += link.isHelp ? 20 : 17;
        }
        m_boxes << std::pair { title, QRect(11, top, 178, y - top + 4) };
    }
    // In our own words, as there is no help
    SideLink Help(QString const& title, QString const& text)
    {
        return { title, [this, title, text] { QMessageBox::information(this, title, text); }, true };
    }
    SideLink AboutTypes()
    {
        return Help(tr("User account types"), tr("A computer administrator may install programs, change settings for everybody and change the accounts of others, after typing the password.\n\nSomebody with a limited account can use all programs, and change everything that only concerns this account."));
    }
    SideLink AboutAccounts()
    {
        return Help(tr("User accounts"), tr("Everybody who uses this computer can have an account. It has its own documents, settings and password, and nobody with a limited account can see into those of others.\n\nEach account has a short name for the system, in small letters, which never changes, and a full name, which you can change here."));
    }

    // ---- The pages

    void Build()
    {
        qDeleteAll(std::exchange(m_side, {}));
        m_boxes.clear();
        m_fields.clear();
        m_do = m_cancel = nullptr;
        auto const page = m_history[m_position];
        m_isMain = page == QLatin1String("main");
        m_user = UserEntry::Find(page == QLatin1String("picture") && !m_history.contains(QLatin1String("account")) ? QString() : m_chosen);
        m_page = new Page(m_isMain);
        m_page->setMinimumSize(s_left * 2 + s_width, 440);
        if (page == QLatin1String("change"))
            ShowPick();
        else if (page == QLatin1String("account"))
            ShowAccount();
        else if (page == QLatin1String("name"))
            ShowName();
        else if (page == QLatin1String("password"))
            ShowPassword();
        else if (page == QLatin1String("picture"))
            ShowPictures();
        else if (page == QLatin1String("type"))
            ShowType(false);
        else if (page == QLatin1String("create"))
            ShowNewName();
        else if (page == QLatin1String("create2"))
            ShowType(true);
        else if (page == QLatin1String("delete"))
            ShowDelete();
        else if (page == QLatin1String("logon"))
            ShowLogon();
        else
            ShowMain();
        m_area->setWidget(m_page); // which deletes the one before
        if (!m_fields.isEmpty()) {
            m_fields.first()->setFocus();
            m_fields.first()->selectAll();
        }
        update();
    }

    // Blue with a band at the top, or white
    class Page final : public QWidget {
    public:
        explicit Page(bool isMain)
            : m_isMain(isMain)
        {
        }

    protected:
        void paintEvent(QPaintEvent*) override
        {
            QPainter painter(this);
            auto const colors = Colors::Current();
            if (!m_isMain) {
                painter.fillRect(rect(), HasSkin() ? QColor(Qt::white) : colors.page);
                return;
            }
            painter.fillRect(rect(), colors.page);
            QLinearGradient band(0, 0, width(), 0);
            band.setColorAt(0, colors.banner);
            band.setColorAt(1, colors.page);
            painter.fillRect(0, 0, width(), 32, band);
            QIcon::fromTheme(QStringLiteral("account-users"), QIcon::fromTheme(QStringLiteral("system-users"))).paint(&painter, 11, 3, 32, 32);
            auto bold = font();
            bold.setBold(true);
            painter.setFont(bold);
            painter.setPen(HasSkin() ? QColor(Qt::white) : colors.link);
            painter.drawText(53, 20, UsersWindow::tr("User Accounts"));
        }

    private:
        bool m_isMain;
    };

    void AddPeople(int y)
    {
        auto const all = UserEntry::All();
        for (int i = 0; i < all.size(); ++i) {
            auto* person = new PersonButton(all[i], m_isMain && HasSkin() ? QColor(Qt::white) : Colors::Current().link, m_page);
            person->setCursor(Qt::PointingHandCursor);
            person->setToolTip(tr("Change this person's account information, such as the account type, name, password, or picture, or delete this account."));
            person->move(39 + i % 2 * 235, y + i / 2 * 68);
            connect(person, &QAbstractButton::clicked, this, [this, login = all[i].login] {
                m_chosen = login;
                Go(QStringLiteral("account"));
            });
        }
        m_page->setMinimumHeight(y + (int(all.size()) + 1) / 2 * 68);
    }

    void ShowMain()
    {
        AddBox(tr("Learn About"), { AboutAccounts(), AboutTypes(), Help(tr("Switching users"), tr("With \"Switch User\" in \"Log Off\", somebody else can log on while your programs go on running. The screen is locked first, and you find everything as it was.")) });
        AddTitle(tr("Pick a task..."), true, 69);
        AddTask(tr("Change an account"), 25, 116, [this] { Go(QStringLiteral("change")); });
        AddTask(tr("Create a new account"), 25, 155, [this] { Go(QStringLiteral("create")); });
        AddTask(tr("Change the way users log on or off"), 25, 194, [this] { Go(QStringLiteral("logon")); });
        AddTitle(tr("or pick an account to change"), true, 236);
        AddPeople(298);
    }

    void ShowPick()
    {
        AddBox(tr("Related Tasks"), { { tr("Create a new account"), [this] { Go(QStringLiteral("create")); } } });
        AddBox(tr("Learn About"), { AboutAccounts() });
        AddTitle(tr("Pick an account to change"), true, 23);
        AddPeople(85);
    }

    void ShowAccount()
    {
        QList<SideLink> related;
        if (m_user.isMe)
            related << SideLink { tr("Manage my network passwords"), [this] {
                for (auto const* program : { "kwalletmanager5", "kwalletmanager6", "kwalletmanager", "seahorse" }) {
                    if (!QStandardPaths::findExecutable(QLatin1String(program)).isEmpty()) {
                        Launcher::Run({ QLatin1String(program) });
                        return;
                    }
                }
                QMessageBox::information(this, tr("User Accounts"), tr("There is no program for this here. KWalletManager and Seahorse are such programs."));
            } };
        related << SideLink { tr("Change another account"), [this] { Go(QStringLiteral("change")); } } << SideLink { tr("Create a new account"), [this] { Go(QStringLiteral("create")); } };
        AddBox(tr("Related Tasks"), related);
        bool const isMe = m_user.isMe;
        AddTitle(isMe ? tr("What do you want to change about your account?") : tr("What do you want to change about %1's account?").arg(m_user.name));
        int y = 93;
        auto const add = [&](QString const& text, char const* page) {
            AddTask(text, 26, y, [this, page] { Go(QLatin1String(page)); });
            y += 39;
        };
        add(isMe ? tr("Change my name") : tr("Change the name"), "name");
        add(isMe ? tr("Change my password") : tr("Change the password"), "password");
        add(isMe ? tr("Change my picture") : tr("Change the picture"), "picture");
        add(isMe ? tr("Change my account type") : tr("Change the account type"), "type");
        if (!isMe)
            add(tr("Delete the account"), "delete");
        auto* person = new PersonButton(m_user, Colors::Current().link, m_page);
        person->setFocusPolicy(Qt::NoFocus);
        person->move(268, 96);
    }

    void ShowName()
    {
        AddTitle(m_user.isMe ? tr("Provide a new name for your account") : tr("Provide a new name for %1's account").arg(m_user.name));
        auto* field = AddField(tr("Type a new name for %1:").arg(m_user.name), 62, 213, false);
        field->setText(m_user.name);
        AddText(tr("This name will appear on the Welcome screen and on the Start menu. The short name \"%1\" and the folder of the account stay as they are.").arg(m_user.login), s_left, 107, s_width);
        AddButtons(146, tr("&Change Name"), [this, field] {
            if (m_user.Rename(this, field->text()))
                Return();
        });
        auto const check = [this, field] { m_do->setEnabled(!UserEntry::LoginFor(field->text()).isEmpty() && field->text().trimmed() != m_user.name); };
        connect(field, &QLineEdit::textChanged, this, check);
        check();
    }

    void ShowPassword()
    {
        AddBox(tr("Learn About"), { Help(tr("Creating a secure password"), tr("A long password is a good one. Several words that have nothing to do with each other are easier to remember than a few strange characters, and harder to guess.")), Help(tr("Remembering a password"), tr("Nobody can look up a password, not even an administrator. An administrator can only give the account a new one.")) });
        AddTitle(m_user.isMe ? tr("Change your password") : tr("Change %1's password").arg(m_user.name));
        int y = 62;
        if (m_user.isMe) {
            AddField(tr("Type your current password:"), y, 432, true);
            y += 47;
        }
        auto* first = AddField(tr("Type a new password:"), y, 432, true);
        auto* again = AddField(tr("Type the new password again to confirm:"), y + 47, 432, true);
        AddText(tr("If your password contains capital letters, be sure to type them the same way every time you log on."), s_left, y + 94, 432);
        AddButtons(y + 140, tr("&Change Password"), [this, first, again] {
            if (first->text().isEmpty()) {
                Complain(tr("Please type a password."));
            } else if (first->text() != again->text()) {
                Complain(tr("The passwords you typed do not match. Please retype the new password in both boxes."));
            } else if (m_user.isMe) {
                m_do->setEnabled(false);
                m_changer.Start(m_fields[0]->text(), first->text());
            } else if (QString why; m_user.SetPassword(this, first->text(), why)) {
                Return();
            } else if (!why.isEmpty()) {
                Complain(why);
            }
        });
    }

    void ShowPictures()
    {
        // The one of now, in a box of its own
        m_boxes << std::pair { tr("Current Picture"), QRect(11, s_bar + 11, 178, 79) };
        auto* now = new QLabel(this);
        now->setPixmap(UserPicture(m_user.login));
        now->setGeometry(20, s_bar + 36, 48, 48);
        now->show();
        m_side << now;
        AddBox(tr("Related Tasks"), { { tr("Change the computer theme"), [] { Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/DisplaySettings"), QStringLiteral("-t"), QStringLiteral("themes") }); } } });
        AddTitle(m_user.isMe ? tr("Pick a new picture for your account") : tr("Pick a new picture for %1's account").arg(m_user.name));
        AddText(tr("The picture you choose will appear on the Welcome screen."), s_left, 62, s_width);
        auto* list = new QScrollArea(m_page);
        list->setGeometry(s_left, 97, s_width, 132);
        list->setFrameStyle(int(QFrame::Box) | int(QFrame::Plain));
        list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        list->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
        auto* inside = new QWidget;
        auto white = inside->palette();
        white.setColor(QPalette::Window, palette().color(QPalette::Base));
        inside->setPalette(white);
        inside->setAutoFillBackground(true);
        auto const paths = UserEntry::Pictures();
        m_wanted = {};
        for (int i = 0; i < paths.size(); ++i) {
            auto* choice = new PictureButton(paths[i], inside);
            choice->move(5 + i % 7 * 62, 5 + i / 7 * 62);
            connect(choice, &QAbstractButton::clicked, this, [this, path = paths[i]] { Take(path); });
        }
        inside->resize(s_width - 22, std::max(128, (int(paths.size()) + 6) / 7 * 62 + 8));
        list->setWidget(inside);
        auto* browse = new LinkButton(QIcon::fromTheme(QStringLiteral("account-find"), QIcon::fromTheme(QStringLiteral("search"))), tr("Browse for more pictures"), Colors::Current().link, [this] {
            auto const path = QFileDialog::getOpenFileName(this, tr("Open"), QStandardPaths::writableLocation(QStandardPaths::PicturesLocation), tr("Pictures (*.png *.jpg *.jpeg *.bmp *.gif *.webp)"));
            if (!path.isEmpty() && Take(path))
                m_do->click();
        }, m_page);
        browse->move(23, 241);
        AddButtons(271, tr("&Change Picture"), [this] {
            if (m_user.SetPicture(this, m_wanted))
                Return();
        });
        m_do->setEnabled(false);
    }
    bool Take(QString const& path)
    {
        QImageReader reader(path);
        reader.setAutoTransform(true);
        auto const picture = reader.read();
        if (picture.isNull()) {
            Complain(tr("This file can't be used as a picture."));
            return false;
        }
        m_wanted = picture;
        m_do->setEnabled(true);
        return true;
    }

    // For somebody who is there, or for a new account
    void ShowType(bool isNew)
    {
        AddBox(tr("Learn About"), { AboutTypes() });
        AddTitle(isNew ? tr("Pick an account type") : m_user.isMe ? tr("Pick a new account type") : tr("Pick a new account type for %1").arg(m_user.name));
        int administrators = 0;
        for (auto const& user : UserEntry::All())
            administrators += user.isAdministrator;
        bool const isLast = !isNew && m_user.isAdministrator && administrators < 2;
        int y = 66;
        if (isLast) {
            auto const* text = AddText(tr("You must make another user of this computer an administrator before you can change this account's type. This ensures that there is always at least one user who can administer this computer."), s_left, 62, s_width);
            y = text->geometry().bottom() + 12;
        }
        auto* administrator = new QRadioButton(tr("Computer &administrator"), m_page);
        administrator->setGeometry(25, y, 140, 17);
        auto* limited = new QRadioButton(tr("&Limited"), m_page);
        limited->setGeometry(169, y, 100, 17);
        bool const wasAdministrator = isNew ? false : m_user.isAdministrator;
        (wasAdministrator ? administrator : limited)->setChecked(true);
        administrator->setEnabled(!UserEntry::AdministratorGroup().isEmpty());
        limited->setEnabled(!isLast);
        AddLine(y + 21);
        auto* text = AddText({}, 32, y + 35, s_width - 20);
        text->setFixedHeight(120);
        auto const show = [text, administrator] {
            QString const dot = QStringLiteral("\n          \u2022  ");
            text->setText(administrator->isChecked() ? tr("With a computer administrator account, you can:") + dot + tr("Create, change, and delete accounts") + dot + tr("Make system-wide changes") + dot + tr("Install programs and access all files")
                                                     : tr("With a limited account, you can:") + dot + tr("Change or remove your password") + dot + tr("Change your picture, theme, and other desktop settings") + dot + tr("View files you created") + dot + tr("Use all programs that are installed"));
        };
        show();
        AddButtons(y + 206, isNew ? tr("&Create Account") : tr("&Change Account Type"), [this, isNew, administrator] {
            if (isNew) {
                if (!UserEntry::Create(this, m_newName, administrator->isChecked()))
                    return;
                // It can only be used with a password.
                m_chosen = UserEntry::LoginFor(m_newName);
                Go(QStringLiteral("password"));
            } else if (m_user.SetAdministrator(this, administrator->isChecked())) {
                Return();
            }
        }, isNew);
        connect(administrator, &QRadioButton::toggled, this, [this, show, isNew, wasAdministrator](bool is) {
            show();
            m_do->setEnabled(isNew || is != wasAdministrator);
        });
        m_do->setEnabled(isNew);
    }

    void ShowNewName()
    {
        AddTitle(tr("Name the new account"));
        auto* field = AddField(tr("Type a name for the new account:"), 62, 213, false);
        auto* text = AddText(tr("This name will appear on the Welcome screen and on the Start menu."), s_left, 107, s_width);
        AddButtons(140, tr("&Next >"), [this, field] {
            m_newName = field->text().trimmed();
            Go(QStringLiteral("create2"));
        });
        m_do->setEnabled(false);
        connect(field, &QLineEdit::textChanged, this, [this, text](QString const& name) {
            auto const login = UserEntry::LoginFor(name);
            m_do->setEnabled(!login.isEmpty());
            text->setText(login.isEmpty() || login == name.trimmed() ? tr("This name will appear on the Welcome screen and on the Start menu.") : tr("This name will appear on the Welcome screen and on the Start menu. Its short name is \"%1\".").arg(login));
        });
    }

    void ShowDelete()
    {
        AddTitle(tr("Do you want to keep %1's files?").arg(m_user.name));
        AddText(tr("The files of this account are in the folder \"%1\". You can keep that folder, or delete it together with the account. Deleted files can't be brought back.").arg(m_user.home), s_left, 62, s_width);
        AddButtons(118, tr("&Keep Files"), [this] {
            if (QMessageBox::question(this, tr("User Accounts"), tr("Are you sure you want to delete %1's account? The files are kept.").arg(m_user.name), QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes)
                Delete(false);
        });
        auto* erase = new QPushButton(tr("&Delete Files"), m_page);
        erase->setGeometry(m_do->x() - 104, m_do->y(), 94, 20);
        connect(erase, &QPushButton::clicked, this, [this] {
            if (QMessageBox::warning(this, tr("User Accounts"), tr("Are you sure you want to delete %1's account and all files in \"%2\"?").arg(m_user.name, m_user.home), QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes)
                Delete(true);
        });
    }
    void Delete(bool withFiles)
    {
        if (!m_user.Delete(this, withFiles))
            return;
        m_chosen.clear();
        Return();
    }

    void ShowLogon()
    {
        AddBox(tr("Related Tasks"), { { tr("Manage accounts"), [this] { Go(QStringLiteral("main")); } } });
        AddTitle(tr("Select logon and logoff options"));
        auto* welcome = new QCheckBox(tr("Use the &Welcome screen"), m_page);
        auto bold = welcome->font();
        bold.setBold(true);
        welcome->setFont(bold);
        welcome->setGeometry(25, 66, 300, 17);
        bool const before = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}).GetBool("Shell", "WelcomeScreen").value_or(true);
        welcome->setChecked(before);
        AddText(tr("By using the Welcome screen, you can simply click your account name to log on. For added security, you can turn off this feature and use the classic logon prompt which requires users to type a user account name. This also decides how a locked screen looks."), 41, 84, s_width - 20);
        auto* automatic = new LinkButton({}, tr("Log on automatically when the computer starts"), Colors::Current().link, [] { Launcher::Run({ QCoreApplication::applicationFilePath(), QStringLiteral("users"), QStringLiteral("list") }); }, m_page);
        automatic->SetHotColor(Colors::Current().hotLink);
        automatic->move(25, 148);
        AddButtons(192, tr("&Apply Options"), [this, welcome, before] {
            bool const now = welcome->isChecked();
            if (now != before) {
                auto settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
                settings.Set("Shell", "WelcomeScreen", now ? "true" : "false");
                settings.Save(XdgPaths::SettingsFile());
                TellLoginScreen(settings);
            }
            Return();
        });
    }
    // The login screen has settings of its own, which belong to root.
    void TellLoginScreen(ConfigFile const& settings)
    {
        if (!QFileInfo::exists(QStringLiteral("/usr/local/share/Vitre32/Login/Vitre32/Settings.ini")))
            return;
        QTemporaryFile copy;
        if (!copy.open() || !settings.Save(copy.fileName().toStdString()))
            return;
        RootDialog::Run(this, tr("User Accounts"), tr("change the login screen"), { QCoreApplication::applicationDirPath() + QStringLiteral("/ImportWindows"), QStringLiteral("--share-settings"), copy.fileName() });
    }

    QScrollArea* m_area;
    QWidget* m_page { nullptr };
    QStringList m_history;
    int m_position { 0 };
    QString m_chosen; // whose account it is about
    UserEntry m_user;
    QString m_newName;
    bool m_isMain { true };
    int m_hovered { -1 };
    QList<std::pair<QString, QRect>> m_boxes;
    QList<QWidget*> m_side;
    QList<QLineEdit*> m_fields;
    QPushButton* m_do { nullptr };
    QPushButton* m_cancel { nullptr };
    QImage m_wanted;
    PasswordChanger m_changer;
};

}

void ShowUsersOfXp(QString const& page) { (new UsersWindow(page))->show(); }

}

#include "UsersXp.moc"
