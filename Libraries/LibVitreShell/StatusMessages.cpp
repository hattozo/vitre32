// SPDX-License-Identifier: BSD-2-Clause
#include "StatusMessages.h"
#include "Banner.h"

#include <LibVitreCore/Policy.h>
#include <LibVitreCore/XdgPaths.h>

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QLabel>
#include <QRegularExpression>
#include <QTimer>

namespace Vitre::StatusMessages {

static constexpr int s_readable = 700; // milliseconds
static constexpr char s_service[] = "org.freedesktop.systemd1";
static constexpr char s_path[] = "/org/freedesktop/systemd1";
static constexpr char s_interface[] = "org.freedesktop.systemd1.Manager";

static QString Tr(char const* text) { return QObject::tr(text); }

bool AreVerbose() { return Policy::IsEnabled("VerboseStatus"); }

QStringList LoggingOn()
{
    if (XdgPaths::IsSince("Vista"))
        return { Tr("Please wait for the User Profile Service..."), Tr("Applying user settings..."), Tr("Preparing your desktop...") };
    return { Tr("Loading your personal settings..."), Tr("Applying your personal settings...") };
}

QStringList SavingSettings()
{
    if (XdgPaths::IsSince("Vista"))
        return { Tr("Closing your desktop..."), Tr("Please wait for the User Profile Service...") };
    return { Tr("Saving your settings...") };
}

QString PlayingSound(bool isShuttingDown)
{
    if (!XdgPaths::IsSince("Vista"))
        return Tr("Playing logoff sound...");
    return isShuttingDown ? Tr("Windows is shutting down...") : Tr("Logging off...");
}

QStringList ShuttingDown()
{
    if (XdgPaths::IsSince("Vista"))
        return { Tr("Notifying services that Windows is shutting down..."), Tr("Stopping services...") };
    return { Tr("Windows is shutting down..."), Tr("Shutting down your computer...") };
}

void Run(QObject* context, QStringList const& texts, std::function<void(QString const&)> show, std::function<void()> then)
{
    if (texts.isEmpty()) {
        then();
        return;
    }
    show(texts.first());
    QTimer::singleShot(s_readable, context, [context, rest = texts.mid(1), show = std::move(show), then = std::move(then)] { Run(context, rest, show, then); });
}

StoppingServices::StoppingServices(QObject* parent, std::function<void(QString const&)> show)
    : QObject(parent)
    , m_show(std::move(show))
{
    auto bus = QDBusConnection::systemBus();
    if (!XdgPaths::IsSince("Vista") || !bus.isConnected())
        return;
    bus.connect(QLatin1String(s_service), QLatin1String(s_path), QLatin1String(s_interface), QStringLiteral("JobNew"), this, SLOT(Begun(uint, QDBusObjectPath, QString)));
    bus.connect(QLatin1String(s_service), QLatin1String(s_path), QLatin1String(s_interface), QStringLiteral("JobRemoved"), this, SLOT(Ended(uint, QDBusObjectPath, QString, QString)));
    auto const ask = [](char const* method) {
        auto message = QDBusMessage::createMethodCall(QLatin1String(s_service), QLatin1String(s_path), QLatin1String(s_interface), QLatin1String(method));
        message.setAutoStartService(false);
        return message;
    };
    bus.asyncCall(ask("Subscribe"));
    auto* watcher = new QDBusPendingCallWatcher(bus.asyncCall(ask("ListUnits")), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher] {
        watcher->deleteLater();
        auto const reply = watcher->reply();
        if (reply.type() != QDBusMessage::ReplyMessage || reply.signature() != QLatin1String("a(ssssssouso)"))
            return;
        auto const units = reply.arguments().first().value<QDBusArgument>();
        units.beginArray();
        while (!units.atEnd()) {
            QString name, description, loaded, active, sub, follows, kind;
            QDBusObjectPath path, job;
            uint number = 0;
            units.beginStructure();
            units >> name >> description >> loaded >> active >> sub >> follows >> path >> number >> kind >> job;
            units.endStructure();
            if (!name.endsWith(QLatin1String(".service")) || sub != QLatin1String("running"))
                continue;
            // "Shutting down CUPS Scheduler service ...", but not "... Login Service service"
            static QRegularExpression const s_end(QStringLiteral("\\s+(service|daemon)$"), QRegularExpression::CaseInsensitiveOption);
            auto shown = description.isEmpty() ? name.chopped(8) : description;
            m_running.insert(name, shown.remove(s_end).simplified().left(60));
        }
        units.endArray();
        Tell(); // some may have begun meanwhile
    });
}

void StoppingServices::Begun(uint, QDBusObjectPath const&, QString const& unit)
{
    if (unit.endsWith(QLatin1String(".service")) && !m_stopping.contains(unit))
        m_stopping << unit;
    Tell();
}

void StoppingServices::Ended(uint, QDBusObjectPath const&, QString const& unit, QString const&)
{
    m_stopping.removeAll(unit);
    Tell();
}

// One that is still stopping stays there, so that whatever holds everything up can be read.
void StoppingServices::Tell()
{
    if (m_stopping.contains(m_shown))
        return;
    for (auto const& unit : std::as_const(m_stopping)) {
        if (auto const name = m_running.value(unit); !name.isEmpty()) {
            m_shown = unit;
            m_show(Tr("Shutting down %1 service ...").arg(name));
            return;
        }
    }
}

ClassicStatus::ClassicStatus()
    : m_text(new QLabel(this))
{
    setFixedSize(Size);
    auto* banner = new Banner("LogonBanner");
    banner->setParent(this);
    banner->setGeometry(0, 0, width(), banner->sizeHint().isValid() ? banner->sizeHint().height() : banner->height());
    m_text->setTextFormat(Qt::PlainText);
    m_text->setGeometry(11, 89, width() - 22, 16);
}

void ClassicStatus::SetText(QString const& text) { m_text->setText(text); }

}
