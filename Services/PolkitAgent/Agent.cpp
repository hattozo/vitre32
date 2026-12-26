// SPDX-License-Identifier: BSD-2-Clause
#include "Agent.h"

#include "Helper.h"

#include <LibVitreCore/DesktopEntry.h>
#include <LibVitreCore/Log.h>
#include <LibVitreShell/PasswordDialog.h>
#include <LibVitreShell/SecureScreen.h>

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QRegularExpression>
#include <QTimer>

#include <functional>
#include <memory>
#include <optional>
#include <pwd.h>
#include <unistd.h>

namespace Vitre {

static auto const s_path = QStringLiteral("/org/vitre32/PolkitAgent");
static auto const s_polkit = QStringLiteral("org.freedesktop.PolicyKit1");
static constexpr int s_tries = 3;

// What polkit calls subjects and identities
struct Subject {
    QString kind;
    QVariantMap details;
};
static QDBusArgument& operator<<(QDBusArgument& argument, Subject const& subject)
{
    argument.beginStructure();
    argument << subject.kind << subject.details;
    argument.endStructure();
    return argument;
}
static QDBusArgument const& operator>>(QDBusArgument const& argument, Subject& subject)
{
    argument.beginStructure();
    argument >> subject.kind >> subject.details;
    argument.endStructure();
    return argument;
}

}

Q_DECLARE_METATYPE(Vitre::Subject)

namespace Vitre {

Agent::Agent()
{
    qDBusRegisterMetaType<Subject>();
    auto bus = QDBusConnection::systemBus();
    bus.registerVirtualObject(s_path, this);
    connect(bus.interface(), &QDBusConnectionInterface::serviceOwnerChanged, this, [this](QString const& name, QString const&, QString const& now) {
        if (name == s_polkit && !now.isEmpty())
            Register();
    });
}

// The number of our session, which the program that logged the user on knows
static QString SessionId()
{
    if (auto const id = qEnvironmentVariable("XDG_SESSION_ID"); !id.isEmpty())
        return id;
    auto const logind = QStringLiteral("org.freedesktop.login1");
    auto bus = QDBusConnection::systemBus();
    auto call = QDBusMessage::createMethodCall(logind, QStringLiteral("/org/freedesktop/login1"), logind + QStringLiteral(".Manager"), QStringLiteral("GetSessionByPID"));
    call << uint(::getpid());
    QDBusReply<QDBusObjectPath> const path = bus.call(call, QDBus::Block, 3000);
    if (!path.isValid())
        return {};
    auto get = QDBusMessage::createMethodCall(logind, path.value().path(), QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
    get << logind + QStringLiteral(".Session") << QStringLiteral("Id");
    QDBusReply<QVariant> const id = bus.call(get, QDBus::Block, 3000);
    return id.isValid() ? id.value().toString() : QString();
}

void Agent::Register()
{
    auto const session = SessionId();
    if (session.isEmpty()) {
        Log(LogLevel::Warning, "PolkitAgent", "this session has no number, so polkit can't ask here");
        return;
    }
    auto call = QDBusMessage::createMethodCall(s_polkit, QStringLiteral("/org/freedesktop/PolicyKit1/Authority"), QStringLiteral("org.freedesktop.PolicyKit1.Authority"), QStringLiteral("RegisterAuthenticationAgent"));
    call << QVariant::fromValue(Subject { QStringLiteral("unix-session"), { { QStringLiteral("session-id"), session } } }) << QLocale().name() << s_path;
    auto* watcher = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(call), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher] {
        watcher->deleteLater();
        if (!watcher->isError())
            return;
        // The desktop before may still have its own for a moment.
        Log(LogLevel::Warning, "PolkitAgent", "polkit does not want to ask here: " + watcher->error().message().toStdString());
        QTimer::singleShot(15000, this, &Agent::Register);
    });
}

QString Agent::introspect(QString const&) const
{
    return QStringLiteral("<interface name=\"org.freedesktop.PolicyKit1.AuthenticationAgent\">"
                          "<method name=\"BeginAuthentication\">"
                          "<arg type=\"s\" direction=\"in\"/><arg type=\"s\" direction=\"in\"/><arg type=\"s\" direction=\"in\"/>"
                          "<arg type=\"a{ss}\" direction=\"in\"/><arg type=\"s\" direction=\"in\"/><arg type=\"a(sa{sv})\" direction=\"in\"/>"
                          "</method>"
                          "<method name=\"CancelAuthentication\"><arg type=\"s\" direction=\"in\"/></method>"
                          "</interface>");
}

bool Agent::IsPolkit(QString const& sender) const
{
    QDBusReply<QString> const owner = QDBusConnection::systemBus().interface()->serviceOwner(s_polkit);
    return owner.isValid() && owner.value() == sender;
}

