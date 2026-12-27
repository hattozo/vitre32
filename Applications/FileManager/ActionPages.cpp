// SPDX-License-Identifier: BSD-2-Clause
// The Action Center of Windows 7, and which icons are beside the clock
#include "SettingsPages.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreShell/Issues.h>
#include <LibVitreShell/Launcher.h>

#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusReply>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>

#include <algorithm>

namespace Vitre {

namespace {

// "Security" or "Maintenance", which opens and closes what is below
class Section final : public QAbstractButton {
public:
    Section(QString const& name, QWidget* parent)
        : QAbstractButton(parent)
    {
        setText(name);
        setAccessibleName(name);
        setCheckable(true);
        setCursor(Qt::PointingHandCursor);
        setAttribute(Qt::WA_Hover);
        resize(100, 28);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        auto large = font();
        large.setPixelSize(16);
        large.setUnderline(underMouse());
        painter.setFont(large);
        painter.setPen(QColor(0, 102, 204));
        painter.drawText(rect().adjusted(9, 0, -30, 0), Qt::AlignLeft | Qt::AlignVCenter, text());
        // A round button with an arrow
        painter.setRenderHint(QPainter::Antialiasing);
        QRectF const circle(width() - 26.5, height() / 2 - 8.5, 17, 17);
        QLinearGradient light(circle.topLeft(), circle.bottomLeft());
        light.setColorAt(0, Qt::white);
        light.setColorAt(1, underMouse() ? QColor(190, 220, 245) : QColor(222, 226, 232));
        painter.setBrush(light);
        painter.setPen(QColor(128, 138, 150));
        painter.drawEllipse(circle);
        painter.setPen(QPen(QColor(60, 72, 90), 1.6));
        double const step = isChecked() ? -2 : 2;
        auto const middle = circle.center();
        for (double const y : { -2.0, 2.0 }) {
            QPointF const tip = middle + QPointF(0, y + step);
            painter.drawPolyline(QPolygonF { { tip + QPointF(-3, -step), tip, tip + QPointF(3, -step) } });
        }
    }
};

class ActionPage final : public SettingsPage {
public:
    explicit ActionPage(QWidget* parent)
        : SettingsPage(parent)
        , m_watcher(new IssueWatcher(this))
    {
        AddTitle(tr("Review recent messages and resolve problems"), 23, 20);
        m_intro = AddText(tr("Looking for problems..."), 23, 44, 500);
        m_sections[0] = new Section(tr("Security"), this);
        m_sections[1] = new Section(tr("Maintenance"), this);
        for (auto* section : m_sections)
            connect(section, &QAbstractButton::toggled, this, [this] { Arrange(); });
        m_more = AddText(tr("If you don't see your problem listed, try one of these:"), 23, 0, 500);
        m_task = AddLink(tr("Task Manager"), 0, 0);
        connect(m_task, &QAbstractButton::clicked, this, [] { Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/SystemMonitor") }); });
        m_taskText = AddText(tr("See which programs are running and end those that hang"), 0, 0, 240);
        m_devices = AddLink(tr("Device Manager"), 0, 0);
        connect(m_devices, &QAbstractButton::clicked, this, [] { Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/DeviceManager") }); });
        m_devicesText = AddText(tr("Find hardware that does not work"), 0, 0, 240);
        connect(m_watcher, &IssueWatcher::Changed, this, &ActionPage::ShowIssues);
        m_watcher->Refresh();
    }

private:
    struct Message {
        Issue issue;
        QLabel* title;
        QLabel* text;
        QPushButton* solve;
        QAbstractButton* ignore;
        QRect area;
    };

    void ShowIssues()
    {
        for (auto const& message : std::as_const(m_messages)) {
            for (QWidget* widget : { static_cast<QWidget*>(message.title), static_cast<QWidget*>(message.text), static_cast<QWidget*>(message.solve), static_cast<QWidget*>(message.ignore) })
                widget->deleteLater();
        }
        m_messages.clear();
        for (auto const& issue : m_watcher->Issues()) {
            Message message { issue, new QLabel(issue.title, this), new QLabel(issue.text, this), new QPushButton(issue.button, this), AddLink(tr("Turn off messages about this"), 0, 0), {} };
            auto bold = font();
            bold.setBold(true);
            message.title->setFont(bold);
            message.text->setTextFormat(Qt::PlainText);
            message.text->setWordWrap(true);
            connect(message.solve, &QPushButton::clicked, this, [issue] { IssueWatcher::Solve(issue); });
            connect(message.ignore, &QAbstractButton::clicked, this, [this, issue] {
                IssueWatcher::Ignore(issue.id);
                m_watcher->Refresh();
            });
            m_messages << message;
        }
        m_intro->setText(m_messages.isEmpty() ? tr("No issues have been detected by Action Center.") : tr("Action Center has detected one or more issues for you to review."));
        Arrange();
        for (auto* child : findChildren<QWidget*>(Qt::FindDirectChildrenOnly))
            child->show();
        Arrange();
    }

    void Arrange()
    {
        int const left = 23;
        int const wide = width() - left - 26;
        int y = 78;
        for (int part = 0; part < 2; ++part) {
            m_sections[part]->setGeometry(left, y, wide, 28);
            y += 32;
            bool hasAny = false;
            for (auto& message : m_messages) {
                if (message.issue.isSecurity != (part == 0))
                    continue;
                hasAny = true;
                bool const isShown = !m_sections[part]->isChecked();
                for (QWidget* widget : { static_cast<QWidget*>(message.title), static_cast<QWidget*>(message.text), static_cast<QWidget*>(message.solve), static_cast<QWidget*>(message.ignore) })
                    widget->setVisible(isShown);
                message.area = {};
                if (!isShown)
                    continue;
                message.solve->adjustSize();
                int const button = std::max(98, message.solve->sizeHint().width() + 14);
                int const space = wide - 32 - button - 28;
                message.title->setGeometry(left + 32, y + 12, space, 17);
                int const high = message.text->heightForWidth(space);
                message.text->setGeometry(left + 32, y + 33, space, high);
                message.ignore->move(left + 32, y + 36 + high);
                message.area = QRect(left, y, wide, high + 66);
                message.solve->setGeometry(left + wide - 16 - button, y + 22, button, 23);
                y += message.area.height() + 7;
            }
            if (!hasAny)
                y += 2;
            y += 8;
        }
        m_more->setGeometry(left, y + 6, wide, 17);
        y += 38;
        int const half = wide / 2;
        m_icons = QRect(left + 12, y, half, 32);
        m_task->move(left + 56, y - 1);
        m_taskText->setGeometry(left + 56, y + 17, half - 66, 34);
        m_devices->move(left + half + 56, y - 1);
        m_devicesText->setGeometry(left + half + 56, y + 17, half - 60, 34);
        update();
    }
    void resizeEvent(QResizeEvent* event) override
    {
        SettingsPage::resizeEvent(event);
        Arrange();
    }
    void paintEvent(QPaintEvent* event) override
    {
        SettingsPage::paintEvent(event);
        QPainter painter(this);
        painter.fillRect(23, 72, width() - 49, 1, QColor(204, 204, 204));
        for (auto const& message : std::as_const(m_messages)) {
            if (message.area.isEmpty())
                continue;
            painter.setPen(QColor(204, 204, 204));
            painter.drawRect(message.area.adjusted(0, 0, -1, -1));
            QLinearGradient light(message.area.topLeft(), message.area.bottomLeft());
            light.setColorAt(0, message.issue.isImportant ? QColor(172, 0, 0) : QColor(240, 170, 0));
            light.setColorAt(1, message.issue.isImportant ? QColor(214, 0, 0) : QColor(255, 206, 60));
            painter.fillRect(message.area.x(), message.area.y(), 20, message.area.height(), light);
        }
        QIcon::fromTheme(QStringLiteral("utilities-system-monitor")).paint(&painter, m_icons.x(), m_icons.y(), 32, 32);
        QIcon::fromTheme(QStringLiteral("device-manager")).paint(&painter, m_icons.x() + m_icons.width(), m_icons.y(), 32, 32);
    }

    IssueWatcher* m_watcher;
    QLabel* m_intro;
    Section* m_sections[2];
    QList<Message> m_messages;
    QLabel* m_more;
    QAbstractButton* m_task;
    QLabel* m_taskText;
    QAbstractButton* m_devices;
    QLabel* m_devicesText;
    QRect m_icons;
};

class ActionSettingsPage final : public SettingsPage {
public:
    explicit ActionSettingsPage(QWidget* parent)
        : SettingsPage(parent)
    {
        AddTitle(tr("Turn messages on or off"), 96, 20);
        AddText(tr("For each selected item, your computer will check for problems and send you a message if problems are found."), 96, 46, 560);
        AddHeading(tr("Messages"), 96, 92, 540);
        auto const ignored = IssueWatcher::Ignored();
        int y = 116;
        for (auto const& [id, name] : IssueWatcher::Kinds()) {
            auto* box = new QCheckBox(name, this);
            box->setChecked(!ignored.contains(id));
            box->setProperty("id", id);
            box->move(118, y);
            m_boxes << box;
            y += 26;
        }
        AddFoot(tr("OK"));
    }
    bool HasPane() const override { return false; }
    bool IsCentered() const override { return true; }

private:
    void Accept() override
    {
        for (auto const* box : std::as_const(m_boxes))
            IssueWatcher::Ignore(box->property("id").toString(), !box->isChecked());
        SettingsPage::Accept();
    }
    QList<QCheckBox*> m_boxes;
};

// Which icons are shown all the time

class IconRow final : public QWidget {
public:
    IconRow(QIcon icon, QString name, QString text, QStringList const& choices, int current)
        : m_icon(std::move(icon))
        , m_name(std::move(name))
        , m_text(std::move(text))
        , m_box(new QComboBox(this))
    {
        m_box->addItems(choices);
        m_box->setCurrentIndex(current);
        m_box->setAccessibleName(m_name);
        setFixedHeight(48);
    }
    QComboBox* Box() const { return m_box; }

protected:
    void resizeEvent(QResizeEvent*) override { m_box->setGeometry(width() - 270, 12, 250, 23); }
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        m_icon.paint(&painter, 40, 10, 16, 16);
        painter.setPen(palette().color(QPalette::WindowText));
        int const space = width() - 270 - 78;
        painter.drawText(QRect(68, 8, space, 17), Qt::AlignLeft | Qt::AlignVCenter, fontMetrics().elidedText(m_name, Qt::ElideRight, space));
        auto italic = font();
        italic.setItalic(true);
        painter.setFont(italic);
        painter.setPen(QColor(109, 109, 109));
        painter.drawText(QRect(68, 24, space, 17), Qt::AlignLeft | Qt::AlignVCenter, painter.fontMetrics().elidedText(m_text, Qt::ElideRight, space));
    }

private:
    QIcon m_icon;
    QString m_name;
    QString m_text;
    QComboBox* m_box;
};

struct SystemIcon {
    char const* key;
    char const* name;
    char const* icon;
    bool isSystemWide;
};
static constexpr SystemIcon s_systemIcons[] = {
    { "ShowClock", QT_TRANSLATE_NOOP("Vitre::SettingsPage", "Clock"), "notification-clock", false },
    { "ShowVolume", QT_TRANSLATE_NOOP("Vitre::SettingsPage", "Volume"), "notification-volume", false },
    { "ShowNetwork", QT_TRANSLATE_NOOP("Vitre::SettingsPage", "Network"), "notification-network", false },
    { "ShowPower", QT_TRANSLATE_NOOP("Vitre::SettingsPage", "Power"), "notification-power", false },
    { "ShowActionCenter", QT_TRANSLATE_NOOP("Vitre::SettingsPage", "Action Center"), "notification-action-center", false },
};

class TrayPage final : public SettingsPage {
public:
    TrayPage(bool isSystem, QWidget* parent)
        : SettingsPage(parent)
        , m_isSystem(isSystem)
        , m_area(new QScrollArea(this))
        , m_list(new QWidget)
    {
        AddTitle(isSystem ? tr("Turn system icons on or off") : tr("Select which icons and notifications appear on the taskbar"), 96, 20);
        AddText(isSystem ? tr("If you turn off a system icon, the icon and notifications are removed.")
                         : tr("If you choose to hide icons and notifications, you won't be notified about changes or updates. To view hidden icons at any time, click the arrow next to the notification area on the taskbar."),
            96, 52, 600);
        m_list->setBackgroundRole(QPalette::Base);
        m_list->setAutoFillBackground(true);
        m_area->setWidgetResizable(true);
        m_area->setWidget(m_list);
        m_area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        auto* column = new QVBoxLayout(m_list);
        column->setContentsMargins(0, 10, 0, 6);
        column->setSpacing(0);
        auto* head = new QLabel(isSystem ? tr("System Icons") : tr("Icons"));
        auto bold = font();
        bold.setBold(true);
        head->setFont(bold);
        head->setContentsMargins(33, 6, 0, 8);
        column->addWidget(head);
        auto const settings = Settings();
        if (isSystem) {
            for (auto const& icon : s_systemIcons) {
                bool const isOn = settings.GetBool("Taskbar", icon.key).value_or(true);
                auto* row = new IconRow(QIcon::fromTheme(QLatin1String(icon.icon), QIcon::fromTheme(QStringLiteral("preferences-system"))), tr(icon.name), {}, { tr("On"), tr("Off") }, isOn ? 0 : 1);
                column->addWidget(row);
                m_rows << std::pair { QString::fromLatin1(icon.key), row };
            }
        } else {
            for (auto const& [program, text] : Programs()) {
                // Those of the system are there unless someone has hidden them.
                static constexpr struct {
                    char const* id;
                    char const* name;
                    char const* icon;
                } own[] = { { "Vitre32.Volume", QT_TRANSLATE_NOOP("Vitre::SettingsPage", "Volume"), "notification-volume" }, { "Vitre32.Network", QT_TRANSLATE_NOOP("Vitre::SettingsPage", "Network"), "notification-network" },
                    { "Vitre32.Power", QT_TRANSLATE_NOOP("Vitre::SettingsPage", "Power"), "notification-power" }, { "Vitre32.ActionCenter", QT_TRANSLATE_NOOP("Vitre::SettingsPage", "Action Center"), "notification-action-center" },
                    { "Vitre32.Hardware", QT_TRANSLATE_NOOP("Vitre::SettingsPage", "Safely Remove Hardware"), "remove-hardware" } };
                auto const* system = std::ranges::find_if(own, [&](auto const& each) { return program == QLatin1String(each.id); });
                if (system != std::end(own)) {
                    bool const isThere = settings.Get("TrayIcons", program.toStdString()).value_or("Show") == "Show";
                    auto* row = new IconRow(QIcon::fromTheme(QLatin1String(system->icon), QIcon::fromTheme(QStringLiteral("preferences-system"))), tr(system->name), text, { tr("Show icon and notifications"), tr("Only show notifications") }, isThere ? 0 : 1);
                    column->addWidget(row);
                    m_rows << std::pair { program, row };
                    continue;
                }
                bool const isShown = settings.Get("TrayIcons", program.toStdString()).value_or("Hide") == "Show";
                auto const* entry = m_launcher.FindForWindow(program);
                auto* row = new IconRow(entry ? Launcher::IconFor(entry) : QIcon::fromTheme(program, QIcon::fromTheme(QStringLiteral("application-x-executable"))), entry ? QString::fromStdString(entry->name) : program, text, { tr("Show icon and notifications"), tr("Only show notifications") }, isShown ? 0 : 1);
                column->addWidget(row);
                m_rows << std::pair { program, row };
            }
            if (m_rows.isEmpty()) {
                auto* none = new QLabel(tr("No program has an icon there now."));
                none->setContentsMargins(68, 4, 0, 4);
                column->addWidget(none);
            }
        }
        column->addStretch(1);
        m_other = AddLink(isSystem ? tr("Customize notification icons") : tr("Turn system icons on or off"), 0, 0);
        connect(m_other, &QAbstractButton::clicked, this, [this] { Q_EMIT Chosen(m_isSystem ? QStringLiteral("NotificationAreaIcons") : QStringLiteral("SystemIcons")); });
        if (!isSystem) {
            m_all = new QCheckBox(tr("&Always show all icons and notifications on the taskbar"), this);
            m_all->setChecked(settings.GetBool("Taskbar", "ShowAllIcons").value_or(false));
            auto const update = [this] {
                for (auto const& [program, row] : std::as_const(m_rows))
                    row->Box()->setEnabled(!m_all->isChecked());
            };
            connect(m_all, &QCheckBox::toggled, this, update);
            update();
        }
        AddFoot(tr("OK"));
    }
    bool HasPane() const override { return false; }

private:
    // Those that are there now, and those that were chosen before
    QList<std::pair<QString, QString>> Programs() const
    {
        QList<std::pair<QString, QString>> programs;
        QDBusInterface tray(QStringLiteral("org.vitre32.Taskbar"), QStringLiteral("/Tray"), QStringLiteral("org.vitre32.Tray"), QDBusConnection::sessionBus());
        QDBusReply<QStringList> const reply = tray.call(QStringLiteral("Programs"));
        for (auto const& line : reply.value())
            programs << std::pair { line.section(QLatin1Char('\n'), 0, 0), line.section(QLatin1Char('\n'), 1, 1) };
        for (auto const& key : Settings().Keys("TrayIcons")) {
            auto const name = QString::fromStdString(key);
            if (std::ranges::none_of(programs, [&](auto const& known) { return known.first == name; }))
                programs << std::pair { name, tr("Not running now") };
        }
        return programs;
    }

    void resizeEvent(QResizeEvent* event) override
    {
        SettingsPage::resizeEvent(event);
        int const wide = width() - 192;
        int const top = 96;
        int const end = height() - 52 - (m_isSystem ? 44 : 74);
        m_area->setGeometry(96, top, wide, std::max(100, end - top));
        m_other->move(96, m_area->geometry().bottom() + 14);
        if (m_all) {
            m_all->move(96, m_other->geometry().bottom() + 14);
            m_all->adjustSize();
        }
    }

    void Accept() override
    {
        auto settings = Settings();
        for (auto const& [key, row] : std::as_const(m_rows)) {
            if (m_isSystem)
                settings.Set("Taskbar", key.toStdString(), row->Box()->currentIndex() == 0 ? "true" : "false");
            else
                settings.Set("TrayIcons", key.toStdString(), row->Box()->currentIndex() == 0 ? "Show" : "Hide");
        }
        if (m_all)
            settings.Set("Taskbar", "ShowAllIcons", m_all->isChecked() ? "true" : "false");
        Save(settings);
        SettingsPage::Accept();
    }

    bool m_isSystem;
    Launcher m_launcher;
    QScrollArea* m_area;
    QWidget* m_list;
    QAbstractButton* m_other;
    QCheckBox* m_all { nullptr };
    QList<std::pair<QString, IconRow*>> m_rows;
};

}

SettingsPage* MakeActionPage(QString const& page, QWidget* parent)
{
    if (page == QLatin1String("ActionCenter"))
        return new ActionPage(parent);
    if (page == QLatin1String("ActionCenterSettings"))
        return new ActionSettingsPage(parent);
    if (page == QLatin1String("NotificationAreaIcons") || page == QLatin1String("SystemIcons"))
        return new TrayPage(page == QLatin1String("SystemIcons"), parent);
    return nullptr;
}

}
