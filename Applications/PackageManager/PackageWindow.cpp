// SPDX-License-Identifier: BSD-2-Clause
#include "PackageWindow.h"

#include "RepositoryDialog.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/FileDialog.h>
#include <LibVitreShell/HelpMenu.h>
#include <LibVitreShell/HumanSize.h>

#include <QFileInfo>
#include <QUrl>
#include <QTimer>
#include <QDropEvent>
#include <QMessageBox>
#include <QMimeData>
#include <QComboBox>
#include <QFontDatabase>
#include <QFrame>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMenuBar>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPointer>
#include <QProcess>
#include <QPushButton>
#include <QStatusBar>
#include <QTabBar>
#include <QTabWidget>
#include <QDir>
#include <QMenu>
#include <QTreeView>
#include <QVBoxLayout>

namespace Vitre {

using Action = PackageBackend::Action;

namespace {

// Says why it is empty.
class PackageView final : public QTreeView {
public:
    explicit PackageView(QString const& message)
        : m_message(message)
    {
    }

protected:
    void paintEvent(QPaintEvent* event) override
    {
        QTreeView::paintEvent(event);
        if (model()->rowCount() > 0)
            return;
        QPainter painter(viewport());
        painter.setPen(palette().color(QPalette::Text));
        painter.drawText(viewport()->rect().adjusted(8, 8, -8, -8), int(Qt::AlignTop) | Qt::AlignLeft | Qt::TextWordWrap, m_message);
    }

private:
    QString const& m_message;
};

}

PackageWindow::PackageWindow()
    : m_backends(PackageBackend::Available())
    , m_text(new QLineEdit)
    , m_title(new QLabel)
    , m_summary(new QLabel)
    , m_showRow(new QWidget)
    , m_show(new QComboBox)
    , m_check(new QPushButton(tr("Chec&k Now")))
    , m_details(new QPushButton(tr("&Details...")))
    , m_act(new QPushButton)
    , m_status(new QLabel)
{
    setWindowTitle(tr("Package Manager"));
    setWindowIcon(QIcon::fromTheme(QStringLiteral("system-software-update")));
    resize(560, 400);

    auto* tabs = new QTabWidget;
    char const* const names[] = { "installed", "available", "updates" };
    for (int i = 0; i < 3; ++i) {
        auto& list = m_lists[i];
        list.model = new PackageModel(this);
        list.filter = new PackageFilter(*list.model, this);
        list.view = new PackageView(list.message);
        auto* view = list.view;
        view->setObjectName(QLatin1String(names[i]));
        view->setModel(list.filter);
        view->setRootIsDecorated(false);
        view->setUniformRowHeights(true);
        view->setAllColumnsShowFocus(true);
        view->setIconSize({ 16, 16 });
        view->setSelectionMode(QAbstractItemView::ExtendedSelection);
        view->setSortingEnabled(true);
        // What was found is best left in the order of the package manager.
        view->sortByColumn(i == Available ? -1 : int(PackageModel::Name), Qt::AscendingOrder);
        view->header()->setStretchLastSection(false);
        view->header()->setSectionResizeMode(PackageModel::Name, QHeaderView::Stretch);
        view->setColumnWidth(PackageModel::Version, i == Updates ? 200 : 130);
        view->setColumnWidth(PackageModel::Size, 70);
        view->setColumnWidth(PackageModel::Source, 80);
        view->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(view->selectionModel(), &QItemSelectionModel::selectionChanged, this, &PackageWindow::UpdateDescription);
        connect(view, &QTreeView::activated, this, &PackageWindow::ShowDetails);
        connect(view, &QWidget::customContextMenuRequested, this, [this, view](QPoint at) {
            if (!view->indexAt(at).isValid())
                return;
            auto* menu = new QMenu(this);
            menu->setAttribute(Qt::WA_DeleteOnClose);
            menu->addActions({ m_actAction, m_detailsAction });
            menu->setDefaultAction(m_detailsAction);
            menu->popup(view->viewport()->mapToGlobal(at));
        });
        auto* page = new QWidget;
        auto* layout = new QVBoxLayout(page);
        layout->setContentsMargins(6, 6, 6, 6);
        layout->addWidget(view);
        tabs->addTab(page, QString());
    }
    // It can't be known without asking a server, as it is not in all formats.
    m_lists[Available].view->setColumnHidden(PackageModel::Size, true);
    m_lists[Updates].view->setColumnHidden(PackageModel::Size, true);
    m_tabs = tabs->findChild<QTabBar*>();
    tabs->setTabText(Installed, tr("&Installed"));
    tabs->setTabText(Available, tr("&Get More"));
    tabs->setTabText(Updates, tr("&Updates"));
    m_pages = tabs;

    auto* central = new QWidget;
    auto* layout = new QVBoxLayout(central);
    layout->setContentsMargins(6, 6, 6, 4);
    layout->setSpacing(6);
    auto* top = new QHBoxLayout;
    auto* label = new QLabel(tr("&Find:"));
    label->setBuddy(m_text);
    top->addWidget(label);
    top->addWidget(m_text, 1);
    layout->addLayout(top);
    layout->addWidget(tabs, 1);
    auto title = m_title->font();
    title.setBold(true);
    m_title->setFont(title);
    for (auto* text : { m_title, m_summary }) {
        text->setTextFormat(Qt::PlainText);
        text->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    }
    m_summary->setWordWrap(true);
    m_summary->setAlignment(Qt::AlignTop);
    m_summary->setFixedHeight(2 * fontMetrics().lineSpacing() + 2);
    layout->addWidget(m_title);
    layout->addWidget(m_summary);
    auto* bottom = new QHBoxLayout;
    bottom->setSpacing(6);
    auto* showRow = new QHBoxLayout(m_showRow);
    showRow->setContentsMargins(0, 0, 0, 0);
    showRow->setSpacing(6);
    auto* showLabel = new QLabel(tr("&Show:"));
    showLabel->setBuddy(m_show);
    showRow->addWidget(showLabel);
    showRow->addWidget(m_show);
    m_show->addItem(tr("Programs"), QStringLiteral("Programs"));
    m_show->setItemData(0, tr("What is in the start menu"), Qt::ToolTipRole);
    if (std::any_of(m_backends.begin(), m_backends.end(), [](auto const& backend) { return backend->KnowsExplicit(); })) {
        m_show->addItem(tr("Installed by me"), QStringLiteral("Explicit"));
        m_show->setItemData(1, tr("What was not only installed because other packages need it"), Qt::ToolTipRole);
    }
    m_show->addItem(tr("Everything"), QStringLiteral("Everything"));
    bottom->addWidget(m_showRow);
    bottom->addWidget(m_check);
    bottom->addStretch(1);
    bottom->addWidget(m_details);
    bottom->addWidget(m_act);
    for (auto* button : { m_check, m_details, m_act }) {
        button->setFixedHeight(23);
        button->setMinimumWidth(80);
    }
    layout->addLayout(bottom);
    setCentralWidget(central);
    statusBar()->addWidget(m_status, 1);

    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    auto const apply = [this] {
        auto const what = m_show->currentData().toString();
        using Show = PackageFilter::Show;
        m_lists[Installed].filter->SetShow(what == QLatin1String("Programs") ? Show::Programs : what == QLatin1String("Explicit") ? Show::Explicit : Show::Everything);
    };
    m_show->setCurrentIndex(std::max(0, m_show->findData(QString::fromStdString(settings.Get("PackageManager", "Show").value_or("Programs")))));
    apply();
    connect(m_show, &QComboBox::currentIndexChanged, this, [this, apply] {
        apply();
        auto file = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
        file.Set("PackageManager", "Show", m_show->currentData().toString().toStdString());
        file.Save(XdgPaths::SettingsFile());
        UpdateDescription();
    });
    connect(m_text, &QLineEdit::textChanged, this, &PackageWindow::TextChanged);
    // Without waiting. From the installed ones, it goes on to all others.
    connect(m_text, &QLineEdit::returnPressed, this, [this] {
        if (m_page == Available)
            Search();
        else if (m_page == Installed && m_lists[Installed].filter->rowCount() == 0)
            Open(Available);
    });
    m_searchTimer.setSingleShot(true);
    m_searchTimer.setInterval(400);
    connect(&m_searchTimer, &QTimer::timeout, this, &PackageWindow::Search);
    connect(m_check, &QPushButton::clicked, this, &PackageWindow::CheckNow);
    CreateMenus();
    connect(m_details, &QPushButton::clicked, this, &PackageWindow::ShowDetails);
    connect(m_act, &QPushButton::clicked, this, &PackageWindow::Act);
    connect(tabs, &QTabWidget::currentChanged, this, &PackageWindow::ShowPage);

    if (m_backends.empty()) {
        for (int i = 0; i < 3; ++i)
            SetMessage(Page(i), tr("No package manager that this program knows was found."));
        m_text->setEnabled(false);
        m_check->setEnabled(false);
    } else {
        SetMessage(Available, tr("Type what you are looking for above."));
        LoadInstalled();
    }
    ShowPage(Installed);
    m_text->setFocus();
}

void PackageWindow::CreateMenus()
{
    auto* package = menuBar()->addMenu(tr("&Package"));
    m_actAction = package->addAction(QString(), this, &PackageWindow::Act);
    m_detailsAction = package->addAction(tr("&Details..."), this, &PackageWindow::ShowDetails);
    package->addSeparator();
    package->addAction(tr("&Install Package File..."), QKeySequence::Open, this, [this] {
        FileDialog dialog(FileDialog::Mode::OpenSeveral, this);
        QStringList patterns;
        for (auto const& backend : m_backends) {
            for (auto const& ending : backend->FileEndings())
                patterns << QLatin1Char('*') + ending;
        }
        dialog.SetFilters({ { tr("Packages"), patterns }, { tr("All Files"), { QStringLiteral("*") } } });
        if (dialog.exec() == QDialog::Accepted)
            InstallFiles(dialog.Files());
    });
    package->addAction(tr("&Repositories..."), this, [this] {
        RepositoryDialog dialog(m_backends, this);
        dialog.exec();
    });
    package->addSeparator();
    package->addAction(tr("&Close"), QKeySequence(Qt::CTRL | Qt::Key_W), this, &QWidget::close);
    auto* view = menuBar()->addMenu(tr("&View"));
    int number = 0;
    for (auto const& text : { tr("&Installed"), tr("&Get More"), tr("&Updates") }) {
        view->addAction(text, QKeySequence(Qt::CTRL | Qt::Key(Qt::Key_1 + number)), this, [this, number] { Open(Page(number)); });
        ++number;
    }
    view->addSeparator();
    view->addAction(tr("&Find"), QKeySequence(Qt::CTRL | Qt::Key_F), this, [this] {
        m_text->setFocus();
        m_text->selectAll();
    });
    view->addAction(tr("&Refresh"), QKeySequence(Qt::Key_F5), this, [this] {
        if (m_backends.empty())
            return;
        if (m_page == Installed)
            LoadInstalled();
        else if (m_page == Available)
            Search();
        else
            LoadUpdates();
    });
    setAcceptDrops(true);
    AddHelpMenu(*this, tr("Package Manager"));
}

void PackageWindow::Open(Page page) { m_tabs->setCurrentIndex(page); }

void PackageWindow::ShowPage(int page)
{
    m_page = page;
    m_showRow->setVisible(page == Installed);
    m_check->setVisible(page == Updates);
    auto const action = page == Installed ? tr("&Remove...") : page == Available ? tr("&Install...") : tr("Update &All...");
    m_act->setText(action);
    m_actAction->setText(action);
    if (page == Updates && !m_lists[Updates].isLoaded && !m_backends.empty())
        LoadUpdates();
    TextChanged();
    UpdateDescription();
}

// Reading

void PackageWindow::Read(QStringList command, std::function<void(QByteArray const&, QString const&)> done)
{
    if (command.isEmpty()) {
        QMetaObject::invokeMethod(this, [done = std::move(done)] { done({}, {}); }, Qt::QueuedConnection);
        return;
    }
    auto* process = new QProcess(this);
    auto environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("LC_ALL"), QStringLiteral("C.UTF-8"));
    process->setProcessEnvironment(environment);
    connect(process, &QProcess::finished, this, [process, done](int code) {
        process->deleteLater();
        done(process->readAllStandardOutput(), code == 0 ? QString() : QString::fromLocal8Bit(process->readAllStandardError()).trimmed());
    });
    connect(process, &QProcess::errorOccurred, this, [process, done](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart)
            return;
        process->deleteLater();
        done({}, process->errorString());
    });
    process->start(command.takeFirst(), command);
    process->closeWriteChannel();
}

