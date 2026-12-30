// SPDX-License-Identifier: BSD-2-Clause
#include "WirelessFlyout.h"

#include "Look.h"
#include "NetworkAgent.h"

#include <LibVitreExplorer/VistaViews.h>
#include <LibVitreShell/Launcher.h>

#include <QCheckBox>
#include <QCoreApplication>
#include <QDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPainter>
#include <QPointer>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QTimer>

namespace Vitre {

static QColor ContentColor() { return HasVistaLook() ? QColor(Qt::white) : ToQColor(ThemeWatcher::Instance().Current()[ColorRole::Window]); }
static QColor TextColor() { return ToQColor(ThemeWatcher::Instance().Current()[ColorRole::WindowText]); }

// As VAN.dll and a picture of it have them
static constexpr QSize s_size(264, 380);
static constexpr int s_head = 74;
static constexpr int s_links = 41;
static constexpr int s_adapter = 32; // "Wireless Network Connection", with the line above
static constexpr int s_row = 30;

// Its whole output, once it has ended, and whether it worked
static void Run(QObject* context, QStringList const& command, QByteArray const& input, std::function<void(bool, QString const&)> then)
{
    auto* program = new QProcess(context);
    auto environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("LC_ALL"), QStringLiteral("C.UTF-8"));
    program->setProcessEnvironment(environment);
    program->setProcessChannelMode(QProcess::MergedChannels);
    QObject::connect(program, &QProcess::finished, context, [program, then](int code) {
        program->deleteLater();
        then(code == 0, QString::fromUtf8(program->readAll()));
    });
    QObject::connect(program, &QProcess::errorOccurred, context, [program, then](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart)
            return;
        program->deleteLater();
        then(false, program->errorString());
    });
    program->start(command.first(), command.mid(1));
    program->write(input);
    program->closeWriteChannel();
}

// "Connect to a Network": it waits, and asks for what it needs to know.
class ConnectDialog final : public QDialog {
    Q_DECLARE_TR_FUNCTIONS(Vitre::WirelessFlyout)
public:
    ConnectDialog(WirelessNetwork network, bool isAutomatic)
        : m_network(std::move(network))
        , m_isAutomatic(isAutomatic)
        , m_heading(new QLabel(this))
        , m_label(new QLabel(this))
        , m_field(new QLineEdit(this))
        , m_hide(new QCheckBox(tr("&Hide characters"), this))
        , m_progress(new QProgressBar(this))
        , m_ok(new QPushButton(tr("OK"), this))
    {
        setAttribute(Qt::WA_DeleteOnClose);
        setWindowTitle(tr("Connect to a Network"));
        setWindowIcon(QIcon::fromTheme(QStringLiteral("network-wireless")));
        setFixedSize(406, 168);
        setAutoFillBackground(true);
        MarkAsDialog(*this);
        auto large = font();
        large.setPixelSize(16);
        m_heading->setFont(large);
        auto colors = m_heading->palette();
        colors.setColor(QPalette::WindowText, QColor(0, 51, 153));
        m_heading->setPalette(colors);
        m_heading->setTextFormat(Qt::PlainText);
        m_heading->setGeometry(18, 14, 370, 24);
        m_label->setGeometry(18, 57, 92, 20);
        m_field->setGeometry(112, 55, 274, 23);
        m_label->setBuddy(m_field);
        m_hide->setGeometry(112, 84, 200, 20);
        m_progress->setRange(0, 0);
        m_progress->setTextVisible(false);
        m_progress->setGeometry(18, 58, 368, 15);
        auto* cancel = new QPushButton(tr("Cancel"), this);
        m_ok->setGeometry(230, 132, 75, 23);
        cancel->setGeometry(313, 132, 75, 23);
        m_ok->setDefault(true);
        connect(m_ok, &QPushButton::clicked, this, &ConnectDialog::Answer);
        connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
        connect(m_field, &QLineEdit::textChanged, this, [this](QString const& text) { m_ok->setEnabled(m_isForName ? !text.isEmpty() : text.size() >= 5); });
        connect(m_hide, &QCheckBox::toggled, this, [this](bool isOn) { m_field->setEchoMode(isOn ? QLineEdit::Password : QLineEdit::Normal); });
        connect(&NetworkAgent::Instance(), &NetworkAgent::WrongKey, this, &ConnectDialog::Refuse);
        m_isHidden = m_network.name.isEmpty();
        if (m_isHidden)
            AskForName();
        else
            TryKnown();
    }

