// SPDX-License-Identifier: BSD-2-Clause
#include "Widgets.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/Issues.h>
#include <LibVitreShell/Launcher.h>

#include <QCoreApplication>
#include <QHBoxLayout>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QProcess>
#include <QScrollArea>
#include <QStandardPaths>
#include <QThreadPool>

namespace Vitre {

namespace {

enum class State { Looking, On, Check, Off, Missing };

struct Findings {
    State firewall { State::Looking };
    State updates { State::Looking };
    State viruses { State::Looking };
    int count { 0 }; // of updates
    Issue issue;     // what turns the firewall on
};

QString Output(QString const& program, QStringList const& arguments)
{
    if (QStandardPaths::findExecutable(program).isEmpty())
        return {};
    QProcess process;
    process.setStandardErrorFile(QProcess::nullDevice());
    process.start(program, arguments, QIODevice::ReadOnly);
    process.waitForFinished(5000);
    return QString::fromLocal8Bit(process.readAllStandardOutput());
}

bool HasProgram(char const* name) { return !QStandardPaths::findExecutable(QLatin1String(name)).isEmpty(); }

// Takes a moment
Findings Look()
{
    Findings found;
    auto const isActive = [](char const* service) { return Output(QStringLiteral("systemctl"), { QStringLiteral("is-active"), QLatin1String(service) }).trimmed() == QLatin1String("active"); };
    found.firewall = State::Missing;
    for (auto const& issue : IssueWatcher::Find()) {
        if (issue.id == QLatin1String("Firewall")) {
            found.firewall = State::Off;
            found.issue = issue;
        }
    }
    if (found.firewall == State::Missing && (isActive("firewalld") || isActive("ufw") || isActive("nftables") || isActive("iptables")))
        found.firewall = State::On;
    // Only what the package manager knows already
    if (HasProgram("pacman"))
        found.count = int(Output(QStringLiteral("pacman"), { QStringLiteral("-Qu") }).split(QLatin1Char('\n'), Qt::SkipEmptyParts).size());
    else if (HasProgram("apt"))
        found.count = std::max(0, int(Output(QStringLiteral("apt"), { QStringLiteral("list"), QStringLiteral("--upgradable") }).split(QLatin1Char('\n'), Qt::SkipEmptyParts).size()) - 1);
    found.updates = found.count > 0 ? State::Check : State::On;
    found.viruses = !HasProgram("clamscan") ? State::Missing : isActive("clamav-daemon") || isActive("clamd@scan") || isActive("clamd") ? State::On : State::Off;
    return found;
}

QPixmap Import(int number)
{
    auto const file = XdgPaths::FindResource("Bitmaps/Security/" + std::to_string(number) + ".png");
    return file ? QPixmap(QString::fromStdString(file->string())) : QPixmap();
}

QFont Large(int pixels)
{
    QFont font(QStringLiteral("Trebuchet MS"));
    font.setPixelSize(pixels);
    font.setStyleStrategy(QFont::PreferAntialias);
    return font;
}

constexpr QRgb s_linkColor = 0xff2118d5;

// One of the three essentials, which opens and closes
class Essential final : public QWidget {
    Q_OBJECT
public:
    Essential(QString name, int picture)
        : m_name(std::move(name))
        , m_picture(Import(picture))
        , m_button(new QPushButton(this))
    {
        m_button->setAutoDefault(false);
        connect(m_button, &QPushButton::clicked, this, [this] {
            if (m_action)
                m_action();
        });
        setMouseTracking(true);
        Set(State::Looking, {}, {}, {});
    }
    void Set(State state, QString const& text, QString const& button, std::function<void()> action)
    {
        bool const isNew = m_state == State::Looking;
        m_state = state;
        m_text = text;
        m_action = std::move(action);
        m_button->setText(button);
        // What is as it should be needs no words.
        if (isNew)
            m_isOpen = state != State::On && state != State::Looking;
        Fit();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        struct Look {
            QRgb border, from, middle, to, name, body, state;
            int light;
        };
        static constexpr Look good { 0xffbdcaea, 0xffc7d9ff, 0xffd7e4ff, 0xffebf0ff, 0xff30486e, 0xfff3f7ff, 0xff207810, 108 };
        static constexpr Look check { 0xffe7c597, 0xfff2cb27, 0xfff7dc74, 0xfffdf0ce, 0xff705c33, 0xfffff5e3, 0xff705c33, 107 };
        static constexpr Look bad { 0xffe7c597, 0xffd04716, 0xffe48e6b, 0xfffae2d0, 0xffffffff, 0xfffff5e3, 0xffb5411a, 106 };
        auto const& look = m_state == State::On || m_state == State::Looking ? good : m_state == State::Check ? check : bad;
        QPainter painter(this);
        QPainterPath shape;
        shape.addRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 4, 4);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.fillPath(shape, QColor(look.body));
        painter.save();
        painter.setClipPath(shape);
        QLinearGradient head(0, 0, width(), 0);
        head.setColorAt(0, QColor(look.from));
        head.setColorAt(0.47, QColor(look.middle));
        head.setColorAt(1, QColor(look.to));
        painter.fillRect(0, 0, width(), s_head, head);
        painter.restore();
        painter.setPen(QColor(look.border));
        painter.drawPath(shape);
        painter.setRenderHint(QPainter::Antialiasing, false);
        if (m_isOpen)
            painter.drawLine(0, s_head, width() - 1, s_head);

