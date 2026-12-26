// SPDX-License-Identifier: BSD-2-Clause
#include "MediaLibrary.h"

#include <LibVitreGlass/GlassBars.h>

#include <QElapsedTimer>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLineEdit>
#include <QStandardPaths>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace Vitre {

static constexpr int s_most = 20000;

MediaLibrary::MediaLibrary()
    : m_places(new QTreeWidget)
    , m_files(new QTreeWidget)
    , m_search(new QLineEdit)
{
    auto back = palette();
    back.setColor(QPalette::Window, GlassContentColor);
    back.setColor(QPalette::Base, GlassContentColor);
    setPalette(back);
    setAutoFillBackground(true);
    m_search->setPlaceholderText(tr("Search"));
    m_search->setClearButtonEnabled(true);
    m_search->setFixedWidth(230);
    auto white = m_search->palette();
    white.setColor(QPalette::Base, Qt::white);
    m_search->setPalette(white);
    for (auto* list : { m_places, m_files }) {
        list->setFrameShape(QFrame::NoFrame);
        list->setPalette(back);
        list->setProperty("vitreExplorer", true);
    }
    m_places->setHeaderHidden(true);
    m_places->setRootIsDecorated(false);
    m_places->setFixedWidth(150);
    m_places->setAccessibleName(tr("Library"));
    auto* top = new QTreeWidgetItem(m_places, { tr("Library") });
    top->setIcon(0, QIcon::fromTheme(QStringLiteral("folder-music")));
    top->setFlags(Qt::ItemIsEnabled);
    for (auto const& [name, icon, place] : { std::tuple { tr("Music"), "audio-x-generic", QStandardPaths::MusicLocation }, { tr("Video"), "video-x-generic", QStandardPaths::MoviesLocation } }) {
        auto* item = new QTreeWidgetItem(top, { name });
        item->setIcon(0, QIcon::fromTheme(QLatin1String(icon)));
        item->setData(0, Qt::UserRole, QStandardPaths::writableLocation(place));
        item->setData(0, Qt::UserRole + 1, place == QStandardPaths::MoviesLocation);
    }
    top->setExpanded(true);
    m_files->setHeaderLabels({ tr("Title"), tr("Album"), tr("Type") });
    m_files->setRootIsDecorated(false);
    m_files->setUniformRowHeights(true);
    m_files->setIconSize({ 16, 16 });
    m_files->setAccessibleName(tr("Files"));
    m_files->header()->resizeSection(0, 260);
    m_files->header()->resizeSection(1, 180);

    auto* right = new QVBoxLayout;
    right->setContentsMargins(0, 3, 0, 0);
    right->setSpacing(3);
    auto* row = new QHBoxLayout;
    row->setContentsMargins(0, 0, 6, 0);
    row->addStretch(1);
    row->addWidget(m_search);
    right->addLayout(row);
    right->addWidget(m_files, 1);
    auto* both = new QHBoxLayout(this);
    both->setContentsMargins(0, 0, 0, 0);
    both->setSpacing(4);
    both->addWidget(m_places);
    both->addLayout(right, 1);

    m_timer.setInterval(0);
    connect(&m_timer, &QTimer::timeout, this, &MediaLibrary::LookFurther);
    connect(m_search, &QLineEdit::textChanged, this, &MediaLibrary::Filter);
    connect(m_places, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem* item) {
        if (item && !item->data(0, Qt::UserRole).toString().isEmpty())
            Look(item->data(0, Qt::UserRole).toString(), item->data(0, Qt::UserRole + 1).toBool());
    });
    connect(m_files, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem* wanted) {
        QStringList files;
        int first = 0;
        for (int i = 0; i < m_files->topLevelItemCount(); ++i) {
            auto const* item = m_files->topLevelItem(i);
            if (item->isHidden())
                continue;
            if (item == wanted)
                first = int(files.size());
            files << item->data(0, Qt::UserRole).toString();
        }
        Q_EMIT Wanted(files, first);
    });
}

void MediaLibrary::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);
    if (!m_places->currentItem())
        m_places->setCurrentItem(m_places->topLevelItem(0)->child(0));
}

void MediaLibrary::Look(QString const& directory, bool isVideo)
{
    m_files->clear();
    m_directory = directory;
    QStringList patterns;
    for (auto const* ending : isVideo ? std::initializer_list<char const*> { "mp4", "mkv", "webm", "avi", "mov", "m4v", "mpg", "mpeg", "ogv", "wmv", "flv" }
                                      : std::initializer_list<char const*> { "mp3", "ogg", "oga", "opus", "flac", "wav", "m4a", "aac", "wma", "aiff", "mka", "mid", "midi" })
        patterns << QStringLiteral("*.") + QLatin1String(ending);
    // Links could lead in a circle.
    m_iterator = std::make_unique<QDirIterator>(directory, patterns, QDir::Files | QDir::Readable, QDirIterator::Subdirectories);
    m_files->setSortingEnabled(false);
    m_timer.start();
}

void MediaLibrary::LookFurther()
{
    QElapsedTimer time;
    time.start();
    while (m_iterator->hasNext() && m_files->topLevelItemCount() < s_most) {
        QFileInfo const file(m_iterator->next());
        auto const folder = file.absolutePath();
        auto* item = new QTreeWidgetItem(m_files, { file.completeBaseName(), folder == m_directory ? QString() : QFileInfo(folder).fileName(), file.suffix().toUpper() });
        item->setData(0, Qt::UserRole, file.absoluteFilePath());
        item->setToolTip(0, file.absoluteFilePath());
        if (time.elapsed() > 15)
            return;
    }
    m_timer.stop();
    m_files->setSortingEnabled(true);
    m_files->sortByColumn(0, Qt::AscendingOrder);
    Filter();
}

void MediaLibrary::Filter()
{
    auto const words = m_search->text().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    for (int i = 0; i < m_files->topLevelItemCount(); ++i) {
        auto* item = m_files->topLevelItem(i);
        auto const text = item->text(0) + QLatin1Char(' ') + item->text(1);
        item->setHidden(!std::ranges::all_of(words, [&](auto const& word) { return text.contains(word, Qt::CaseInsensitive); }));
    }
}

}