    ~ConnectDialog() override
    {
        if (!m_expected.isEmpty())
            NetworkAgent::Instance().Forget(m_expected);
    }

protected:
    void done(int result) override
    {
        // Its programs end with it, and must not call it any more.
        for (auto* program : findChildren<QProcess*>())
            program->disconnect(this);
        if (result != Accepted && m_progress->isVisible() && !m_expected.isEmpty())
            QProcess::startDetached(QStringLiteral("nmcli"), { QStringLiteral("connection"), QStringLiteral("down"), QStringLiteral("id"), m_expected });
        QDialog::done(result);
    }

private:
    void Wait()
    {
        m_heading->setText(m_heading->fontMetrics().elidedText(tr("Connecting to %1").arg(m_network.name), Qt::ElideRight, m_heading->width()));
        for (auto* widget : QList<QWidget*> { m_label, m_field, m_hide, m_ok })
            widget->hide();
        m_progress->show();
    }
    void Ask(QString const& heading, QString const& label, bool isForName)
    {
        m_isForName = isForName;
        m_heading->setText(heading);
        m_label->setText(label);
        m_progress->hide();
        for (auto* widget : QList<QWidget*> { m_label, m_field, m_ok })
            widget->show();
        m_hide->setVisible(!isForName);
        m_field->setEchoMode(!isForName && m_hide->isChecked() ? QLineEdit::Password : QLineEdit::Normal);
        m_field->clear();
        m_ok->setEnabled(false);
        m_field->setFocus();
    }
    void AskForName() { Ask(tr("Type the name (SSID) for the network"), tr("&Name:"), true); }
    void AskForKey(bool wasWrong) { Ask(wasWrong ? tr("The network security key isn't correct") : tr("Type the network security key"), tr("&Security key:"), false); }
    void Answer()
    {
        auto const text = m_field->text();
        if (m_isForName) {
            m_network.name = text;
            TryKnown();
        } else {
            Join(text);
        }
    }
    // One that was used before knows its password.
    void TryKnown()
    {
        Wait();
        Expect();
        Run(this, { QStringLiteral("nmcli"), QStringLiteral("connection"), QStringLiteral("up"), QStringLiteral("id"), m_network.name }, {}, [this](bool works, QString const&) {
            if (works)
                Finish();
            else if (m_network.isSecured)
                AskForKey(false);
            else
                Join({});
        });
    }
    void Join(QString const& key)
    {
        Wait();
        m_isTrying = !key.isEmpty();
        // Through its input, as everybody can see the arguments of a program
        Run(this, NetworkAgent::JoinCommand(m_network.name, m_isHidden), key.isEmpty() ? QByteArray() : key.toUtf8() + '\n', [this, key](bool works, QString const& output) {
            m_isTrying = false;
            if (works) {
                Finish();
                return;
            }
            if (!key.isEmpty() && (output.contains(QLatin1String("Secrets")) || output.contains(QLatin1String("password")) || output.contains(QLatin1String("psk")))) {
                AskForKey(true);
                return;
            }
            QMessageBox::warning(this, windowTitle(), tr("Windows was unable to connect to %1.").arg(m_network.name) + QStringLiteral("\n\n") + output.trimmed().section(QLatin1Char('\n'), -1));
            reject();
        });
    }
    void Finish()
    {
        Run(this, { QStringLiteral("nmcli"), QStringLiteral("connection"), QStringLiteral("modify"), QStringLiteral("id"), m_network.name, QStringLiteral("connection.autoconnect"), m_isAutomatic ? QStringLiteral("yes") : QStringLiteral("no") }, {}, [this](bool, QString const&) { accept(); });
    }

