// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "MusicFinder.h"

#include <QWidget>

#include <functional>

class QAction;
class QTreeWidget;
class QTreeWidgetItem;

namespace Vitre {

// The page "Media Library" of Media Player 9
class NineLibrary final : public QWidget {
    Q_OBJECT
public:
    struct Commands {
        std::function<void()> openFiles;
        std::function<void()> savePlaylist;
        std::function<void(QStringList const&)> queue; // after what is played
        std::function<QStringList()> nowPlaying;
        std::function<int()> current;
        std::function<void(QStringList const&, int current)> arrange; // what is played
    };
    explicit NineLibrary(Commands);
    void Show(QString const& place); // "Now Playing", "All Music" or "All Video"
    void NowChanged();
    void Search();

Q_SIGNALS:
    void Wanted(QStringList const& files, int first);

protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void showEvent(QShowEvent*) override;

private:
    enum class Place { Now, Music, Artist, Album, Genre, Video, Playlist };
    void FillPlaces();
    void FillFiles();
    QStringList Chosen() const; // all files that are marked
    void UpdateActions();
    bool IsNow() const;
    void Move(int by); // what is marked in the list of now
    void Remove();

    Commands m_commands;
    MusicFinder m_finder;
    QWidget* m_tools;
    QTreeWidget* m_places;
    QTreeWidget* m_files;
    QAction* m_queue;
    QAction* m_info;
    QAction* m_remove;
    QAction* m_up;
    QAction* m_down;
    QString m_count;
    QString m_total;
    QString m_words; // that are searched for
    bool m_isKnown { false };
};

}