        painter.drawPixmap(8, 5, m_picture);
        painter.setFont(Large(19));
        painter.setPen(QColor(look.name));
        painter.drawText(QRect(40, 0, 250, s_head - 1), Qt::AlignVCenter | Qt::AlignLeft, m_name);
        auto const state = m_state == State::Looking ? QString() : m_state == State::On ? tr("ON") : m_state == State::Check ? tr("CHECK SETTINGS") : m_state == State::Off ? tr("OFF") : tr("NOT FOUND");
        painter.setPen(QColor(look.state));
        painter.drawText(QRect(0, 0, width() - 40, s_head - 1), Qt::AlignVCenter | Qt::AlignRight, state);
        if (!state.isEmpty())
            painter.drawPixmap(width() - 40 - painter.fontMetrics().horizontalAdvance(state) - 26, 7, Import(look.light));
        painter.fillRect(width() - 32, 11, 1, 15, QColor(look.border));
        painter.drawPixmap(width() - 24, 11, Import(m_isOpen ? 102 : 101));
        if (!m_isOpen)
            return;
        painter.setFont(font());
        painter.setPen(Qt::black);
        painter.drawText(TextArea(), Qt::AlignTop | Qt::AlignLeft | Qt::TextWordWrap, m_text);
    }
    void resizeEvent(QResizeEvent*) override { Fit(); }
    void mouseMoveEvent(QMouseEvent* event) override { setCursor(event->position().y() < s_head ? Qt::PointingHandCursor : Qt::ArrowCursor); }
    void mouseReleaseEvent(QMouseEvent* event) override
    {
        if (event->button() != Qt::LeftButton || event->position().y() >= s_head)
            return;
        m_isOpen = !m_isOpen;
        Fit();
    }

private:
    static constexpr int s_head = 37;
    QRect TextArea() const
    {
        QRect const all(12, s_head + 6, width() - 24, 1000);
        return fontMetrics().boundingRect(all, Qt::AlignTop | Qt::AlignLeft | Qt::TextWordWrap, m_text);
    }
    void Fit()
    {
        bool const hasButton = !m_button->text().isEmpty();
        int height = s_head + 1;
        if (m_isOpen)
            height = TextArea().bottom() + (hasButton ? 42 : 12);
        m_button->setVisible(m_isOpen && hasButton);
        int const wide = std::max(75, m_button->fontMetrics().horizontalAdvance(m_button->text()) + 18);
        m_button->setGeometry(width() - wide - 11, height - 30, wide, 23);
        setFixedHeight(height);
        update();
        updateGeometry();
    }
    QString m_name;
    QPixmap m_picture;
    QPushButton* m_button;
    QString m_text;
    std::function<void()> m_action;
    State m_state { State::Looking };
    bool m_isOpen { false };
};

class Link final : public QLabel {
    Q_OBJECT
public:
    Link(QString const& text, std::function<void()> action, QWidget* parent)
        : QLabel(text, parent)
        , m_action(std::move(action))
    {
        setCursor(Qt::PointingHandCursor);
        setWordWrap(true);
        setForegroundRole(QPalette::Link);
        auto colors = palette();
        colors.setColor(QPalette::Link, QColor(s_linkColor));
        setPalette(colors);
    }

protected:
    void Underline(bool is)
    {
        auto underlined = font();
        underlined.setUnderline(is);
        setFont(underlined);
    }
    void enterEvent(QEnterEvent*) override { Underline(true); }
    void leaveEvent(QEvent*) override { Underline(false); }
    void mouseReleaseEvent(QMouseEvent* event) override
    {
        if (event->button() == Qt::LeftButton && rect().contains(event->position().toPoint()))
            m_action();
    }

private:
    std::function<void()> m_action;
};

std::function<void()> Run(QStringList const& command)
{
    return [command] {
        auto words = command;
        words.first().prepend(QCoreApplication::applicationDirPath() + QLatin1Char('/'));
        Launcher::Run(words);
    };
}

class SecurityWindow final : public QWidget {
    Q_OBJECT
public:
    SecurityWindow()
        : m_area(new QScrollArea(this))
        , m_page(new QWidget)
        , m_firewall(new Essential(tr("Firewall"), 103))
        , m_updates(new Essential(tr("Software Updates"), 104))
        , m_viruses(new Essential(tr("Virus Protection"), 105))
    {
        setAttribute(Qt::WA_DeleteOnClose);
        setWindowTitle(tr("Windows Security Center"));
        setWindowIcon(QIcon::fromTheme(QStringLiteral("security-center")));
        setMinimumSize(640, 400);
        resize(742, 569);
        // Links at the left
        int y = 0;
        for (auto const& [text, action] : { std::pair { tr("Check for the latest updates"), Run({ QStringLiteral("PackageManager") }) }, { tr("Look at the messages of the system"), Run({ QStringLiteral("Console"), QStringLiteral("events") }) }, { tr("Look at the services that are running"), Run({ QStringLiteral("Console"), QStringLiteral("services") }) }, { tr("Check again"), std::function<void()>([this] { Refresh(); }) } }) {
            auto* link = new Link(text, action, this);
            link->setGeometry(37, s_band + 71 + y, 165, 28);
            link->setAlignment(Qt::AlignTop | Qt::AlignLeft);
            m_links << link;
            y += link->fontMetrics().boundingRect(QRect(0, 0, 165, 100), Qt::TextWordWrap, text).height() + 13;
        }
        m_resources = 60 + y;

        auto* column = new QVBoxLayout(m_page);
        column->setContentsMargins(10, 18, 11, 14);
        column->setSpacing(0);
        auto* title = new QLabel(tr("Security essentials"));
        title->setFont(Large(17));
        auto dark = title->palette();
        dark.setColor(QPalette::WindowText, QColor(0x1f3864));
        title->setPalette(dark);
        column->addWidget(title);
        auto* text = new QLabel(tr("Security Center helps you manage the security of this computer. To help protect it, make sure the three security essentials are marked ON. If they are not, follow the recommendations. To return to the Security Center later, open Control Panel."));
        text->setWordWrap(true);
        text->setPalette(dark);
        column->addWidget(text);
        column->addSpacing(20);
        for (auto* essential : { m_firewall, m_updates, m_viruses }) {
            column->addWidget(essential);
            column->addSpacing(8);
        }
        column->addSpacing(8);
        auto* manage = new QLabel(tr("Manage security settings for:"));
        manage->setFont(Large(17));
        manage->setPalette(dark);
        column->addWidget(manage);
        column->addSpacing(12);
        auto* row = new QHBoxLayout;
        for (auto const& [icon, name, command] : { std::tuple { "windows-firewall", tr("Firewall"), QStringList {} }, { "system-software-update", tr("Software Updates"), QStringList { QStringLiteral("PackageManager") } }, { "system-users", tr("User Accounts"), QStringList { QStringLiteral("Applets"), QStringLiteral("users") } } }) {
            auto* picture = new QLabel;
            picture->setPixmap(QIcon::fromTheme(QLatin1String(icon), QIcon::fromTheme(QStringLiteral("preferences-system"))).pixmap(32, 32));
            auto* link = new Link(name, command.isEmpty() ? std::function<void()>([this] { SetUpFirewall(); }) : Run(command), nullptr);
            auto bold = link->font();
            bold.setBold(true);
            link->setFont(bold);
            row->addWidget(picture);
            row->addWidget(link, 1);
        }
        column->addLayout(row);
        column->addStretch(1);
        auto white = m_page->palette();
        white.setColor(QPalette::Window, Qt::white);
        m_page->setPalette(white);
        m_page->setAutoFillBackground(true);
        m_area->setWidget(m_page);
        m_area->setWidgetResizable(true);
        m_area->setFrameStyle(QFrame::NoFrame);
        m_area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        Refresh();
    }

protected:
    void resizeEvent(QResizeEvent*) override { m_area->setGeometry(s_side, s_band, width() - s_side, height() - s_band - s_foot); }
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        QLinearGradient band(0, 0, 0, s_band - 4);
        band.setColorAt(0, QColor(0x0044d0));
        band.setColorAt(1, QColor(0x3265fe));
        painter.fillRect(0, 0, width(), s_band - 4, band);
        painter.fillRect(0, s_band - 4, width(), 4, QColor(0x75a2ff));
        painter.fillRect(0, s_band, s_side, height() - s_band - s_foot, QColor(0xeff3fe));
        painter.fillRect(0, height() - s_foot, width(), s_foot, QColor(0x0342c6));
        painter.setPen(Qt::white);
        painter.setFont(Large(25));
        auto const title = tr("Security Center");
        painter.drawText(QRect(0, 6, width() - 14, 32), Qt::AlignRight | Qt::AlignVCenter, title);
        painter.drawPixmap(width() - 14 - painter.fontMetrics().horizontalAdvance(title) - 36, 6, Import(109));
        painter.setFont(Large(15));
        painter.drawText(QRect(0, 38, width() - 14, 22), Qt::AlignRight | Qt::AlignVCenter, tr("Help protect your PC"));
        painter.setFont(font());
        painter.drawText(QRect(9, height() - s_foot, width() - 18, s_foot - 2), Qt::AlignLeft | Qt::AlignVCenter, tr("Everything here is looked up on this computer. Nothing is sent anywhere."));