    void Refuse()
    {
        if (!std::exchange(m_isTrying, false))
            return;
        for (auto* program : findChildren<QProcess*>()) {
            program->disconnect(this);
            program->kill();
            program->deleteLater();
        }
        QProcess::startDetached(QStringLiteral("nmcli"), { QStringLiteral("connection"), QStringLiteral("down"), QStringLiteral("id"), m_network.name });
        AskForKey(true);
    }
    // NetworkManager is not to ask for the key as well.
    void Expect()
    {
        if (!m_expected.isEmpty())
            NetworkAgent::Instance().Forget(m_expected);
        m_expected = m_network.name;
        NetworkAgent::Instance().Expect(m_expected);
    }

    WirelessNetwork m_network;
    QString m_expected;
    bool m_isAutomatic;
    bool m_isHidden { false };
    bool m_isTrying { false }; // a key
    bool m_isForName { false };
    QLabel* m_heading;
    QLabel* m_label;
    QLineEdit* m_field;
    QCheckBox* m_hide;
    QProgressBar* m_progress;
    QPushButton* m_ok;
};

// The networks, of which the chosen one is larger
class WirelessFlyout::List final : public QWidget {
    Q_DECLARE_TR_FUNCTIONS(Vitre::WirelessFlyout)
public:
    std::function<void(WirelessNetwork const&, bool)> connects;
    std::function<void(WirelessNetwork const&)> disconnects;
    std::function<void()> turnsOn;

