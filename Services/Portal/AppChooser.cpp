// SPDX-License-Identifier: BSD-2-Clause
#include "AppChooser.h"

#include <QDBusConnection>
#include <QUrl>

namespace Vitre32 {

static QString const s_suffix = QStringLiteral(".desktop"); // which the portal leaves out

AppChooser::AppChooser(QObject& portal)
    : QDBusAbstractAdaptor(&portal)
{
}

AppChooser::~AppChooser() = default;

std::vector<DesktopEntry> AppChooser::Programs(QStringList const& ids)
{
    std::vector<DesktopEntry> programs;
    for (auto const& id : ids) {
        if (auto const* entry = m_launcher.Find(id + s_suffix))
            programs.push_back(*entry);
    }
    return programs;
}

uint AppChooser::ChooseApplication(QDBusObjectPath const& handle, QString const&, QString const&, QStringList const& choices, QVariantMap const& options,
    QDBusMessage const& message, QVariantMap&)
{
    auto const path = handle.path();
    if (m_requests.contains(path))
        return PortalFailed;
    auto subject = options.value(QStringLiteral("filename")).toString();
    if (subject.isEmpty())
        subject = QUrl(options.value(QStringLiteral("uri")).toString()).toDisplayString();
    if (subject.size() > 100)
        subject = subject.left(100) + QChar(0x2026);

    message.setDelayedReply(true);
    auto& request = m_requests[path];
    request.message = message;
    request.dialog = std::make_unique<OpenWithDialog>(subject, Programs(choices), m_launcher.Entries());
    request.dialog->Select(options.value(QStringLiteral("last_choice")).toString() + s_suffix);
    connect(request.dialog.get(), &QDialog::finished, this, [this, path](int result) { Finish(path, result == QDialog::Accepted); }, Qt::QueuedConnection);
    request.handle = std::make_unique<PortalHandle>(path, false);
    connect(request.handle.get(), &PortalHandle::CloseRequested, request.dialog.get(), &QDialog::reject, Qt::QueuedConnection);
    request.dialog->show();
    return PortalSuccess; // not sent
}

void AppChooser::UpdateChoices(QDBusObjectPath const& handle, QStringList const& choices)
{
    if (auto const it = m_requests.find(handle.path()); it != m_requests.end())
        it->second.dialog->SetSuitable(Programs(choices));
}

void AppChooser::Finish(QString const& path, bool accepted)
{
    auto const it = m_requests.find(path);
    if (it == m_requests.end())
        return;
    auto const& request = it->second;
    QVariantMap results;
    auto id = request.dialog->Chosen();
    if (accepted && !id.isEmpty()) {
        if (id.endsWith(s_suffix))
            id.chop(s_suffix.size());
        results.insert(QStringLiteral("choice"), id);
    }
    uint const response = results.isEmpty() ? PortalCancelled : PortalSuccess;
    QDBusConnection::sessionBus().send(request.message.createReply({ response, results }));
    m_requests.erase(it);
}

}
