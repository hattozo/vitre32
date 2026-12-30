// SPDX-License-Identifier: BSD-2-Clause
#include "NetworkAgent.h"

#include <LibVitreCore/Log.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreWayland/ShellClient.h>

#include <QCheckBox>
#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusReply>
#include <QDBusServiceWatcher>
#include <QDialog>
#include <QDialogButtonBox>
#include <QGridLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>

namespace Vitre {

static auto const s_manager = QStringLiteral("org.freedesktop.NetworkManager");
static auto const s_wireless = QStringLiteral("802-11-wireless-security");
static auto const s_logon = QStringLiteral("802-1x");
static auto const s_vpn = QStringLiteral("vpn");
static auto const s_noSecrets = QStringLiteral("org.freedesktop.NetworkManager.SecretAgent.NoSecrets");
static auto const s_canceled = QStringLiteral("org.freedesktop.NetworkManager.SecretAgent.UserCanceled");
static auto const s_message = QLatin1String("x-vpn-message:");

// Flags of GetSecrets
static constexpr uint MayAsk = 1;
static constexpr uint UserWantsIt = 4;

namespace {

// Asks for the fields, each of which has the name that NetworkManager gives it.
class SecretDialog final : public QDialog {
    Q_DECLARE_TR_FUNCTIONS(Vitre::NetworkAgent)
public:
    SecretDialog(QString const& network, QString const& message, QStringList const& fields, QVariantMap const& known)
    {
        bool const isKey = fields.size() == 1 && IsKey(fields.first());
        setWindowTitle(tr("Connect to a Network"));
        setWindowIcon(QIcon::fromTheme(isKey ? QStringLiteral("network-wireless") : QStringLiteral("network-workgroup")));
        MarkAsDialog(*this);
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(18, 14, 18, 12);
        layout->setSpacing(12);
        auto* heading = new QLabel(isKey ? tr("Type the network security key") : tr("A password is needed to connect to %1.").arg(network));
        heading->setTextFormat(Qt::PlainText);
        heading->setWordWrap(true);
        if (XdgPaths::IsSince("Vista")) {
            auto large = heading->font();
            large.setPixelSize(16);
            heading->setFont(large);
            auto colors = heading->palette();
            colors.setColor(QPalette::WindowText, QColor(0, 51, 153));
            heading->setPalette(colors);
        }
        layout->addWidget(heading);
        if (auto const text = !message.isEmpty() ? message : isKey ? network : QString(); !text.isEmpty()) {
            auto* label = new QLabel(text);
            label->setTextFormat(Qt::PlainText);
            label->setWordWrap(true);
            layout->addWidget(label);
        }
        auto* grid = new QGridLayout;
        grid->setHorizontalSpacing(10);
        grid->setVerticalSpacing(6);
        for (auto const& field : fields) {
            bool const isSecret = field != QLatin1String("identity");
            auto* edit = new QLineEdit(isSecret ? QString() : known.value(field).toString());
            edit->setObjectName(field);
            edit->setMinimumWidth(250);
            edit->setEchoMode(isSecret ? QLineEdit::Password : QLineEdit::Normal);
            auto* label = new QLabel(field == QLatin1String("identity") ? tr("&User name:") : IsKey(field) ? tr("&Security key:") : field == QLatin1String("pin") ? tr("&PIN:") : tr("&Password:"));
            label->setBuddy(edit);
            int const row = grid->rowCount();
            grid->addWidget(label, row, 0);
            grid->addWidget(edit, row, 1);
            m_edits << edit;
            connect(edit, &QLineEdit::textChanged, this, &SecretDialog::Check);
        }
        auto* hide = new QCheckBox(tr("&Hide characters"));
        hide->setChecked(true);
        connect(hide, &QCheckBox::toggled, this, [this](bool isOn) {
            for (auto* edit : m_edits)
                edit->setEchoMode(isOn && edit->objectName() != QLatin1String("identity") ? QLineEdit::Password : QLineEdit::Normal);
        });
        grid->addWidget(hide, grid->rowCount(), 1);
        layout->addLayout(grid);
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        m_ok = buttons->button(QDialogButtonBox::Ok);
        m_ok->setDefault(true);
        layout->addWidget(buttons);
        layout->setSizeConstraint(QLayout::SetFixedSize);
        Check();
        for (auto* edit : m_edits) {
            if (edit->text().isEmpty()) {
                edit->setFocus();
                break;
            }
        }
    }
    QVariantMap Answers() const
    {
        QVariantMap answers;
        for (auto const* edit : m_edits)
            answers.insert(edit->objectName(), edit->text());
        return answers;
    }

private:
    static bool IsKey(QString const& field) { return field == QLatin1String("psk") || field.startsWith(QLatin1String("wep-key")) || field == QLatin1String("leap-password"); }
    void Check()
    {
        bool isComplete = true;
        for (auto const* edit : m_edits)
            isComplete = isComplete && edit->text().size() >= (IsKey(edit->objectName()) ? 5 : 1);
        m_ok->setEnabled(isComplete);
    }
    QList<QLineEdit*> m_edits;
    QPushButton* m_ok;
};

}

void NetworkAgent::Forget(QString const& name)
{
    // NetworkManager may ask once more as it gives up.
    QTimer::singleShot(5000, this, [this, name] {
        if (--m_expected[name] <= 0)
            m_expected.remove(name);
    });
}

NetworkAgent& NetworkAgent::Instance()
{
    static QPointer<NetworkAgent> s_agent;
    if (!s_agent) {
        s_agent = new NetworkAgent;
        s_agent->setParent(qApp);
    }
    return *s_agent;
}

NetworkAgent::NetworkAgent()
{
    qRegisterMetaType<Settings>("Vitre::NetworkAgent::Settings");
    qDBusRegisterMetaType<Settings>();
    QDBusConnection::systemBus().connect(s_manager, {}, QStringLiteral("org.freedesktop.NetworkManager.Device"), QStringLiteral("StateChanged"), this, SLOT(OnState(uint, uint, uint)));
}

void NetworkAgent::OnState(uint now, uint before, uint reason)
{
    static constexpr uint Idle = 30, Configuring = 50, NeedsKey = 60, HasKey = 70, Disconnected = 8;
    if (now <= Idle || now >= HasKey)
        m_refusals = 0;
    else if (now == NeedsKey && before == Configuring && reason == Disconnected && ++m_refusals == 2)
        Q_EMIT WrongKey();
}

void NetworkAgent::Register()
{
    auto bus = QDBusConnection::systemBus();
    if (!bus.isConnected() || !bus.registerObject(QStringLiteral("/org/freedesktop/NetworkManager/SecretAgent"), this, QDBusConnection::ExportScriptableSlots))
        return;
    auto const tell = [this] {
        auto message = QDBusMessage::createMethodCall(s_manager, QStringLiteral("/org/freedesktop/NetworkManager/AgentManager"), QStringLiteral("org.freedesktop.NetworkManager.AgentManager"), QStringLiteral("RegisterWithCapabilities"));
        message.setAutoStartService(false);
        message << QStringLiteral("org.vitre32.NetworkAgent") << 1u; // it knows the hints of VPNs
        auto* watcher = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(message), this);
        connect(watcher, &QDBusPendingCallWatcher::finished, this, [watcher] {
            watcher->deleteLater();
            if (QDBusPendingReply<> const reply = *watcher; reply.isError() && reply.error().type() != QDBusError::ServiceUnknown)
                Log(LogLevel::Warning, "Taskbar", "NetworkManager refuses to ask for passwords here: " + reply.error().message().toStdString());
        });
    };
    // It may start later, or again.
    auto* watcher = new QDBusServiceWatcher(s_manager, bus, QDBusServiceWatcher::WatchForRegistration, this);
    connect(watcher, &QDBusServiceWatcher::serviceRegistered, this, tell);
    tell();
}