    List()
        : m_automatic(new QCheckBox(tr("Connect automatically"), this))
        , m_button(new QPushButton(this))
    {
        setMouseTracking(true);
        setFocusPolicy(Qt::StrongFocus);
        setAccessibleName(tr("Available Network List"));
        m_automatic->hide();
        m_automatic->setChecked(true);
        m_button->hide();
        m_button->setAutoDefault(true);
        connect(m_button, &QPushButton::clicked, this, [this] {
            if (m_isOff) {
                turnsOn();
                return;
            }
            auto const network = m_networks.value(m_chosen);
            network.isCurrent ? disconnects(network) : connects(network, m_automatic->isChecked());
        });
    }
    void Set(QList<WirelessNetwork> const& networks, bool isOff, bool isLocked)
    {
        // The same one stays open.
        auto const before = m_networks.value(m_chosen);
        bool const hadChosen = m_chosen >= 0 && m_chosen < m_networks.size();
        m_networks = networks;
        m_isOff = isOff;
        m_isLocked = isLocked;
        m_chosen = -1;
        for (int i = 0; i < networks.size() && hadChosen; ++i) {
            if (networks[i].name == before.name && networks[i].isCurrent == before.isCurrent)
                m_chosen = i;
        }
        Arrange();
    }
    void Forget()
    {
        m_chosen = -1;
        m_automatic->setChecked(true);
        Arrange();
    }

protected:
    void resizeEvent(QResizeEvent*) override { Arrange(); }
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.fillRect(0, 0, width(), 1, QColor(204, 217, 234));
        QRect const adapter(0, 1, width(), s_adapter - 1);
        if (m_hovered == -2)
            DrawVistaSelection(painter, adapter, false, true, true);
        painter.setPen(QColor(87, 87, 87));
        painter.drawText(adapter.adjusted(10, 0, -30, 0), Qt::AlignVCenter | Qt::AlignLeft, tr("Wireless Network Connection"));
        // Of a list that is open, the arrow points up.
        QPoint const middle(width() - 17, 1 + 16);
        for (int row = 0; row < 4; ++row)
            painter.fillRect(middle.x() - row, middle.y() - 2 + (m_isFolded ? 3 - row : row), 2 * row + 1, 1, QColor(30, 57, 91));
        if (m_isFolded)
            return;
        if (m_isOff) {
            painter.setPen(Qt::black);
            painter.drawText(QRect(10, s_adapter + 6, width() - 20, 34), Qt::AlignTop | Qt::AlignLeft | Qt::TextWordWrap, m_isLocked ? tr("The wireless switch of this computer is off.") : tr("Wireless networking is turned off."));
            return;
        }
        for (int i = 0; i < m_networks.size(); ++i) {
            auto const& network = m_networks[i];
            auto const area = RowArea(i);
            if (i == m_chosen || i == m_hovered)
                DrawVistaSelection(painter, area, i == m_chosen, i == m_hovered, true);
            int const bars = network.signal <= 0 ? 0 : std::min(5, (network.signal + 19) / 20);
            auto const name = QStringLiteral("vitre32-wireless-%1%2").arg(network.isSecured ? QString() : QStringLiteral("open-")).arg(bars);
            QRect const picture(width() - 10 - 24, area.y() + 3, 24, 24);
            if (QIcon::hasThemeIcon(name))
                QIcon::fromTheme(name).paint(&painter, picture);
            else
                DrawBars(painter, picture, bars, !network.isSecured);
            int right = picture.x() - 6;
            auto shown = font();
            if (network.isCurrent) {
                painter.setPen(Qt::black);
                auto const state = tr("Connected");
                painter.drawText(QRect(10, area.y(), right - 10, s_row), Qt::AlignVCenter | Qt::AlignRight, state);
                right -= painter.fontMetrics().horizontalAdvance(state) + 8;
                shown.setBold(true);
            }
            painter.setFont(shown);
            painter.setPen(QColor(0, 102, 204));
            painter.drawText(QRect(10, area.y(), right - 10, s_row), Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine, painter.fontMetrics().elidedText(network.name.isEmpty() ? tr("Other Network") : network.name, Qt::ElideRight, right - 10));
            painter.setFont(font());
            if (i == m_chosen && !network.isSecured && !network.isCurrent) {
                QRect const warning(8, area.y() + s_row + 3, width() - 18, s_warning);
                painter.setPen(QColor(204, 217, 234));
                painter.drawRect(warning.adjusted(0, 0, -1, -1));
                QIcon::fromTheme(QStringLiteral("vitre32-wireless-warning"), QIcon::fromTheme(QStringLiteral("dialog-warning"))).paint(&painter, warning.x() + 4, warning.y() + 5, 16, 16);
                painter.setPen(Qt::black);
                painter.drawText(warning.adjusted(24, 4, -3, -3), Qt::AlignTop | Qt::AlignLeft | Qt::TextWordWrap, tr("Information sent over this network might be visible to others."));
            }
        }
    }
    void mouseMoveEvent(QMouseEvent* event) override { Hover(At(event->position().toPoint())); }
    void leaveEvent(QEvent*) override { Hover(-1); }
    void mousePressEvent(QMouseEvent* event) override
    {
        int const row = At(event->position().toPoint());
        if (row == -2) {
            m_isFolded = !m_isFolded;
            Arrange();
        } else if (row >= 0) {
            Choose(row == m_chosen ? -1 : row);
        }
    }
    void mouseDoubleClickEvent(QMouseEvent* event) override
    {
        if (int const row = At(event->position().toPoint()); row >= 0 && !m_networks[row].isCurrent)
            connects(m_networks[row], m_automatic->isChecked());
        else
            mousePressEvent(event);
    }
    void keyPressEvent(QKeyEvent* event) override
    {
        int const last = int(m_networks.size()) - 1;
        if (event->key() == Qt::Key_Down && !m_isFolded)
            Choose(std::min(last, m_chosen + 1));
        else if (event->key() == Qt::Key_Up && !m_isFolded)
            Choose(std::max(0, m_chosen - 1));
        else if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && m_button->isVisible())
            m_button->click();
        else
            QWidget::keyPressEvent(event);
    }

