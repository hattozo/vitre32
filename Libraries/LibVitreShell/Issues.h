// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QList>
#include <QObject>
#include <QStringList>
#include <QTimer>

namespace Vitre {

// What the Action Center of Windows 7 tells about: something that the user should
// look at, and a button that helps with it.
struct Issue {
    QString id; // to be quiet about it
    bool isSecurity { false };
    bool isImportant { false }; // red, and otherwise yellow
    QString title;
    QString text;
    QString button;
    QStringList command; // the first part is a program of ours if it has no '/'
    QString place;       // or a page of the Control Panel
};

// Looks for them from time to time, in the background. Nothing is changed and nothing
// is asked of the network.
class IssueWatcher final : public QObject {
    Q_OBJECT
public:
    explicit IssueWatcher(QObject* parent = nullptr);

    QList<Issue> const& Issues() const { return m_issues; } // without those to be quiet about
    void Refresh();

    static QList<Issue> Find();           // takes a moment
    static void Ignore(QString const& id, bool isIgnored = true);
    static QStringList Ignored();
    static void Solve(Issue const&);
    static QList<std::pair<QString, QString>> Kinds(); // all ids, with their names

Q_SIGNALS:
    void Changed();

private:
    QList<Issue> m_issues;
    QTimer m_timer;
    bool m_isLooking { false };
};

}
