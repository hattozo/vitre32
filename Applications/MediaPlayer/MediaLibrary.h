// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QDirIterator>
#include <QTimer>
#include <QWidget>

#include <memory>

class QLineEdit;
class QTreeWidget;

namespace Vitre {

// The page "Library" of Media Player 11: what is in the user's folders for music and
// videos. It only knows names and folders, and looks anew each time it is opened.
class MediaLibrary final : public QWidget {
    Q_OBJECT
public:
    MediaLibrary();

Q_SIGNALS:
    // All that is shown, and which one the user wants to begin with
    void Wanted(QStringList const& files, int first);

protected:
    void showEvent(QShowEvent*) override;

private:
    void Look(QString const& directory, bool isVideo);
    void LookFurther(); // a few files at a time, so that nothing stands still
    void Filter();

    QTreeWidget* m_places;
    QTreeWidget* m_files;
    QLineEdit* m_search;
    std::unique_ptr<QDirIterator> m_iterator;
    QTimer m_timer;
    QString m_directory;
};

}