private:
    static constexpr int s_warning = 37;
    // What opens below the name of one
    int Opened(int row) const { return row != m_chosen ? 0 : 3 + 23 + 6 + (m_networks[row].isSecured || m_networks[row].isCurrent ? 0 : s_warning + 6); }
    QRect RowArea(int row) const
    {
        int y = s_adapter;
        for (int i = 0; i < row; ++i)
            y += s_row + Opened(i);
        return { 0, y, width(), s_row + Opened(row) };
    }
    int At(QPoint point) const // -2 for the adapter, -1 for nothing
    {
        if (point.y() < s_adapter)
            return -2;
        for (int i = 0; i < m_networks.size() && !m_isFolded && !m_isOff; ++i) {
            if (auto const area = RowArea(i); point.y() >= area.y() && point.y() < area.y() + s_row)
                return i;
        }
        return -1;
    }
    void Hover(int row)
    {
        if (std::exchange(m_hovered, row) != row)
            update();
    }
    void Choose(int row)
    {
        m_chosen = row;
        Arrange();
        if (row >= 0) {
            if (auto* area = qobject_cast<QScrollArea*>(parentWidget() ? parentWidget()->parentWidget() : nullptr))
                area->ensureVisible(0, RowArea(row).bottom(), 0, 0);
        }
    }
    void Arrange()
    {
        bool const isOpen = !m_isFolded && !m_isOff && m_chosen >= 0 && m_chosen < m_networks.size();
        m_button->setVisible(isOpen || (m_isOff && !m_isLocked && !m_isFolded));
        m_automatic->setVisible(isOpen && !m_networks[m_chosen].isCurrent);
        int height = s_adapter;
        if (m_isOff && !m_isFolded) {
            m_button->setText(tr("&Turn on"));
            m_button->setGeometry(width() - 10 - 75, s_adapter + 44, 75, 23);
            height += 74;
        } else if (!m_isFolded && !m_networks.isEmpty()) {
            height = RowArea(int(m_networks.size()) - 1).bottom() + 1;
        }
        if (isOpen) {
            m_button->setText(m_networks[m_chosen].isCurrent ? tr("&Disconnect") : tr("&Connect"));
            int const wide = std::max(75, m_button->fontMetrics().horizontalAdvance(m_button->text()) + 24);
            int const bottom = RowArea(m_chosen).bottom() + 1 - 6;
            m_button->setGeometry(width() - 10 - wide, bottom - 23, wide, 23);
            m_automatic->setGeometry(9, bottom - 21, width() - 30 - wide, 18);
        }
        setFixedHeight(height);
        update();
    }
    // Only for an import that is older than these pictures, and without one
    static void DrawBars(QPainter& painter, QRect const& area, int bars, bool isOpen)
    {
        for (int i = 0; i < 5; ++i) {
            QRect const bar(area.x() + 2 + i * 4, area.y() + 16 - i * 3, 3, 5 + i * 3);
            painter.fillRect(bar, i < bars ? QColor(45, 143, 78) : QColor(196, 196, 196));
        }
        if (isOpen)
            QIcon::fromTheme(QStringLiteral("dialog-warning")).paint(&painter, area.x() - 2, area.y(), 12, 12);
    }

    QList<WirelessNetwork> m_networks;
    int m_chosen { -1 };
    int m_hovered { -1 };
    bool m_isFolded { false };
    bool m_isOff { false };
    bool m_isLocked { false }; // with a switch on the case
    QCheckBox* m_automatic;
    QPushButton* m_button;
};

class WirelessFlyout::RefreshButton final : public QWidget {
public:
    std::function<void()> act;
    explicit RefreshButton(QWidget* parent)
        : QWidget(parent)
    {
        setFixedSize(20, 20);
        setAttribute(Qt::WA_Hover);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        if (underMouse())
            DrawVistaSelection(painter, rect(), false, true, true);
        QIcon::fromTheme(QStringLiteral("vitre32-wireless-refresh"), QIcon::fromTheme(QStringLiteral("view-refresh"))).paint(&painter, 2, 2, 16, 16);
    }
    void mousePressEvent(QMouseEvent*) override { act(); }
};

WirelessFlyout::WirelessFlyout(QWidget* parent)
    : GlassPopup(parent, Qt::Popup, GlassKind::Window, 8)
    , m_list(new List)
    , m_area(new QScrollArea(this))
    , m_refresh(new RefreshButton(this))
    , m_center(new GlassLink(tr("Open Network and Sharing Center"), this))
{
    SetContentSize(s_size);
    m_area->setFrameStyle(QFrame::NoFrame);
    m_area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_area->setWidgetResizable(true);
    m_area->setWidget(m_list);
    m_area->viewport()->setAutoFillBackground(false);
    m_list->setAutoFillBackground(false);
    m_refresh->setAccessibleName(tr("Refresh"));
    m_refresh->setToolTip(tr("Refresh"));
    m_refresh->act = [this] { Search(true); };
    connect(m_center, &GlassLink::Clicked, this, [this] {
        close();
        Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/FileManager"), QStringLiteral("control:/NetworkCenter") });
    });
    m_list->connects = [this](WirelessNetwork const& network, bool isAutomatic) { Connect(network, isAutomatic); };
    m_list->disconnects = [this](WirelessNetwork const& network) { Disconnect(network); };
    // The adapter needs a moment before it hears anything.
    m_list->turnsOn = [this] { Run(this, { QStringLiteral("sh"), QStringLiteral("-c"), QStringLiteral("nmcli radio wifi on && sleep 3") }, {}, [this](bool, QString const&) { Search(true); }); };
}