bool Agent::handleMessage(QDBusMessage const& message, QDBusConnection const& bus)
{
    if (message.interface() != QLatin1String("org.freedesktop.PolicyKit1.AuthenticationAgent"))
        return false;
    // Nobody else may ask the user for a password this way.
    if (!IsPolkit(message.service())) {
        bus.send(message.createErrorReply(QDBusError::AccessDenied, QStringLiteral("Only polkit may ask")));
        return true;
    }
    auto const arguments = message.arguments();
    if (message.member() == QLatin1String("CancelAuthentication") && message.signature() == QLatin1String("s")) {
        auto const cookie = arguments[0].toString();
        for (auto it = m_questions.begin(); it != m_questions.end(); ++it) {
            if (it->cookie != cookie)
                continue;
            bus.send(it->call.createErrorReply(QStringLiteral("org.freedesktop.PolicyKit1.Error.Cancelled"), QStringLiteral("Withdrawn")));
            m_questions.erase(it);
            break;
        }
        if (m_isAsking && m_current == cookie) {
            m_isWithdrawn = true;
            if (m_dialog)
                m_dialog->reject();
        }
        bus.send(message.createReply());
        return true;
    }
    if (message.member() != QLatin1String("BeginAuthentication") || message.signature() != QLatin1String("sssa{ss}sa(sa{sv})"))
        return false;

    Question question { .message = arguments[1].toString(), .icon = arguments[2].toString(), .action = arguments[0].toString(), .details = qdbus_cast<QMap<QString, QString>>(arguments[3]), .cookie = arguments[4].toString(), .administrators = {}, .call = message };
    auto const identities = arguments[5].value<QDBusArgument>();
    identities.beginArray();
    while (!identities.atEnd()) {
        Subject identity;
        identities >> identity;
        if (identity.kind != QLatin1String("unix-user"))
            continue;
        uint const id = identity.details.value(QStringLiteral("uid")).toUInt();
        auto const* user = ::getpwuid(id);
        if (!user)
            continue;
        auto const name = QString::fromLocal8Bit(user->pw_name);
        // Oneself is the best choice.
        if (id == ::getuid())
            question.administrators.prepend(name);
        else
            question.administrators.append(name);
    }
    identities.endArray();
    question.administrators.removeDuplicates();
    m_questions.push_back(std::move(question));
    // Not from here, as a dialog waits for its end.
    QTimer::singleShot(0, this, &Agent::Next);
    return true;
}

void Agent::Next()
{
    if (m_isAsking || m_questions.empty())
        return;
    auto const question = std::move(m_questions.front());
    m_questions.pop_front();
    m_isAsking = true;
    m_isWithdrawn = false;
    m_current = question.cookie;
    bool isCancelled = false;
    bool const isAllowed = !question.administrators.isEmpty() && AskFor(question, isCancelled);
    m_isAsking = false;
    m_current.clear();
    auto const error = isCancelled ? QStringLiteral("org.freedesktop.PolicyKit1.Error.Cancelled") : QStringLiteral("org.freedesktop.PolicyKit1.Error.Failed");
    QDBusConnection::systemBus().send(isAllowed ? question.call.createReply() : question.call.createErrorReply(error, QStringLiteral("Not allowed")));
    QTimer::singleShot(0, this, &Agent::Next);
}

// The file of the program with this number, or the script that an interpreter runs
static QString ProgramOf(QString const& pid)
{
    bool isNumber = false;
    if (int const number = pid.toInt(&isNumber); !isNumber || number <= 0)
        return {};
    auto const program = QFileInfo(QStringLiteral("/proc/%1/exe").arg(pid)).symLinkTarget();
    static QRegularExpression const s_interpreter(QStringLiteral("^(python|perl|ruby|gjs|sh$|bash|dash|zsh)"));
    if (QFile file(QStringLiteral("/proc/%1/cmdline").arg(pid)); s_interpreter.match(QFileInfo(program).fileName()).hasMatch() && file.open(QIODevice::ReadOnly)) {
        auto const words = file.readAll().split('\0');
        for (qsizetype i = 1; i < words.size(); ++i) {
            if (words[i].startsWith('/') && QFileInfo(QString::fromLocal8Bit(words[i])).isFile())
                return QString::fromLocal8Bit(words[i]);
        }
    }
    return program;
}

// Whether only an administrator could have put it there
static PasswordDialog::Trust TrustOf(QString const& program)
{
    using Trust = PasswordDialog::Trust;
    auto const real = QFileInfo(program).canonicalFilePath();
    if (program.isEmpty() || real.isEmpty())
        return Trust::Unidentified;
    for (QFileInfo file(real);; file = QFileInfo(file.path())) {
        if (file.ownerId() != 0 || (file.permissions() & QFile::WriteOther) || (file.groupId() != 0 && (file.permissions() & QFile::WriteGroup)))
            return Trust::Unidentified;
        if (file.isRoot())
            break;
    }
    return real.startsWith(QLatin1String("/usr/")) && !real.startsWith(QLatin1String("/usr/local/")) ? Trust::System : Trust::Program;
}