bool NetworkAgent::IsManager()
{
    if (!calledFromDBus())
        return false;
    QDBusReply<QString> const owner = connection().interface()->serviceOwner(s_manager);
    if (owner.isValid() && owner.value() == message().service())
        return true;
    sendErrorReply(QDBusError::AccessDenied, QStringLiteral("Only NetworkManager may ask."));
    return false;
}

QStringList NetworkAgent::FieldsFor(Settings const& connection, QString const& section, QStringList const& hints)
{
    QStringList fields;
    for (auto const& hint : hints) {
        if (!hint.startsWith(QLatin1String("x-")))
            fields << hint;
    }
    if (section == s_logon) {
        // Of a certificate only the password can be typed.
        if (fields.isEmpty() || fields.contains(QLatin1String("password")) || fields.contains(QLatin1String("identity")))
            return { QStringLiteral("identity"), QStringLiteral("password") };
        return fields;
    }
    if (!fields.isEmpty())
        return fields;
    if (section == s_wireless) {
        auto const& settings = connection.value(section);
        auto const kind = settings.value(QStringLiteral("key-mgmt")).toString();
        if (kind == QLatin1String("none"))
            return { QStringLiteral("wep-key%1").arg(std::min(3u, settings.value(QStringLiteral("wep-tx-keyidx")).toUInt())) };
        if (kind == QLatin1String("ieee8021x"))
            return { QStringLiteral("leap-password") };
        return { QStringLiteral("psk") };
    }
    return { section == QLatin1String("gsm") ? QStringLiteral("pin") : QStringLiteral("password") };
}

NetworkAgent::Settings NetworkAgent::OwnedBySystem(Settings connection)
{
    bool isChanged = false;
    auto const take = [&](QString const& section, char const* secret, char const* flags) {
        auto const found = connection.find(section);
        if (found == connection.end() || found->value(QLatin1String(secret)).toString().isEmpty() || found->value(QLatin1String(flags)).toUInt() != 1)
            return;
        found->insert(QLatin1String(flags), 0u);
        isChanged = true;
    };
    take(s_wireless, "psk", "psk-flags");
    take(s_wireless, "leap-password", "leap-password-flags");
    for (auto const* key : { "wep-key0", "wep-key1", "wep-key2", "wep-key3" })
        take(s_wireless, key, "wep-key-flags");
    take(s_logon, "password", "password-flags");
    return isChanged ? connection : Settings {};
}

