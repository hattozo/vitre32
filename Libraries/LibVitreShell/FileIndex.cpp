// SPDX-License-Identifier: BSD-2-Clause
#include "FileIndex.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>

#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QProcess>

namespace Vitre {

static QString Program() { return QCoreApplication::applicationDirPath() + QStringLiteral("/FileIndexer"); }

FileIndex::FileIndex(QObject* parent)
    : QObject(parent)
{
    connect(&m_socket, &QLocalSocket::connected, this, [this] {
        m_retry.stop();
        m_buffer.clear();
        if (m_waiting)
            Search(*m_waiting);
    });
    connect(&m_socket, &QLocalSocket::readyRead, this, &FileIndex::Read);
    connect(&m_socket, &QLocalSocket::disconnected, this, [this] {
        // It may have ended, for example as another one takes over.
        if (m_isWanted) {
            m_tries = 0;
            m_retry.start();
        }
    });
    m_retry.setInterval(20);
    connect(&m_retry, &QTimer::timeout, this, &FileIndex::Try);
}

FileIndex::~FileIndex() { Close(); }

bool FileIndex::IsPossible()
{
    if (!qEnvironmentVariableIsEmpty("VITRE_NO_INDEX") || Index::SocketPath().empty() || !QFileInfo(Program()).isExecutable())
        return false;
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile());
    return !settings || settings->GetBool("Search", "Index").value_or(true);
}

void FileIndex::Connect()
{
    if (m_isWanted)
        return;
    m_isWanted = true;
    m_tries = 0;
    Try();
}

void FileIndex::Try()
{
    if (m_socket.state() == QLocalSocket::ConnectedState || m_socket.state() == QLocalSocket::ConnectingState)
        return;
    if (m_tries == 1 && !QProcess::startDetached(Program(), {}))
        m_tries = 1000;
    if (++m_tries > 250) { // five seconds
        m_isWanted = false;
        m_retry.stop();
        Q_EMIT Failed();
        return;
    }
    m_retry.start();
    m_socket.connectToServer(QFile::decodeName(Index::SocketPath().c_str()));
}

void FileIndex::Close()
{
    m_isWanted = false;
    m_waiting.reset();
    m_retry.stop();
    m_socket.abort();
}

void FileIndex::Rebuild()
{
    if (!IsConnected())
        return;
    Index::Writer message(Index::Message::Rebuild);
    Send(message);
    m_socket.flush();
    Close();
    m_isReady = false;
    m_files = m_folders = 0;
    Q_EMIT StatusChanged();
    // It ends, and SessionManager or this starts the next one.
    QTimer::singleShot(1500, this, &FileIndex::Connect);
}

void FileIndex::Send(Index::Writer& message)
{
    auto const& data = message.Data();
    m_socket.write(data.data(), qint64(data.size()));
}

void FileIndex::Search(Request const& request)
{
    m_waiting = request;
    if (!IsConnected()) {
        Connect();
        return;
    }
    Index::Writer message(Index::Message::Search);
    message.Put(++m_number);
    message.Put(request.options);
    message.Put(std::uint8_t(request.sort));
    message.Put(std::uint8_t(request.isDescending));
    message.Put(std::string_view(request.text.toStdString()));
    message.Put(std::string_view(QFile::encodeName(request.folder).toStdString()));
    Send(message);
}

void FileIndex::AskForRows(quint32 first, quint32 count)
{
    if (!IsConnected())
        return;
    Index::Writer message(Index::Message::Rows);
    message.Put(m_number);
    message.Put(first);
    message.Put(count);
    Send(message);
}

void FileIndex::Read()
{
    auto const data = m_socket.readAll();
    m_buffer.append(data.constData(), std::size_t(data.size()));
    std::optional<std::string> message;
    while (Index::TakeMessage(m_buffer, message) && message) {
        Index::Reader reader(*message);
        auto const list = [](std::vector<Index::Row>&& rows) { return QList<Index::Row>(std::make_move_iterator(rows.begin()), std::make_move_iterator(rows.end())); };
        switch (Index::Message(reader.Get<std::uint8_t>())) {
        case Index::Message::Status:
            m_files = reader.Get<std::uint64_t>();
            m_folders = reader.Get<std::uint64_t>();
            m_isReady = reader.Get<std::uint8_t>();
            Q_EMIT StatusChanged();
            break;
        case Index::Message::Found: {
            auto const number = reader.Get<std::uint32_t>();
            Result result;
            result.count = reader.Get<std::uint64_t>();
            result.milliseconds = reader.Get<std::uint32_t>() / 1000.0;
            result.isCovered = reader.Get<std::uint8_t>();
            result.rows = list(reader.Rows());
            if (number == m_number)
                Q_EMIT Found(result);
            break;
        }
        case Index::Message::RowsAre: {
            auto const number = reader.Get<std::uint32_t>();
            auto const first = reader.Get<std::uint32_t>();
            auto const rows = list(reader.Rows());
            if (number == m_number)
                Q_EMIT RowsCame(first, rows);
            break;
        }
        case Index::Message::Changed:
            Q_EMIT Changed();
            break;
        default:
            break;
        }
        if (!m_isWanted)
            return; // someone has closed it meanwhile
    }
}

}
