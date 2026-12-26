// SPDX-License-Identifier: BSD-2-Clause
#include "PasswordChanger.h"

#include <QSocketNotifier>

#include <array>
#include <sys/wait.h>

namespace Vitre {

PasswordChanger::~PasswordChanger() { Forget(); }

void PasswordChanger::Forget()
{
    for (auto* secret : { &m_old, &m_new }) {
        secret->fill(QLatin1Char('x'));
        secret->clear();
    }
}

void PasswordChanger::Start(QString const& old, QString const& wanted)
{
    if (m_pty)
        return;
    m_old = old;
    m_new = wanted;
    m_line.clear();
    m_said.clear();
    m_newAsked = 0;
    std::string error;
    // Its questions are known in this language only.
    m_pty = PortablePty::Spawn({ .arguments = { "passwd" }, .environment = { { "LC_ALL", "C" }, { "LANGUAGE", "C" } }, .workingDirectory = {} }, error);
    if (!m_pty) {
        Forget();
        QMetaObject::invokeMethod(this, [this, error] { Q_EMIT Failed(QString::fromStdString(error)); }, Qt::QueuedConnection);
        return;
    }
    m_notifier = new QSocketNotifier(m_pty->MasterFd(), QSocketNotifier::Read, this);
    connect(m_notifier, &QSocketNotifier::activated, this, &PasswordChanger::Read);
}

void PasswordChanger::Read()
{
    std::array<char, 1024> buffer;
    auto const count = m_pty->Read(buffer.data(), buffer.size());
    if (count < 0)
        return;
    if (count == 0) {
        // It closes the terminal a moment before it is gone.
        m_notifier->setEnabled(false);
        m_exitTimer.disconnect();
        connect(&m_exitTimer, &QTimer::timeout, this, [this] {
            if (auto const status = m_pty->TryWait()) {
                m_exitTimer.stop();
                End(*status);
            }
        });
        m_exitTimer.start(20);
        return;
    }
    m_line += QByteArray(buffer.data(), count);
    while (m_line.contains('\n')) {
        auto const end = m_line.indexOf('\n');
        auto const text = QString::fromLocal8Bit(m_line.left(end)).trimmed();
        m_line.remove(0, end + 1);
        if (!text.isEmpty() && !text.startsWith(QLatin1String("Changing password for"), Qt::CaseInsensitive))
            m_said << text;
    }
    // A question ends with a colon, and it waits for the answer on that line.
    auto const question = m_line.trimmed().toLower();
    if (!question.endsWith(':') || !question.contains("password"))
        return;
    m_line.clear();
    if (!question.contains("new")) {
        Answer(m_old);
        return;
    }
    // The second time is to be sure. After that, it didn't like the password.
    if (++m_newAsked > 2 || (m_newAsked == 2 && !question.contains("again") && !question.contains("re") && !m_said.isEmpty())) {
        End(1 << 8);
        return;
    }
    Answer(m_new);
}

void PasswordChanger::Answer(QString const& text)
{
    auto line = text.toLocal8Bit() + '\n';
    m_pty->Write(line.constData(), std::size_t(line.size()));
    line.fill('x');
}

void PasswordChanger::End(int status)
{
    Forget();
    m_notifier->setEnabled(false);
    m_notifier->deleteLater();
    m_pty.reset();
    if (WIFEXITED(status) && WEXITSTATUS(status) == 0) {
        Q_EMIT Changed();
    } else if (m_newAsked == 0) {
        Q_EMIT OldIsWrong();
    } else {
        QStringList reasons;
        for (auto text : m_said) {
            // Its last words, which say nothing
            if (text.contains(QLatin1String("password unchanged")) || text.contains(QLatin1String("token manipulation")))
                continue;
            if (text.startsWith(QLatin1String("BAD PASSWORD: ")))
                text = text.mid(14);
            reasons << text;
        }
        reasons.removeDuplicates();
        Q_EMIT Failed(reasons.join(QLatin1Char('\n')));
    }
}

}
