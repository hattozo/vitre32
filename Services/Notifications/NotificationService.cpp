// SPDX-License-Identifier: BSD-2-Clause
#include "NotificationService.h"

#include <LibVitreCore/Sound.h>

#include <QBuffer>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QPainter>
#include <QRegularExpression>
#include <QUrl>

namespace Vitre {

static constexpr int s_defaultTimeout = 10000; // milliseconds
static constexpr int s_iconSize = 32;
static constexpr int s_maximum = 50;

NotificationService::NotificationService()
{
    connect(&m_stack, &NotificationStack::Expired, this, [this](uint id) { Close(id, ReasonExpired); });
    connect(&m_stack, &NotificationStack::Dismissed, this, [this](uint id) { Close(id, ReasonDismissed); });
    QDBusConnection::sessionBus().connect(QStringLiteral("org.vitre32.Taskbar"), QStringLiteral("/Tray"), QStringLiteral("org.vitre32.Tray"), QStringLiteral("LentIconClicked"), this, SLOT(Clicked(uint)));
    connect(&m_stack, &NotificationStack::Invoked, this, [this](uint id, QString const& action) {
        auto const* notification = m_stack.Get(id);
        if (!notification)
            return;
        auto const program = notification->program;
        if (!action.isEmpty())
            Q_EMIT ActionInvoked(id, action);
        else if (notification->hasDefaultAction)
            Q_EMIT ActionInvoked(id, QStringLiteral("default"));
        else
            return; // reading it is no reason for it to go away
        if (action.isEmpty())
            ShowWindowOf(program);
        Close(id, ReasonDismissed);
    });
}

void NotificationService::Clicked(uint id) { Q_EMIT m_stack.Invoked(id, {}); }

QStringList NotificationService::GetCapabilities() const { return { QStringLiteral("body"), QStringLiteral("actions"), QStringLiteral("icon-static") }; }

QString NotificationService::GetServerInformation(QString& vendor, QString& version, QString& specVersion) const
{
    vendor = QStringLiteral("Vitre32");
    version = QStringLiteral(VITRE_VERSION);
    specVersion = QStringLiteral("1.2");
    return QStringLiteral("Vitre32");
}

// Markup is not offered, but many programs send it anyway.
static QString Plain(QString text)
{
    static QRegularExpression const breaks(QStringLiteral("<br\\s*/?>"), QRegularExpression::CaseInsensitiveOption);
    static QRegularExpression const tags(QStringLiteral("</?(b|i|u|a|img|p|span)(\\s[^>]*)?/?>"), QRegularExpression::CaseInsensitiveOption);
    text.replace(breaks, QStringLiteral("\n")).remove(tags);
    for (auto const& [name, character] : { std::pair("&lt;", "<"), std::pair("&gt;", ">"), std::pair("&quot;", "\""), std::pair("&apos;", "'"), std::pair("&#39;", "'"), std::pair("&amp;", "&") })
        text.replace(QLatin1String(name), QLatin1String(character));
    return text.trimmed().left(2000);
}

// The hint image-data: (iiibiiay)
static QImage ReadImage(QVariant const& value)
{
    if (!value.canConvert<QDBusArgument>())
        return {};
    auto const argument = value.value<QDBusArgument>();
    if (argument.currentSignature() != QLatin1String("(iiibiiay)"))
        return {};
    int width = 0;
    int height = 0;
    int stride = 0;
    int bits = 0;
    int channels = 0;
    bool alpha = false;
    QByteArray data;
    argument.beginStructure();
    argument >> width >> height >> stride >> alpha >> bits >> channels >> data;
    argument.endStructure();
    bool const valid = width > 0 && height > 0 && width <= 4096 && height <= 4096 && bits == 8 && channels == (alpha ? 4 : 3) && stride >= width * channels
        && data.size() >= qsizetype(stride) * (height - 1) + qsizetype(width) * channels;
    if (!valid)
        return {};
    data.resize(qsizetype(stride) * height); // the last line may be shorter
    return QImage(reinterpret_cast<uchar const*>(data.constData()), width, height, stride, alpha ? QImage::Format_RGBA8888 : QImage::Format_RGB888).copy();
}

QPixmap NotificationService::FindIcon(QString const& program, QString const& icon, QVariantMap const& hints)
{
    auto const fit = [](QImage const& image) {
        if (image.isNull())
            return QPixmap();
        // Centered, if it is not a square.
        auto const small = image.width() <= s_iconSize && image.height() <= s_iconSize ? image : image.scaled(s_iconSize, s_iconSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        QImage square(s_iconSize, s_iconSize, QImage::Format_ARGB32_Premultiplied);
        square.fill(Qt::transparent);
        QPainter(&square).drawImage((s_iconSize - small.width()) / 2, (s_iconSize - small.height()) / 2, small);
        return QPixmap::fromImage(square);
    };
    auto const named = [&](QString const& name) {
        if (name.isEmpty())
            return QPixmap();
        auto const path = name.startsWith(QLatin1String("file:")) ? QUrl(name).toLocalFile() : name;
        if (path.startsWith(QLatin1Char('/')))
            return fit(QImage(path));
        auto const themed = QIcon::fromTheme(path);
        return themed.isNull() ? QPixmap() : themed.pixmap(QSize(16, 16), 1.0);
    };
    for (auto const* key : { "image-data", "image_data" }) {
        if (auto const image = fit(ReadImage(hints.value(QLatin1String(key)))); !image.isNull())
            return image;
    }
    for (auto const& name : { hints.value(QStringLiteral("image-path")).toString(), hints.value(QStringLiteral("image_path")).toString(), icon }) {
        if (auto const image = named(name); !image.isNull())
            return image;
    }
    if (auto const image = fit(ReadImage(hints.value(QStringLiteral("icon_data")))); !image.isNull())
        return image;
    auto const* entry = m_launcher.FindForWindow(program);
    return entry ? Launcher::IconFor(entry).pixmap(QSize(16, 16), 1.0) : QPixmap();
}

uint NotificationService::Notify(QString const& program, uint replaces, QString const& icon, QString const& summary, QString const& body, QStringList const& actions,
    QVariantMap const& hints, int timeout)
{
    Notification notification;
    notification.id = replaces && m_stack.Has(replaces) ? replaces : m_next++;
    if (!m_next)
        m_next = 1;
    auto const entry = hints.value(QStringLiteral("desktop-entry")).toString();
    notification.program = entry.isEmpty() ? program : entry;
    notification.title = Plain(summary).simplified();
    notification.text = Plain(body);
    if (notification.title.isEmpty())
        notification.title = program;
    notification.icon = FindIcon(notification.program, icon, hints);
    for (int i = 0; i + 1 < actions.size(); i += 2) {
        if (actions[i] == QLatin1String("default"))
            notification.hasDefaultAction = true;
        else if (notification.actions.size() < 3 && !actions[i + 1].isEmpty())
            notification.actions.append({ actions[i], actions[i + 1] });
    }
    // Critical ones stay until someone has seen them.
    bool const critical = hints.value(QStringLiteral("urgency")).toInt() >= 2;
    notification.isCritical = critical;
    notification.timeout = timeout > 0 ? std::max(timeout, 1000) : timeout == 0 || critical ? 0 : s_defaultTimeout;
    if (notification.id - replaces != 0 && notification.id > s_maximum)
        Close(notification.id - s_maximum, ReasonExpired); // a program that went mad
    if (notification.id != replaces && !hints.value(QStringLiteral("suppress-sound")).toBool())
        Sound::Play("SystemNotification"); // only Windows XP has one
    // Its tail points to the icon that it is about, which often has another name than
    // the notification but comes from the same process.
    auto const place = hints.value(QStringLiteral("x-vitre32-anchor"));
    if (place.isValid()) {
        notification.anchor = place.toInt();
    } else {
        auto const bus = QDBusConnection::sessionBus();
        uint const process = calledFromDBus() ? bus.interface()->servicePid(message().service()).value() : 0;
        auto question = QDBusMessage::createMethodCall(QStringLiteral("org.vitre32.Taskbar"), QStringLiteral("/Tray"), QStringLiteral("org.vitre32.Tray"), QStringLiteral("ShowFor"));
        question << notification.id << notification.program << program << process;
        question.setAutoStartService(false);
        if (auto const answer = bus.call(question, QDBus::Block, 200); answer.type() == QDBusMessage::ReplyMessage)
            notification.anchor = answer.arguments().value(0).toInt();
        if (notification.anchor < 0) {
            QByteArray picture;
            QBuffer buffer(&picture);
            buffer.open(QIODevice::WriteOnly);
            notification.icon.save(&buffer, "PNG");
            auto lend = QDBusMessage::createMethodCall(QStringLiteral("org.vitre32.Taskbar"), QStringLiteral("/Tray"), QStringLiteral("org.vitre32.Tray"), QStringLiteral("LendIcon"));
            lend << notification.id << (program.isEmpty() ? notification.title : program) << picture;
            lend.setAutoStartService(false);
            if (auto const answer = bus.call(lend, QDBus::Block, 200); answer.type() == QDBusMessage::ReplyMessage)
                notification.anchor = answer.arguments().value(0).toInt();
        }
    }
    m_stack.Show(notification);
    return notification.id;
}

void NotificationService::CloseNotification(uint id) { Close(id, ReasonClosed); }

void NotificationService::Close(uint id, Reason reason)
{
    if (!m_stack.Has(id))
        return;
    m_stack.Remove(id);
    auto back = QDBusMessage::createMethodCall(QStringLiteral("org.vitre32.Taskbar"), QStringLiteral("/Tray"), QStringLiteral("org.vitre32.Tray"), QStringLiteral("TakeBack"));
    back << id;
    back.setAutoStartService(false);
    QDBusConnection::sessionBus().call(back, QDBus::NoBlock);
    Q_EMIT NotificationClosed(id, reason);
}

// Programs can't raise their own windows on Wayland.
void NotificationService::ShowWindowOf(QString const& program)
{
    auto const* wanted = m_launcher.FindForWindow(program);
    for (auto* window : m_shell.Windows()) {
        auto const* entry = m_launcher.FindForWindow(window->AppId());
        if (window->AppId().compare(program, Qt::CaseInsensitive) == 0 || (wanted && entry && wanted->id == entry->id)) {
            window->Activate();
            return;
        }
    }
}

}