// Which program asks, and its name for people
static PasswordDialog::Request Describe(QString const& message, QString const& icon, QString const& action, QMap<QString, QString> const& details, QStringList const& administrators)
{
    PasswordDialog::Request request;
    request.purpose = message;
    request.administrators = administrators;
    request.text = message + QStringLiteral("\n\n")
        + (administrators.size() == 1 ? PasswordDialog::tr("Type the password of %1.").arg(administrators.front()) : PasswordDialog::tr("Type the password of an administrator."));
    // That of pkexec, or else who wants something, which may be behind a service
    auto program = details.value(QStringLiteral("program"));
    for (auto const* key : { "polkit.subject-pid", "polkit.caller-pid" }) {
        if (program.isEmpty())
            program = ProgramOf(details.value(QLatin1String(key)));
    }
    auto const name = QFileInfo(program).fileName();
    request.trust = TrustOf(program);
    request.title = name.isEmpty() ? PasswordDialog::tr("Unknown Program") : name;
    auto image = icon;
    // Of others, a name and an icon would prove nothing.
    if (!name.isEmpty() && request.trust != PasswordDialog::Trust::Unidentified) {
        auto const entries = LoadDesktopEntries();
        if (auto const* entry = FindEntryForWindow(entries, name.toStdString())) {
            request.title = QString::fromStdString(entry->name);
            if (image.isEmpty())
                image = QString::fromStdString(entry->icon);
        }
    }
    if (!image.isEmpty())
        request.icon = image.startsWith(QLatin1Char('/')) ? QIcon(image) : QIcon::fromTheme(image);
    QStringList lines;
    if (auto const command = details.value(QStringLiteral("command_line")); !command.isEmpty())
        lines << command;
    else if (!program.isEmpty())
        lines << program;
    lines << action;
    request.details = lines.join(QLatin1Char('\n'));
    return request;
}

bool Agent::AskFor(Question const& question, bool& isCancelled)
{
    PasswordDialog dialog(nullptr, Describe(question.message, question.icon, question.action, question.details, question.administrators));
    m_dialog = &dialog;
    std::unique_ptr<Helper> helper;
    std::optional<QString> answer; // typed before the helper asked for it
    bool isWaiting = false;        // it asks, and nothing was typed yet
    bool wasAsked = false;
    int failures = 0;

    // The helper can only try once.
    std::function<void()> const start = [&] {
        if (helper) {
            helper->disconnect(&dialog);
            helper.release()->deleteLater(); // it may be the one that calls
        }
        answer.reset();
        isWaiting = wasAsked = false;
        helper = std::make_unique<Helper>();
        QObject::connect(helper.get(), &Helper::Asks, &dialog, [&](QString const& prompt, bool isSecret) {
            // The first question is nearly always for the password, and has its own words.
            bool const isPassword = !std::exchange(wasAsked, true) && isSecret;
            if (isPassword && answer) {
                helper->Answer(*std::exchange(answer, std::nullopt));
                return;
            }
            dialog.Ask(isPassword ? QString() : prompt, isSecret);
            if (!isPassword)
                dialog.Say({});
            isWaiting = true;
        });
        QObject::connect(helper.get(), &Helper::Tells, &dialog, [&](QString const& text) { dialog.Tell(text); });
        QObject::connect(helper.get(), &Helper::Finished, &dialog, [&](bool isAllowed) {
            if (isAllowed) {
                dialog.accept();
                return;
            }
            // One that fails without a question would do so forever.
            if (!wasAsked || ++failures >= s_tries) {
                dialog.done(-1);
                return;
            }
            dialog.Ask({}, true);
            start();
            dialog.Say(tr("The password is wrong. Try again."));
        });
        helper->Start(dialog.Administrator(), question.cookie);
    };
    QObject::connect(&dialog, &PasswordDialog::Answered, &dialog, [&] {
        dialog.SetBusy(true);
        if (std::exchange(isWaiting, false))
            helper->Answer(dialog.Password());
        else
            answer = dialog.Password();
    });
    QObject::connect(&dialog, &PasswordDialog::AdministratorChanged, &dialog, [&] {
        dialog.Ask({}, true);
        dialog.Say({});
        start();
    });
    start();
    int const result = SecureScreen::Exec(dialog);
    helper->disconnect(&dialog);
    isCancelled = result == QDialog::Rejected || m_isWithdrawn;
    return result == QDialog::Accepted;
}

}