void PackageWindow::SetMessage(Page page, QString const& text)
{
    m_lists[page].message = text;
    m_lists[page].view->viewport()->update();
}

void PackageWindow::Arrived(Page page, int run)
{
    auto& list = m_lists[page];
    if (run != list.run || --list.waiting > 0)
        return;
    // What was selected stays so, if it is still there.
    QStringList selected;
    for (auto const& index : list.view->selectionModel()->selectedRows())
        selected << list.model->Rows()[list.filter->mapToSource(index).row()].package.id;
    list.model->Set(std::exchange(list.rows, {}));
    list.isLoaded = true;
    for (int row = 0; row < list.filter->rowCount() && !selected.isEmpty(); ++row) {
        auto const index = list.filter->index(row, 0);
        if (selected.contains(list.model->Rows()[list.filter->mapToSource(index).row()].package.id))
            list.view->selectionModel()->select(index, QItemSelectionModel::Select | QItemSelectionModel::Rows);
    }
    if (page == Updates)
        m_tabs->setTabText(Updates, list.model->rowCount() ? tr("&Updates (%1)").arg(list.model->rowCount()) : tr("&Updates"));
    list.view->viewport()->update();
    UpdateDescription();
}

void PackageWindow::LoadInstalled()
{
    auto& list = m_lists[Installed];
    int const run = ++list.run;
    list.rows.clear();
    list.waiting = int(m_backends.size());
    if (!list.isLoaded)
        SetMessage(Installed, tr("Reading the list of installed packages..."));
    for (auto const& backend : m_backends) {
        Read(backend->ListInstalled(), [this, run, backend = backend.get()](QByteArray const& output, QString const& error) {
            auto& list = m_lists[Installed];
            if (run != list.run)
                return;
            QHash<QString, QString> versions;
            for (auto const& package : backend->ParseInstalled(output)) {
                versions.insert(package.id, package.version);
                list.rows.append({ package, backend });
            }
            if (backend->Database() == backend->Id())
                m_versions.insert(backend->Id(), versions);
            SetMessage(Installed, versions.isEmpty() && !error.isEmpty() ? error : tr("Nothing here matches. Press Enter to look for it among everything that can be installed."));
            Read(backend->ListExplicit(), [this, run, backend](QByteArray const& names, QString const&) {
                auto& list = m_lists[Installed];
                if (run != list.run)
                    return;
                auto const all = backend->ParseExplicit(names);
                QSet<QString> const wanted(all.begin(), all.end());
                for (auto& row : list.rows)
                    row.package.isExplicit = row.package.isExplicit || (row.backend == backend && wanted.contains(row.package.id));
                FindPrograms(*backend, run);
            });
        });
    }
}

