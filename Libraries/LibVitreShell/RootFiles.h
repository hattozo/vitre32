// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QString>

#include <functional>
#include <memory>

class QProcess;
class QWidget;

namespace Vitre {

// Changes files that only an administrator may change. The program of the same
// name runs as root for as long as this object lives, and asks for the password
// once, when it is needed for the first time. Everything is one line of JSON:
// see Applications/FileManager/RootFiles.cpp.
class RootFiles final : public QObject {
    Q_OBJECT
public:
    // `purpose` completes "To ..., type your password."
    RootFiles(QWidget* parent, QString purpose);
    ~RootFiles() override;

    // Whether the user lacks the permission, and an administrator has it.
    static bool IsNeededIn(QString const& directory); // to make files there
    static bool IsNeededFor(QString const& path);     // to move, rename or delete it
    static bool IsNeededToRead(QString const& path);
    static bool IsNeededToWrite(QString const& path); // which may not exist yet

    // Returns false if the user didn't want to, and does not ask again then.
    bool Start();
    // Waits for the answer, while windows go on. What else arrives goes to
    // `event`. The answer has an "error", which is empty if it worked, and
    // "declined" without a password.
    QJsonObject Run(QJsonObject const& request, std::function<void(QJsonObject const&)> const& event = {});
    void Send(QJsonObject const&);
    // Shortcuts for those that everyone needs. They return the error, which is a
    // space if the user didn't want to.
    QString Write(QString const& path, QByteArray const& text);
    // To a name that is still free. `adopt`: it gets the owner of its directory.
    QString Move(QString const& from, QString const& to, bool adopt = false);
    QString Trash(QString const& path, QString& inTrash); // into the user's own Recycle Bin
    QString Delete(QStringList const& paths);
    QString Make(QString const& path, bool folder);
    QString SetPermissions(QString const& path, int mode);

    // In a window that belongs to root as a whole, for folders that the user can't
    // even look into.
    static void OpenWindow(QWidget* parent, QString const& directory);
    // Whether this is one. It has to say so once, at the start.
    static bool IsWindow();
    static void BecomeWindow();
    // There, only a few of our own programs run as root. The others are started by
    // the window that asked for the password, as the user. Returns false if this
    // is no such window.
    static bool StartFromWindow(QStringList const& command, QString const& directory, QString const& id);

private:
    QString Try(QJsonObject const& request, QJsonObject* answer = nullptr);

    QPointer<QWidget> m_parent;
    QString const m_purpose;
    std::unique_ptr<QProcess> m_process;
    bool m_declined { false };
};

}