        // The box around the links
        QRectF const box(16.5, s_band + 24.5, 203, m_resources);
        painter.setRenderHint(QPainter::Antialiasing);
        QPainterPath shape;
        shape.addRoundedRect(box, 6, 6);
        painter.fillPath(shape, Qt::white);
        painter.save();
        painter.setClipPath(shape);
        QLinearGradient head(16, 0, 220, 0);
        head.setColorAt(0, QColor(0xb8ccfb));
        head.setColorAt(1, QColor(0xe4ecff));
        painter.fillRect(QRectF(16, s_band + 24, 204, 21), head);
        painter.restore();
        painter.setPen(QColor(0x799eda));
        painter.drawPath(shape);
        painter.setRenderHint(QPainter::Antialiasing, false);
        painter.drawLine(17, s_band + 45, 219, s_band + 45);
        painter.drawPixmap(12, s_band + 20, Import(100));
        QFont verdana(QStringLiteral("Verdana"));
        verdana.setPixelSize(13);
        verdana.setBold(true);
        painter.setFont(verdana);
        painter.setPen(QColor(0x7d808a));
        painter.drawText(QRect(52, s_band + 24, 150, 21), Qt::AlignLeft | Qt::AlignVCenter, tr("Resources"));
        for (auto const* link : m_links)
            painter.fillRect(28, link->y() + 6, 3, 3, QColor(0x2f4f9f));
    }

private:
    static constexpr int s_band = 68;
    static constexpr int s_side = 230;
    static constexpr int s_foot = 24;