// Those with an entry in the start menu, whose name and icon say more to people
// than those of the package.
void PackageWindow::FindPrograms(PackageBackend const& backend, int run)
{
    QStringList files;
    QHash<QString, DesktopEntry> entries;
    for (auto const& entry : m_launcher.Entries()) {
        auto const file = QString::fromStdString(entry.path.string());
        if (entry.hidden || file.isEmpty() || file.startsWith(QDir::homePath()))
            continue;
        files << file;
        entries.insert(file, entry);
    }
    Read(files.isEmpty() ? QStringList {} : backend.FindOwners(files), [this, run, &backend, entries](QByteArray const& output, QString const&) {
        auto& list = m_lists[Installed];
        if (run != list.run)
            return;
        QHash<QString, QList<DesktopEntry>> programs;
        auto const owners = backend.ParseOwners(output);
        for (auto it = owners.begin(); it != owners.end(); ++it) {
            if (entries.contains(it.key()))
                programs[it.value()] << entries.value(it.key());
        }
        for (auto& row : list.rows) {
            if (row.backend != &backend || !programs.contains(row.package.id))
                continue;
            auto const& own = programs[row.package.id];
            row.package.isProgram = true;
            row.package.icon = QString::fromStdString(own.first().icon);
            if (own.size() == 1) {
                row.package.title = QString::fromStdString(own.first().name);
            } else if (row.package.title == row.package.id) {
                // "LibreOffice" with many parts: the package's name says it best.
                for (auto const& entry : own) {
                    if (QString::fromStdString(entry.name).compare(row.package.id, Qt::CaseInsensitive) == 0)
                        row.package.title = QString::fromStdString(entry.name);
                }
            }
        }
        Arrived(Installed, run);
    });
}

