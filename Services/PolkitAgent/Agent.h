// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QDBusMessage>
#include <QDBusVirtualObject>
#include <QPointer>

#include <deque>

namespace Vitre {

class PasswordDialog;

// Answers polkit when a program may only do something with the password of an
// administrator, as org.freedesktop.PolicyKit1.AuthenticationAgent. One question
// at a time.
class Agent final : public QDBusVirtualObject {
    Q_OBJECT
public:
    Agent();
    // Asks polkit to come to us, and again whenever it starts anew.
    void Register();

    QString introspect(QString const& path) const override;
    bool handleMessage(QDBusMessage const&, QDBusConnection const&) override;

private:
    struct Question {
        QString message;
        QString icon;
        QString action;
        QMap<QString, QString> details;
        QString cookie;
        QStringList administrators;
        QDBusMessage call;
    };
    void Next();
    bool AskFor(Question const&, bool& isCancelled);
    bool IsPolkit(QString const& sender) const;

    std::deque<Question> m_questions;
    QString m_current; // the cookie of what is asked now
    bool m_isAsking { false };
    bool m_isWithdrawn { false };
    QPointer<PasswordDialog> m_dialog;
};

}