void WirelessFlyout::Show(Contents const& contents, QWidget& icon)
{
    m_contents = contents;
    m_list->Forget();
    Search(false);
    ShowInCorner(icon);
    m_list->setFocus();
}

void WirelessFlyout::showEvent(QShowEvent* event)
{
    auto const content = ContentArea();
    m_area->setGeometry(content.x(), content.y() + s_head, content.width(), content.height() - s_head - s_links);
    m_refresh->move(content.right() + 1 - 3 - m_refresh->width(), content.y() + 2);
    m_center->move(content.x() + (content.width() - m_center->width()) / 2, content.bottom() + 1 - (s_links + m_center->height()) / 2);
    GlassPopup::showEvent(event);
}

// First what is known already, and then what can be heard now, which takes seconds
void WirelessFlyout::Search(bool again)
{
    int const search = ++m_search;
    Run(this, { QStringLiteral("sh"), QStringLiteral("-c"), QStringLiteral("nmcli radio wifi-hw; nmcli radio wifi; exec nmcli -t -f IN-USE,SIGNAL,SECURITY,SSID device wifi list --rescan ") + (again ? QStringLiteral("yes") : QStringLiteral("no")) }, {}, [this, search, again](bool works, QString const& output) {
        if (search != m_search)
            return;
        bool const isLocked = output.startsWith(QLatin1String("disabled"));
        bool const isOff = isLocked || output.section(QLatin1Char('\n'), 1, 1) == QLatin1String("disabled");
        // It refuses to search again right after the last time.
        if (works || isOff)
            m_list->Set(NetworkApplet::ParseNetworks(output.section(QLatin1Char('\n'), 2), true), isOff, isLocked);
        if (!again && !isOff && isVisible())
            Search(true);
    });
}

void WirelessFlyout::Connect(WirelessNetwork const& network, bool isAutomatic)
{
    close();
    AskToConnect(network, isAutomatic);
}

void WirelessFlyout::AskToConnect(WirelessNetwork const& network, bool isAutomatic) { (new ConnectDialog(network, isAutomatic))->show(); }

void WirelessFlyout::Disconnect(WirelessNetwork const& network)
{
    // It must not come back by itself at once, but the next time.
    Run(this, { QStringLiteral("nmcli"), QStringLiteral("connection"), QStringLiteral("down"), QStringLiteral("id"), network.name }, {}, [this](bool, QString const&) { Search(false); });
}

void WirelessFlyout::PaintContent(QPainter& painter, QRect const& content)
{
    painter.fillRect(content, ContentColor());
    DrawLinkArea(painter, content, s_links);
    painter.setPen(HasVistaLook() ? QColor(Qt::black) : TextColor());
    painter.drawText(content.adjusted(12, 9, -30, 0), Qt::AlignTop | Qt::AlignLeft, m_contents.title);
    m_contents.icon.paint(&painter, content.x() + 10, content.y() + 34, 32, 32);
    QRect const text(content.x() + 47, content.y() + 34, content.width() - 55, 32);
    if (m_contents.access.isEmpty()) {
        painter.drawText(text, Qt::AlignVCenter | Qt::AlignLeft | Qt::TextWordWrap, m_contents.name);
        return;
    }
    auto bold = font();
    bold.setBold(true);
    painter.setFont(bold);
    painter.drawText(text, Qt::AlignTop | Qt::AlignLeft, painter.fontMetrics().elidedText(m_contents.name, Qt::ElideRight, text.width()));
    painter.setFont(font());
    painter.drawText(text, Qt::AlignBottom | Qt::AlignLeft, m_contents.access);
}

}