void PackageWindow::TextChanged()
{
    if (m_page != Available) {
        Current().filter->SetText(m_text->text());
        UpdateDescription();
    } else if (m_text->text().simplified() != m_searched) {
        m_searchTimer.start();
    }
}

void PackageWindow::Search()
{
    m_searchTimer.stop();
    auto const text = m_text->text().simplified();
    auto& list = m_lists[Available];
    int const run = ++list.run;
    m_searched = text;
    list.rows.clear();
    if (text.size() < 2) {
        list.model->Clear();
        SetMessage(Available, tr("Type what you are looking for above."));
        UpdateDescription();
        return;
    }
    list.waiting = int(m_backends.size());
    // Those of the last search would only be in the way.
    list.model->Clear();
    SetMessage(Available, tr("Searching for \"%1\"...").arg(text));
    UpdateDescription();
    m_status->setText(list.message);
    for (auto const& backend : m_backends) {
        Read(backend->Search(text), [this, run, text, backend = backend.get()](QByteArray const& output, QString const&) {
            auto& list = m_lists[Available];
            if (run != list.run)
                return;
            auto const versions = m_versions.value(backend->Database());
            QList<PackageModel::Row> exact;
            QList<PackageModel::Row> named;
            QList<PackageModel::Row> rest;
            for (auto package : backend->ParseFound(output)) {
                package.isInstalled = package.isInstalled || versions.contains(package.id);
                auto const has = [&](QString const& name) { return name.contains(text, Qt::CaseInsensitive); };
                bool const isExact = package.id.compare(text, Qt::CaseInsensitive) == 0 || package.title.compare(text, Qt::CaseInsensitive) == 0;
                (isExact ? exact : has(package.id) || has(package.title) ? named : rest).append({ package, backend });
            }
            // The best ones first, whichever package manager has them.
            // Those that were built already come before those of the AUR.
            qsizetype at = 0;
            while (backend->Id() == QLatin1String("aur") && at < list.rows.size() && list.rows[at].package.id.compare(text, Qt::CaseInsensitive) == 0)
                ++at;
            for (auto const& row : exact)
                list.rows.insert(at, row);
            list.rows += named + rest;
            // One may take much longer than the others.
            if (list.waiting > 1) {
                if (!list.rows.isEmpty())
                    list.model->Set(list.rows);
                UpdateDescription();
                m_status->setText(tr("Searching for \"%1\"...").arg(text));
            } else {
                SetMessage(Available, tr("Nothing was found for \"%1\".").arg(text));
            }
            Arrived(Available, run);
        });
    }
}

