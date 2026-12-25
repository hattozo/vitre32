// SPDX-License-Identifier: BSD-2-Clause
#include "SearchWindow.h"

#include "FolderTree.h"
#include "MainWindow.h"

#include <LibVitreShell/ProgramFile.h>
#include <LibVitreShell/HumanSize.h>

#include <QApplication>
#include <QComboBox>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMenu>
#include <QMenuBar>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QSplitter>
#include <QStatusBar>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <thread>

namespace Vitre {

static constexpr qint64 s_largest = 32 * 1024 * 1024; // of files whose contents are searched

// "*" and "?" as usual; without them, the name only has to contain the text.
static QRegularExpression PatternFor(QString const& name)
{
    bool const hasWildcard = name.contains(QLatin1Char('*')) || name.contains(QLatin1Char('?'));
    auto const pattern = hasWildcard ? QRegularExpression::wildcardToRegularExpression(name) : QRegularExpression::escape(name);
    return QRegularExpression(pattern, QRegularExpression::CaseInsensitiveOption);
}

static bool Contains(QString const& path, QByteArray const& text)
{
    QFile file(path);
    // Devices and pipes would never end.
    if (!QFileInfo(path).isFile() || file.size() > s_largest || !file.open(QIODevice::ReadOnly))
        return false;
    return file.readAll().toLower().contains(text);
}

SearchWindow::SearchWindow(QString const& directory, QString const& name)
    : m_name(new QLineEdit)
    , m_text(new QLineEdit)
    , m_directory(new QComboBox)
    , m_start(new QPushButton(tr("&Search Now")))
    , m_stop(new QPushButton(tr("S&top Search")))
    , m_results(new QTreeWidget)
    , m_status(new QLabel)
{
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowTitle(tr("Search Results"));
    setWindowIcon(QIcon::fromTheme(QStringLiteral("system-search-files")));
    menuBar()->addMenu(tr("&File"))->addAction(tr("&Close"), this, &QWidget::close);

    auto* pane = new QWidget;
    pane->setAutoFillBackground(true);
    pane->setBackgroundRole(QPalette::Base);
    auto* column = new QVBoxLayout(pane);
    column->setContentsMargins(10, 10, 10, 10);
    auto* title = new QLabel(tr("Search for Files and Folders"));
    auto bold = title->font();
    bold.setBold(true);
    title->setFont(bold);
    title->setWordWrap(true);
    column->addWidget(title);
    column->addSpacing(8);
    auto const add = [&](QString const& text, QWidget* widget) {
        auto* label = new QLabel(text);
        label->setWordWrap(true);
        label->setBuddy(widget);
        column->addWidget(label);
        column->addWidget(widget);
        column->addSpacing(6);
    };
    add(tr("Search for files or folders na&med:"), m_name);
    add(tr("&Containing text:"), m_text);
    add(tr("&Look in:"), m_directory);
    QStringList places { directory, QDir::homePath() };
    for (auto const& volume : Volumes())
        places << volume.path;
    places << tr("Browse...");
    places.removeDuplicates();
    for (auto const& place : places)
        m_directory->addItem(place.startsWith(QLatin1Char('/')) ? IconOfPlace(place) : QIcon(), place, place.startsWith(QLatin1Char('/')) ? place : QString());
    m_directory->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    connect(m_directory, &QComboBox::activated, this, [this](int index) {
        if (!m_directory->itemData(index).toString().isEmpty())
            return;
        auto const chosen = QFileDialog::getExistingDirectory(this, tr("Look In"), QDir::homePath());
        if (!chosen.isEmpty())
            m_directory->insertItem(0, IconOfPlace(chosen), chosen, chosen);
        m_directory->setCurrentIndex(0);
    });
    auto* buttons = new QHBoxLayout;
    buttons->addWidget(m_start);
    buttons->addWidget(m_stop);
    column->addLayout(buttons);
    column->addStretch(1);

    m_results->setHeaderLabels({ tr("Name"), tr("In Folder"), tr("Size"), tr("Modified") });
    m_results->setRootIsDecorated(false);
    m_results->setUniformRowHeights(true);
    m_results->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_results->setIconSize({ 16, 16 });
    m_results->header()->resizeSection(0, 170);
    m_results->header()->resizeSection(1, 190);
    m_results->setContextMenuPolicy(Qt::CustomContextMenu);
    auto const pathOf = [](QTreeWidgetItem const* item) { return item->data(0, Qt::UserRole).toString(); };
    connect(m_results, &QTreeWidget::itemActivated, this, [this, pathOf](QTreeWidgetItem* item) { m_launcher.OpenFile(QFileInfo(pathOf(item))); });
    connect(m_results, &QWidget::customContextMenuRequested, this, [this, pathOf](QPoint at) {
        auto const* item = m_results->itemAt(at);
        if (!item)
            return;
        QMenu menu(this);
        bool const isProgram = ProgramTypeOf(QFileInfo(pathOf(item))) != ProgramType::None;
        if (isProgram)
            menu.addAction(tr("&Run"), this, [this, path = pathOf(item)] { m_launcher.OpenFile(QFileInfo(path)); });
        menu.addAction(tr("&Open"), this, [this, isProgram, path = pathOf(item)] { m_launcher.OpenFile(QFileInfo(path), !isProgram); });
        menu.setDefaultAction(menu.actions().first());
        menu.addAction(tr("Open Containing &Folder"), this, [path = pathOf(item)] { (new MainWindow(QFileInfo(path).isDir() ? QFileInfo(path).path() : path))->show(); });
        menu.exec(m_results->viewport()->mapToGlobal(at));
    });

    auto* splitter = new QSplitter;
    splitter->addWidget(pane);
    splitter->addWidget(m_results);
    splitter->setStretchFactor(1, 1);
    splitter->setSizes({ 210, 500 });
    splitter->setChildrenCollapsible(false);
    setCentralWidget(splitter);
    statusBar()->addWidget(m_status, 1);
    resize(720, 480);

    connect(m_start, &QPushButton::clicked, this, &SearchWindow::Start);
    connect(m_stop, &QPushButton::clicked, this, &SearchWindow::Stop);
    for (auto* edit : { m_name, m_text })
        connect(edit, &QLineEdit::returnPressed, this, &SearchWindow::Start);
    m_stop->setEnabled(false);
    m_name->setFocus();
    if (!name.isEmpty()) {
        m_name->setText(name);
        Start();
    }
}

SearchWindow::~SearchWindow() { Stop(); }

void SearchWindow::Start()
{
    Stop();
    if (m_name->text().isEmpty() && m_text->text().isEmpty())
        return;
    m_results->clear();
    m_start->setEnabled(false);
    m_stop->setEnabled(true);
    m_status->setText(tr("Searching..."));
    auto const stopped = m_stopped = std::make_shared<std::atomic<bool>>(false);
    std::thread([self = QPointer<SearchWindow>(this), stopped, directory = m_directory->currentData().toString(), pattern = PatternFor(m_name->text()), text = m_text->text().toUtf8().toLower()] {
        QStringList found;
        QElapsedTimer sinceLast;
        sinceLast.start();
        auto const send = [&](bool isLast) {
            QMetaObject::invokeMethod(qApp, [self, stopped, isLast, paths = std::exchange(found, {})] {
                if (!self || *stopped)
                    return;
                self->Found(paths);
                if (isLast)
                    self->Stop();
            });
            sinceLast.restart();
        };
        // Links are not followed, or this might never end.
        QDirIterator it(directory, QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System, QDirIterator::Subdirectories);
        while (it.hasNext() && !*stopped) {
            auto const file = it.nextFileInfo();
            if (pattern.match(file.fileName()).hasMatch() && (text.isEmpty() || Contains(file.filePath(), text)))
                found << file.filePath();
            if (!found.isEmpty() && (found.size() >= 200 || sinceLast.elapsed() > 200))
                send(false);
        }
        send(true);
    }).detach();
}

void SearchWindow::Stop()
{
    if (m_stopped)
        *m_stopped = true;
    m_stopped.reset();
    m_start->setEnabled(true);
    m_stop->setEnabled(false);
    if (int const count = m_results->topLevelItemCount(); count > 0 || !m_status->text().isEmpty())
        m_status->setText(tr("%1 file(s) found").arg(count));
}

void SearchWindow::Found(QStringList const& paths)
{
    QLocale const locale;
    for (auto const& path : paths) {
        QFileInfo const file(path);
        auto* item = new QTreeWidgetItem(m_results, { file.fileName(), file.path(), file.isDir() ? QString() : HumanSize(file.size()), locale.toString(file.lastModified(), QLocale::ShortFormat) });
        item->setIcon(0, Launcher::IconForFile(file));
        item->setTextAlignment(2, Qt::AlignRight);
        item->setData(0, Qt::UserRole, path);
    }
    m_status->setText(tr("Searching... %1 file(s) found").arg(m_results->topLevelItemCount()));
}

}
