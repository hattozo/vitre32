// SPDX-License-Identifier: BSD-2-Clause
#include "FileSearch.h"

#include <LibVitreShell/FileIndex.h>

#include <QCoreApplication>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QThreadPool>

#include <algorithm>

namespace Vitre {

static constexpr int s_mostFiles = 50000;
static constexpr int s_longest = 3000; // milliseconds, for slow disks
static constexpr int s_freshFor = 30000;

FileSearch::FileSearch(QObject* parent)
    : QObject(parent)
    , m_isCancelled(std::make_shared<std::atomic<bool>>(false))
{
}

FileSearch::~FileSearch() { *m_isCancelled = true; }

QStringList FileSearch::Look(QStringList const& folders, std::atomic<bool> const& isCancelled)
{
    QStringList files;
    QElapsedTimer time;
    time.start();
    for (auto const& folder : folders) {
        // No links are followed, as they could lead anywhere.
        QDirIterator it(folder, QDir::AllEntries | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
        while (it.hasNext() && files.size() < s_mostFiles && !isCancelled && time.elapsed() < s_longest)
            files << it.next();
    }
    files.removeDuplicates(); // one of the folders may be in another
    return files;
}

void FileSearch::Refresh()
{
    if (!FileIndex::IsPossible()) {
        UseFolders();
        return;
    }
    m_asked.clear();
    m_answer.clear();
    if (!m_index) {
        m_index = new FileIndex(this);
        connect(m_index, &FileIndex::Found, this, [this](FileIndex::Result const& result) {
            m_answer.clear();
            for (auto const& row : result.rows)
                m_answer << QFile::decodeName(row.path.c_str());
            m_count = qsizetype(result.count);
            Q_EMIT Ready();
        });
        connect(m_index, &FileIndex::Failed, this, [this] {
            m_index->deleteLater();
            m_index = nullptr;
            UseFolders();
        });
    }
    m_index->Connect();
}

void FileSearch::Close()
{
    if (m_index)
        m_index->Close();
}

void FileSearch::UseFolders()
{
    if (m_isBusy || (m_age.isValid() && m_age.elapsed() < s_freshFor))
        return;
    QStringList folders;
    for (auto const place : { QStandardPaths::DocumentsLocation, QStandardPaths::PicturesLocation, QStandardPaths::MusicLocation, QStandardPaths::MoviesLocation, QStandardPaths::DesktopLocation, QStandardPaths::DownloadLocation }) {
        // Without such a folder, it is the home folder, which has far too much.
        auto const folder = QStandardPaths::writableLocation(place);
        if (QFileInfo(folder).isDir() && QDir(folder) != QDir::home() && !folders.contains(folder))
            folders << folder;
    }
    m_isBusy = true;
    QThreadPool::globalInstance()->start([this, folders, isCancelled = m_isCancelled] {
        auto files = Look(folders, *isCancelled);
        if (*isCancelled)
            return;
        QMetaObject::invokeMethod(qApp, [this, isCancelled, files = std::move(files)] {
            if (*isCancelled)
                return;
            m_files = files;
            m_isBusy = false;
            m_age.start();
            Q_EMIT Ready();
        });
    });
}

QStringList FileSearch::Find(QString const& text, int most)
{
    if (!m_index) {
        auto const found = FindInFolders(text, most);
        m_count = found.size();
        return found;
    }
    if (text != m_asked) {
        m_asked = text;
        using Options = FileIndex::Options;
        m_index->Search({ text, Options::NoHidden | Options::OnlyOfUser | Options::FromStart, Index::Sort::Best, false, {} });
        // Until the answer comes, what of the last one still fits
        auto const words = text.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        m_answer.removeIf([&](QString const& path) {
            auto const name = QStringView(path).mid(path.lastIndexOf(QLatin1Char('/')) + 1);
            return !std::ranges::all_of(words, [&](auto const& word) { return name.contains(word, Qt::CaseInsensitive); });
        });
        m_count = m_answer.size();
    }
    return m_answer.mid(0, most);
}

QStringList FileSearch::FindInFolders(QString const& text, int most) const
{
    auto const words = text.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (words.isEmpty())
        return {};
    QStringList first;
    QStringList others;
    for (auto const& path : m_files) {
        auto const name = QStringView(path).mid(path.lastIndexOf(QLatin1Char('/')) + 1);
        if (!std::ranges::all_of(words, [&](auto const& word) { return name.contains(word, Qt::CaseInsensitive); }))
            continue;
        (name.startsWith(text, Qt::CaseInsensitive) ? first : others) << path;
        if (first.size() >= most)
            break;
    }
    return (first + others).mid(0, most);
}

}