void PackageWindow::LoadUpdates()
{
    auto& list = m_lists[Updates];
    int const run = ++list.run;
    list.rows.clear();
    list.model->Clear();
    list.waiting = int(m_backends.size());
    SetMessage(Updates, tr("Looking for updates..."));
    for (auto const& backend : m_backends) {
        Read(backend->ListUpdates(), [this, run, backend = backend.get()](QByteArray const& output, QString const& error) {
            auto& list = m_lists[Updates];
            if (run != list.run)
                return;
            auto const versions = m_versions.value(backend->Database());
            for (auto package : backend->ParseUpdates(output)) {
                if (package.version.isEmpty())
                    package.version = versions.value(package.id);
                list.rows.append({ package, backend });
            }
            // Many tell that there are none, or that there are some, with an exit
            // code that looks like an error.
            if (list.rows.isEmpty() && error.contains(QLatin1String("rror")))
                SetMessage(Updates, tr("Updates could not be looked for:\n\n%1").arg(error));
            else if (!list.message.startsWith(tr("Updates could not")))
                SetMessage(Updates, tr("Everything is up to date."));
            Arrived(Updates, run);
        });
    }
}

// Some have to fetch their lists as root first.
void PackageWindow::CheckNow()
{
    QList<PackageStep> steps;
    for (auto const& backend : m_backends) {
        if (!backend->Perform(Action::Refresh, {}).isEmpty())
            steps << PackageStep { backend.get(), Action::Refresh, {} };
    }
    if (!steps.isEmpty()) {
        ChangeDialog dialog(steps, m_versions, this);
        if (dialog.exec() != QDialog::Accepted)
            return;
    }
    LoadUpdates();
}

