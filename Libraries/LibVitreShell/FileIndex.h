// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreIndex/Protocol.h>

#include <QLocalSocket>
#include <QObject>
#include <QStringList>
#include <QTimer>

namespace Vitre {

// Asks FileIndexer, which knows the names of all files, and starts it if it isn't there.
// While one of these is connected, the service looks for changes more often, so connect
// only while someone searches.
class FileIndex final : public QObject {
    Q_OBJECT
public:
    using Options = Index::Query;
    struct Request {
        QString text;
        std::uint32_t options { 0 };
        Index::Sort sort { Index::Sort::Name };
        bool isDescending { false };
        QString folder; // or empty for all
    };
    struct Result {
        quint64 count { 0 };     // of all that was found
        double milliseconds { 0 };
        bool isCovered { false }; // whether the index knows the folder, and all of it
        QList<Index::Row> rows;   // the first ones
    };

    explicit FileIndex(QObject* parent = nullptr);
    ~FileIndex() override;

    // Not if the user has turned it off, nor in most tests.
    static bool IsPossible();
    void Connect();
    void Close();
    bool IsConnected() const { return m_socket.state() == QLocalSocket::ConnectedState; }

    // Found() has the answer, but only to the last one.
    void Search(Request const&);
    void Rebuild(); // all of it, from the disks
    void AskForRows(quint32 first, quint32 count); // of the last search
    quint64 Files() const { return m_files; }
    quint64 Folders() const { return m_folders; }
    bool IsReady() const { return m_isReady; } // knows all files

Q_SIGNALS:
    void Found(Result const&);
    void RowsCame(quint32 first, QList<Index::Row> const&);
    void StatusChanged();
    void Changed(); // the files are others, so searching again may find more
    void Failed();  // there is no service, nor can it be started

private:
    void Try();
    void Read();
    void Send(Index::Writer&);

    QLocalSocket m_socket;
    QTimer m_retry;
    int m_tries { 0 };
    bool m_isWanted { false };
    std::optional<Request> m_waiting; // until it is connected
    std::string m_buffer;
    quint32 m_number { 0 };
    quint64 m_files { 0 };
    quint64 m_folders { 0 };
    bool m_isReady { false };
};

}