QStringList NetworkAgent::JoinCommand(QString const& name, bool isHidden)
{
    // nmcli would add the new key to the end of the old one, so a network that is known gets
    // it as from a file. "Of the user" and back makes NetworkManager forget the old one.
    QStringList command { QStringLiteral("sh"), QStringLiteral("-c"), QStringLiteral(R"(IFS= read -r key
if kind=$(nmcli -g 802-11-wireless-security.key-mgmt connection show id "$1" 2>/dev/null </dev/null) && [ -n "$kind" ]; then
    case $kind in none) field=wep-key ;; ieee8021x) field=leap-password ;; *) field=psk ;; esac
    for owner in 1 0; do
        nmcli connection modify id "$1" 802-11-wireless-security.$field-flags $owner </dev/null
    done
    [ $field != wep-key ] || field=wep-key0
    printf '%s\n' "$key" | sed "s/\\\\/\\\\\\\\/g; s/^ /\\\\040/; s/ \$/\\\\040/; s/^/802-11-wireless-security.$field:/" | nmcli connection up id "$1" passwd-file /dev/stdin
else
    printf '%s\n' "$key" | nmcli --ask device wifi connect "$@"
fi)"),
        QStringLiteral("nmcli"), name };
    if (isHidden)
        command << QStringLiteral("hidden") << QStringLiteral("yes");
    return command;
}

NetworkAgent::Settings NetworkAgent::GetSecrets(Settings const& connection, QDBusObjectPath const& path, QString const& section, QStringList const& hints, uint flags)
{
    if (!IsManager())
        return {};
    auto const name = connection.value(QStringLiteral("connection")).value(QStringLiteral("id")).toString();
    bool const isWireless = section == s_wireless || (section == s_logon && connection.contains(s_wireless));
    if (!(flags & MayAsk) || !(flags & UserWantsIt) || (section == s_wireless && m_expected.contains(name))) {
        if (isWireless && (flags & MayAsk) && !m_expected.contains(name))
            Q_EMIT Needed(name);
        sendErrorReply(s_noSecrets, QStringLiteral("There is no password for this here."));
        return {};
    }
    auto const id = path.path() + QLatin1Char(' ') + section;
    if (auto const before = m_open.take(id))
        before->reject();
    QString message;
    for (auto const& hint : hints) {
        if (hint.startsWith(s_message))
            message = hint.mid(s_message.size());
    }
    setDelayedReply(true);
    auto const question = this->message();
    auto const bus = this->connection();
    auto* dialog = new SecretDialog(name, message, FieldsFor(connection, section, hints), connection.value(section));
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    m_open.insert(id, dialog);
    connect(dialog, &QDialog::finished, this, [this, id, question, bus, dialog, section](int result) {
        if (m_open.value(id) == dialog)
            m_open.remove(id);
        if (result != QDialog::Accepted) {
            bus.send(question.createErrorReply(s_canceled, QStringLiteral("The user doesn't want to connect.")));
            return;
        }
        Settings answer;
        if (section == s_vpn) {
            QMap<QString, QString> secrets;
            auto const answers = dialog->Answers();
            for (auto it = answers.begin(); it != answers.end(); ++it)
                secrets.insert(it.key(), it.value().toString());
            answer[section].insert(QStringLiteral("secrets"), QVariant::fromValue(secrets));
        } else {
            answer[section] = dialog->Answers();
        }
        bus.send(question.createReply(QVariant::fromValue(answer)));
    });
    dialog->show();
    return {};
}

void NetworkAgent::CancelGetSecrets(QDBusObjectPath const& path, QString const& section)
{
    if (!IsManager())
        return;
    if (auto const dialog = m_open.take(path.path() + QLatin1Char(' ') + section))
        dialog->reject();
}

void NetworkAgent::SaveSecrets(Settings const& connection, QDBusObjectPath const& path)
{
    if (!IsManager())
        return;
    // A window of ours is about to put another key there.
    if (m_expected.contains(connection.value(QStringLiteral("connection")).value(QStringLiteral("id")).toString()))
        return;
    auto const owned = OwnedBySystem(connection);
    if (owned.isEmpty())
        return;
    auto message = QDBusMessage::createMethodCall(s_manager, path.path(), QStringLiteral("org.freedesktop.NetworkManager.Settings.Connection"), QStringLiteral("Update"));
    message << QVariant::fromValue(owned);
    QDBusConnection::systemBus().asyncCall(message);
}

void NetworkAgent::DeleteSecrets(Settings const&, QDBusObjectPath const&) { IsManager(); }

}