// The selected ones

QList<PackageModel::Row> PackageWindow::Selection() const
{
    auto const& list = m_lists[m_page];
    QList<PackageModel::Row> rows;
    for (auto const& index : list.view->selectionModel()->selectedRows())
        rows << list.model->Rows()[list.filter->mapToSource(index).row()];
    return rows;
}

void PackageWindow::UpdateDescription()
{
    auto const& list = Current();
    auto const selection = Selection();
    if (selection.size() == 1) {
        auto const& package = selection.first().package;
        m_title->setText(package.title == package.id ? package.id : tr("%1 (%2)").arg(package.title, package.id));
        m_summary->setText(m_page == Available && package.isInstalled ? tr("%1 This is installed already.").arg(package.summary) : package.summary);
    } else {
        m_title->setText(selection.isEmpty() ? QString() : tr("%1 packages").arg(selection.size()));
        m_summary->clear();
    }
    bool canAct = false;
    if (m_page == Updates)
        canAct = list.model->rowCount() > 0;
    else
        canAct = std::any_of(selection.begin(), selection.end(), [this](auto const& row) { return row.package.isInstalled == (m_page == Installed); });
    m_act->setEnabled(canAct);
    m_actAction->setEnabled(canAct);
    m_details->setEnabled(selection.size() == 1);
    m_detailsAction->setEnabled(selection.size() == 1);

    QStringList names;
    for (auto const& backend : m_backends)
        names << backend->Name();
    qint64 bytes = 0;
    for (auto const& row : selection)
        bytes += std::max<qint64>(0, row.package.size);
    auto text = tr("%1 package(s)").arg(QLocale().toString(list.filter->rowCount()));
    if (!selection.isEmpty())
        text += tr(", %1 selected").arg(selection.size()) + (bytes > 0 ? QStringLiteral(" (%1)").arg(HumanSize(bytes)) : QString());
    m_status->setText(text + QStringLiteral("  -  ") + names.join(QLatin1String(", ")));
}

