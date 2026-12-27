// SPDX-License-Identifier: BSD-2-Clause
#include "ActionApplet.h"

#include "Balloon.h"
#include "Look.h"

#include <LibVitreShell/Launcher.h>

#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QIcon>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>

#include <algorithm>

namespace Vitre {

static void RunOwn(char const* program, QString const& argument) { Launcher::Run({ QCoreApplication::applicationDirPath() + QLatin1Char('/') + QLatin1String(program), argument }); }
static void OpenCenter() { RunOwn("FileManager", QStringLiteral("control:/ActionCenter")); }

// As measured, within the content
static constexpr int s_width = 291;
static constexpr int s_head = 47;
static constexpr int s_linkArea = 43;
static constexpr int s_mostLinks = 5;

ActionFlyout::ActionFlyout(QWidget* parent)
    : GlassPopup(parent, Qt::Popup, GlassKind::Window, 7)
    , m_center(new GlassLink(tr("Open Action Center"), this))
{
    connect(m_center, &GlassLink::Clicked, this, [this] {
        close();
        OpenCenter();
    });
}

void ActionFlyout::SetIssues(QList<Issue> const& issues)
{
    m_issues = issues;
    qDeleteAll(m_links);
    m_links.clear();
    for (auto const& issue : issues.mid(0, s_mostLinks)) {
        auto* link = new GlassLink(issue.title, this);
        m_links << link;
        connect(link, &GlassLink::Clicked, this, [this, issue] {
            close();
            IssueWatcher::Solve(issue);
        });
    }
    int const lines = int(m_links.size());
    SetContentSize({ s_width, s_head + (lines > 0 ? 24 + lines * 25 + 14 : 26) + s_linkArea });
}

void ActionFlyout::showEvent(QShowEvent* event)
{
    auto const content = ContentArea();
    for (int i = 0; i < m_links.size(); ++i) {
        m_links[i]->move(content.left() + 23, content.top() + s_head + 24 + i * 25);
        m_links[i]->show();
    }
    m_center->move(content.left() + (content.width() - m_center->width()) / 2, content.bottom() + 1 - (s_linkArea + m_center->height()) / 2);
    GlassPopup::showEvent(event);
}

void ActionFlyout::PaintContent(QPainter& painter, QRect const& content)
{
    painter.fillRect(content, Qt::white);
    DrawLinkArea(painter, content, s_linkArea);
    bool const isImportant = std::ranges::any_of(m_issues, &Issue::isImportant);
    QIcon::fromTheme(isImportant ? QStringLiteral("action-center-error") : m_issues.isEmpty() ? QStringLiteral("action-center") : QStringLiteral("action-center-warning"), QIcon::fromTheme(QStringLiteral("action-center"))).paint(&painter, content.x() + 21, content.y() + 8, 32, 32);
    int const important = int(std::ranges::count_if(m_issues, &Issue::isImportant));
    auto bold = font();
    bold.setBold(true);
    painter.setPen(QColor(0, 102, 204));
    painter.setFont(bold);
    auto const title = important == 0 ? tr("No important actions needed") : important == 1 ? tr("1 important message") : tr("%1 important messages").arg(important);
    painter.drawText(content.x() + 59, content.y() + 8, content.width() - 66, 16, Qt::AlignLeft | Qt::AlignVCenter, title);
    painter.setFont(font());
    painter.drawText(content.x() + 59, content.y() + 24, content.width() - 66, 16, Qt::AlignLeft | Qt::AlignVCenter, m_issues.size() == 1 ? tr("1 total message") : tr("%1 total messages").arg(m_issues.size()));
    painter.fillRect(content.x(), content.y() + s_head, content.width(), 1, QColor(214, 214, 214));
}

ActionApplet::ActionApplet(QWidget* parent)
    : QWidget(parent)
{
    setProperty(TrayIconProperty, true);
    connect(&m_watcher, &IssueWatcher::Changed, this, &ActionApplet::Update);
    connect(&ThemeWatcher::Instance(), &ThemeWatcher::Changed, this, &ActionApplet::Update);
    Update();
}

QSize ActionApplet::sizeHint() const { return TrayCell(); }

QString ActionApplet::Summary(QList<Issue> const& issues)
{
    int const important = int(std::ranges::count_if(issues, &Issue::isImportant));
    if (issues.isEmpty())
        return tr("No current issues detected");
    auto const total = issues.size() == 1 ? tr("1 total message") : tr("%1 total messages").arg(issues.size());
    if (important == 0)
        return tr("Solve PC issues: %1").arg(total);
    return tr("Solve PC issues: %1").arg(important == 1 ? tr("1 important message") : tr("%1 important messages").arg(important)) + QLatin1Char('\n') + total;
}

void ActionApplet::Update()
{
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    setVisible(XdgPaths::IsSince("7") && settings.GetBool("Taskbar", "ShowActionCenter").value_or(true));
    setFixedSize(TrayCell());
    setToolTip(Summary(m_watcher.Issues()));
    int const important = int(std::ranges::count_if(m_watcher.Issues(), &Issue::isImportant));
    if (important > std::exchange(m_told, important) && isVisible())
        ShowBalloon(*this, QStringLiteral("action-center-error"), tr("View messages in Action Center"), tr("Click to view messages about your computer."));
    update();
}

void ActionApplet::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    auto const& issues = m_watcher.Issues();
    auto const* name = issues.isEmpty() ? "action-center-tray" : std::ranges::any_of(issues, &Issue::isImportant) ? "action-center-tray-error" : "action-center-tray";
    QIcon::fromTheme(QLatin1String(name), QIcon::fromTheme(QStringLiteral("dialog-information"))).paint(&painter, PaintTrayCell(painter, *this, IsPressed(*this)));
}

void ActionApplet::mousePressEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton)
        return;
    if (!m_flyout)
        m_flyout = new ActionFlyout(this);
    if (!m_flyout->isVisible())
        m_flyout->SetIssues(m_watcher.Issues());
    m_flyout->ShowAbove(*this);
}

void ActionApplet::contextMenuEvent(QContextMenuEvent* event)
{
    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->setDefaultAction(menu->addAction(tr("&Open Action Center"), this, &OpenCenter));
    menu->addAction(tr("&Look for problems again"), &m_watcher, &IssueWatcher::Refresh);
    menu->addSeparator();
    menu->addAction(tr("&Missing software"), this, [] { Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/MissingParts") }); });
    menu->addAction(tr("Open &Software Update"), this, [] { Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/PackageManager") }); });
    menu->popup(BesideTaskbar(*this, event->globalPos(), menu->sizeHint(), true));
    event->accept();
}

}