    void Refresh()
    {
        QThreadPool::globalInstance()->start([that = QPointer(this)] {
            auto const found = Look();
            QMetaObject::invokeMethod(qApp, [that, found] {
                if (that)
                    that->Show(found);
            });
        });
    }
    void Show(Findings const& found)
    {
        m_found = found;
        m_firewall->Set(found.firewall, found.firewall == State::On ? tr("A firewall is running. It helps protect your computer by preventing unauthorized users from gaining access to it through the Internet or a network.") : found.firewall == State::Off ? found.issue.text : tr("No firewall was found on this computer. A firewall such as ufw or firewalld helps protect it from others in the network."),
            found.firewall == State::On ? QString() : found.firewall == State::Off ? tr("&Turn on now") : tr("Get a firewall..."), [this] { SetUpFirewall(); });
        m_updates->Set(found.updates, found.updates == State::On ? tr("The package manager knows of no updates. It only looks for new ones when you ask it to.") : tr("%n program(s) can be updated. Updates often close holes that attackers could use.", nullptr, found.count),
            tr("&View updates"), Run({ QStringLiteral("PackageManager") }));
        m_viruses->Set(found.viruses, found.viruses == State::On ? tr("ClamAV is running on this computer.") : found.viruses == State::Off ? tr("ClamAV is installed on this computer, but doesn't run in the background. That is only needed for files that others share with Windows.") : tr("No antivirus software was found on this computer. It is rarely needed here, except for files that you share with Windows."),
            found.viruses == State::Missing ? tr("Get ClamAV...") : QString(), Run({ QStringLiteral("PackageManager") }));
    }
    void SetUpFirewall()
    {
        for (auto const* program : { "firewall-config", "gufw" }) {
            if (HasProgram(program)) {
                Launcher::Run({ QLatin1String(program) });
                return;
            }
        }
        if (m_found.firewall == State::Off)
            IssueWatcher::Solve(m_found.issue);
        else
            Run({ QStringLiteral("PackageManager") })();
    }

    QScrollArea* m_area;
    QWidget* m_page;
    Essential* m_firewall;
    Essential* m_updates;
    Essential* m_viruses;
    QList<QLabel*> m_links;
    int m_resources { 0 };
    Findings m_found;
};

}

void ShowSecurityCenter() { (new SecurityWindow)->show(); }

}

#include "SecurityCenter.moc"