void PackageWindow::ShowDetails()
{
    auto const selection = Selection();
    if (selection.size() != 1)
        return;
    auto const [package, backend] = selection.first();
    auto* dialog = new QDialog(this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle(tr("%1 Details").arg(package.title));
    dialog->resize(460, 330);
    auto* text = new QPlainTextEdit(tr("Please wait..."));
    text->setReadOnly(true);
    text->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    auto* close = new QPushButton(tr("Close"));
    close->setFixedSize(75, 23);
    close->setDefault(true);
    connect(close, &QPushButton::clicked, dialog, &QDialog::accept);
    auto* layout = new QVBoxLayout(dialog);
    layout->setContentsMargins(11, 11, 11, 11);
    layout->addWidget(text, 1);
    layout->addWidget(close, 0, Qt::AlignRight);
    Read(backend->Describe(package), [text = QPointer(text), backend](QByteArray const& output, QString const& error) {
        if (text)
            text->setPlainText(output.trimmed().isEmpty() ? error : backend->ParseDescription(output));
    });
    dialog->open();
}

void PackageWindow::InstallFiles(QStringList const& paths)
{
    QList<PackageStep> steps;
    QStringList others;
    for (auto const& path : paths) {
        QFileInfo const file(path);
        PackageBackend const* backend = nullptr;
        for (auto const& candidate : m_backends) {
            auto const endings = candidate->FileEndings();
            if (!backend && file.isFile() && std::any_of(endings.begin(), endings.end(), [&](auto const& ending) { return path.endsWith(ending, Qt::CaseInsensitive); }))
                backend = candidate.get();
        }
        if (!backend) {
            others << file.fileName();
            continue;
        }
        auto step = std::find_if(steps.begin(), steps.end(), [&](auto const& other) { return other.backend == backend; });
        if (step == steps.end()) {
            steps << PackageStep { backend, Action::InstallFiles, {} };
            step = steps.end() - 1;
        }
        Package package;
        package.id = file.absoluteFilePath();
        package.title = file.fileName();
        step->packages << package;
    }
    if (!others.isEmpty()) {
        QStringList known;
        for (auto const& backend : m_backends) {
            if (!backend->FileEndings().isEmpty())
                known << tr("%1: %2").arg(backend->Name(), backend->FileEndings().join(QLatin1String(", ")));
        }
        QMessageBox::warning(this, tr("Package Manager"), tr("This computer can't install:\n\n%1\n\nThese are no packages, or they are for another system. It installs files of these types:\n\n%2").arg(others.join(QLatin1Char('\n')), known.join(QLatin1Char('\n'))));
    }
    if (!steps.isEmpty())
        Change(steps);
}

void PackageWindow::dragEnterEvent(QDragEnterEvent* event)
{
    if (event->mimeData()->hasUrls())
        event->acceptProposedAction();
}

void PackageWindow::dropEvent(QDropEvent* event)
{
    QStringList paths;
    for (auto const& url : event->mimeData()->urls()) {
        if (url.isLocalFile())
            paths << url.toLocalFile();
    }
    event->acceptProposedAction();
    // Explorer waits until the drag is over.
    if (!paths.isEmpty())
        QTimer::singleShot(0, this, [this, paths] { InstallFiles(paths); });
}

void PackageWindow::Act()
{
    if (!m_act->isEnabled())
        return;
    QList<PackageStep> steps;
    if (m_page == Updates) {
        for (auto const& backend : m_backends) {
            PackageStep step { backend.get(), Action::UpdateAll, {} };
            for (auto const& row : m_lists[Updates].model->Rows()) {
                if (row.backend == backend.get())
                    step.packages << row.package;
            }
            if (!step.packages.isEmpty())
                steps << step;
        }
    } else {
        // Flatpak wants those of each source on their own.
        for (auto const& [package, backend] : Selection()) {
            if (package.isInstalled != (m_page == Installed))
                continue;
            bool const isFlatpak = backend->Id() == QLatin1String("flatpak");
            auto step = std::find_if(steps.begin(), steps.end(), [&](auto const& other) { return other.backend == backend && (!isFlatpak || other.packages.first().source == package.source); });
            if (step == steps.end()) {
                steps << PackageStep { backend, m_page == Installed ? Action::Remove : Action::Install, {} };
                step = steps.end() - 1;
            }
            step->packages << package;
        }
    }
    if (!steps.isEmpty())
        Change(steps);
}

void PackageWindow::Change(QList<PackageStep> const& steps)
{
    ChangeDialog dialog(steps, m_versions, this);
    dialog.exec();
    if (!dialog.HasChanged())
        return;
    LoadInstalled();
    if (m_lists[Available].isLoaded)
        Search();
    if (m_lists[Updates].isLoaded)
        LoadUpdates();
}

}
