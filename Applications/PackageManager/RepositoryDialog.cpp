// SPDX-License-Identifier: BSD-2-Clause
#include "RepositoryDialog.h"

#include <LibVitreShell/RootDialog.h>

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFile>
#include <QGridLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QProcess>
#include <QPushButton>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace Vitre {

RepositoryDialog::RepositoryDialog(std::vector<std::unique_ptr<PackageBackend>> const& backends, QWidget* parent)
    : QDialog(parent)
    , m_list(new QTreeWidget)
    , m_note(new QLabel)
    , m_remove(new QPushButton(tr("&Remove")))
{
    setWindowTitle(tr("Repositories"));
    for (auto const& backend : backends) {
        if (auto list = RepositoryList::For(backend->Id(), qEnvironmentVariable("VITRE_TEST_ROOT")))
            m_sources.push_back({ backend->Id(), backend->Name(), std::move(list) });
    }
    auto* text = new QLabel(tr("Packages come from these places. Clear a check box to stop using one."));
    text->setWordWrap(true);
    m_list->setObjectName(QStringLiteral("repositories"));
    m_list->setHeaderLabels({ tr("Name"), tr("Address"), tr("For") });
    m_list->setRootIsDecorated(false);
    m_list->setUniformRowHeights(true);
    m_list->header()->setStretchLastSection(false);
    m_list->header()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_list->setColumnWidth(0, 120);
    m_list->setColumnWidth(2, 70);
    m_note->setWordWrap(true);
    auto* add = new QPushButton(tr("&Add..."));
    auto* close = new QPushButton(tr("Close"));
    add->setEnabled(!m_sources.empty());
    auto* buttons = new QHBoxLayout;
    buttons->setSpacing(6);
    buttons->addWidget(add);
    buttons->addWidget(m_remove);
    buttons->addStretch(1);
    buttons->addWidget(close);
    for (auto* button : { add, m_remove, close }) {
        button->setFixedHeight(23);
        button->setMinimumWidth(75);
        button->setAutoDefault(false);
    }
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(11, 11, 11, 11);
    layout->setSpacing(8);
    layout->addWidget(text);
    layout->addWidget(m_list, 1);
    layout->addWidget(m_note);
    layout->addLayout(buttons);
    resize(460, 330); // on a small screen, too

    connect(add, &QPushButton::clicked, this, &RepositoryDialog::Add);
    connect(m_remove, &QPushButton::clicked, this, &RepositoryDialog::Remove);
    connect(close, &QPushButton::clicked, this, &QDialog::accept);
    connect(m_list, &QTreeWidget::itemSelectionChanged, this, &RepositoryDialog::UpdateButtons);
    connect(m_list, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem* item) {
        // Later, as this rebuilds the list that it comes from.
        if (!m_isLoading)
            QMetaObject::invokeMethod(this, [this, item] { Switched(item); }, Qt::QueuedConnection);
    });
    Load();
}

void RepositoryDialog::Load()
{
    m_isLoading = true;
    int const row = m_list->indexOfTopLevelItem(m_list->currentItem());
    m_list->clear();
    m_repositories.clear();
    for (auto const& source : m_sources) {
        for (auto const& repository : source.list->Read()) {
            auto* item = new QTreeWidgetItem(m_list, { repository.title.isEmpty() ? repository.name : repository.title, repository.address, source.name.section(QLatin1Char(' '), 0, 0) });
            item->setData(0, Qt::UserRole, int(m_repositories.size()));
            item->setCheckState(0, repository.isOn ? Qt::Checked : Qt::Unchecked);
            item->setToolTip(0, repository.name);
            item->setToolTip(1, repository.address);
            if (repository.isVital) // it can be selected, but stays on
                item->setFlags(item->flags() & ~Qt::ItemIsUserCheckable);
            m_repositories << repository;
        }
    }
    m_list->setCurrentItem(m_list->topLevelItem(std::clamp(row, 0, std::max(0, m_list->topLevelItemCount() - 1))));
    m_isLoading = false;
    UpdateButtons();
}

Repository const* RepositoryDialog::Selected() const
{
    auto const* item = m_list->currentItem();
    int const index = item ? item->data(0, Qt::UserRole).toInt() : -1;
    return index >= 0 && index < m_repositories.size() ? &m_repositories[index] : nullptr;
}

void RepositoryDialog::UpdateButtons()
{
    auto const* repository = Selected();
    m_remove->setEnabled(repository && !repository->isVital);
    m_note->setText(repository && repository->isVital
            ? tr("This one belongs to the system, which can't be updated without it.")
            : tr("Whoever runs a repository can change anything on this computer with its packages. Only use those that you trust."));
}

// Asks, and does it with the password if that is needed.
bool RepositoryDialog::Perform(QString const& title, QString const& question, RepositoryChange const& change, bool isRisky)
{
    if (!change.error.isEmpty()) {
        QMessageBox::warning(this, title, change.error);
        return false;
    }
    QMessageBox box(isRisky ? QMessageBox::Warning : QMessageBox::Question, title, question, QMessageBox::Ok | QMessageBox::Cancel, this);
    auto lines = change.Describe();
    if (lines.size() > 14)
        lines = lines.mid(0, 13) << QStringLiteral("...");
    box.setInformativeText(tr("This is what changes:") + QStringLiteral("\n\n") + lines.join(QLatin1Char('\n')));
    box.setTextFormat(Qt::PlainText);
    box.setDefaultButton(isRisky ? QMessageBox::Cancel : QMessageBox::Ok);
    if (box.exec() != QMessageBox::Ok)
        return false;

    QTemporaryDir directory; // only for this user
    QStringList command { QStringLiteral("sh"), QStringLiteral("-c") };
    // The old file stays beside it. Writing into it keeps its owner and mode.
    QString script = QStringLiteral("set -e\n");
    QStringList arguments { QStringLiteral("sh") };
    auto const root = qEnvironmentVariable("VITRE_TEST_ROOT");
    for (auto const& file : change.files) {
        auto const next = directory.filePath(QString::number(arguments.size()));
        if (QFile out(next); !out.open(QIODevice::WriteOnly) || out.write(file.after.toUtf8()) < 0) {
            QMessageBox::warning(this, title, tr("There is no space left for temporary files."));
            return false;
        }
        // pacman does nothing at all with a file that it doesn't understand.
        if (file.path == QLatin1String("/etc/pacman.conf") && root.isEmpty() && !QStandardPaths::findExecutable(QStringLiteral("pacman-conf")).isEmpty()) {
            QProcess check;
            check.start(QStringLiteral("pacman-conf"), { QStringLiteral("--config"), next });
            if (!check.waitForFinished(10000) || check.exitCode() != 0 || !check.readAllStandardError().trimmed().isEmpty()) {
                QMessageBox::warning(this, title, tr("pacman would not understand the new file, so nothing was changed."));
                return false;
            }
        }
        int const at = int(arguments.size());
        arguments << root + file.path << next;
        if (!file.before.isEmpty())
            script += QStringLiteral("cp -p -- \"$%1\" \"$%1.before-vitre32\"\n").arg(at);
        script += file.after.isEmpty() ? QStringLiteral("rm -- \"$%1\"\n").arg(at) : QStringLiteral("cat -- \"$%2\" > \"$%1\"\n").arg(at).arg(at + 1);
    }
    if (!change.command.isEmpty()) {
        script += QStringLiteral("shift %1\n\"$@\"\n").arg(arguments.size() - 1);
        arguments += change.command;
    }
    command << script;
    command += arguments;
    if (!change.needsRoot) {
        QProcess process;
        process.start(command.takeFirst(), command);
        if (!process.waitForFinished(60000) || process.exitCode() != 0) {
            QMessageBox::warning(this, title, QString::fromUtf8(process.readAllStandardError()));
            return false;
        }
    } else if (!RootDialog::Run(this, title, tr("change the repositories"), command)) {
        return false;
    }
    m_hasChanged = true;
    return true;
}

void RepositoryDialog::Switched(QTreeWidgetItem* item)
{
    int const index = m_list->indexOfTopLevelItem(item) < 0 ? -1 : item->data(0, Qt::UserRole).toInt();
    if (index < 0 || index >= m_repositories.size())
        return;
    auto const repository = m_repositories[index];
    bool const on = item->checkState(0) == Qt::Checked;
    if (on == repository.isOn)
        return;
    for (auto const& source : m_sources) {
        if (source.id != repository.manager)
            continue;
        auto const question = on ? tr("Do you want to use the repository \"%1\"?").arg(repository.name)
                                 : tr("Do you want to stop using the repository \"%1\"? Packages from it stay, but get no updates.").arg(repository.name);
        // Those are for people who help the distribution to find mistakes.
        bool const isTesting = on && repository.name.contains(QLatin1String("testing"));
        bool const done = Perform(windowTitle(), isTesting ? question + QStringLiteral("\n\n") + tr("It has packages that were not tested enough yet.") : question, source.list->Switch(repository, on), isTesting);
        Load();
        if (auto const note = source.list->NoteAfterwards(); done && on && !note.isEmpty())
            m_note->setText(note);
    }
}

void RepositoryDialog::Remove()
{
    auto const* selected = Selected();
    if (!selected || selected->isVital)
        return;
    auto const repository = *selected;
    for (auto const& source : m_sources) {
        if (source.id != repository.manager)
            continue;
        if (Perform(windowTitle(), tr("Do you want to remove the repository \"%1\"? Packages from it stay, but get no updates.").arg(repository.name), source.list->Remove(repository), false))
            Load();
        return;
    }
}

void RepositoryDialog::Add()
{
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Add Repository"));
    auto* grid = new QGridLayout(&dialog);
    grid->setContentsMargins(11, 11, 11, 11);
    grid->setVerticalSpacing(8);
    auto* text = new QLabel(tr("Whoever offers a repository tells you what to type here. Packages can change anything on this computer, so only add those that you trust."));
    text->setWordWrap(true);
    grid->addWidget(text, 0, 0, 1, 2);
    auto* kind = new QComboBox;
    for (auto const& source : m_sources)
        kind->addItem(source.name);
    auto* name = new QLineEdit;
    auto* address = new QLineEdit;
    auto* more = new QLineEdit;
    name->setObjectName(QStringLiteral("name"));
    address->setObjectName(QStringLiteral("address"));
    auto* kindLabel = new QLabel(tr("&For:"));
    auto* nameLabel = new QLabel(tr("&Name:"));
    auto* addressLabel = new QLabel(tr("A&ddress:"));
    auto* moreLabel = new QLabel;
    int row = 1;
    for (auto const& [label, field] : { std::pair<QLabel*, QWidget*> { kindLabel, kind }, { nameLabel, name }, { addressLabel, address }, { moreLabel, more } }) {
        label->setBuddy(field);
        grid->addWidget(label, row, 0);
        grid->addWidget(field, row++, 1);
    }
    auto* isUnsigned = new QCheckBox(tr("Accept packages without a &signature (not safe)"));
    grid->addWidget(isUnsigned, row++, 1);
    grid->setRowStretch(row++, 1);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    grid->addWidget(buttons, row, 0, 1, 2);
    auto const show = [&] {
        auto const& list = *m_sources[std::size_t(kind->currentIndex())].list;
        address->setPlaceholderText(list.AddressHint());
        for (auto* widget : { static_cast<QWidget*>(nameLabel), static_cast<QWidget*>(name) })
            widget->setVisible(list.NeedsName());
        for (auto* widget : { static_cast<QWidget*>(moreLabel), static_cast<QWidget*>(more) })
            widget->setVisible(!list.MoreLabel().isEmpty());
        moreLabel->setText(list.MoreLabel());
        isUnsigned->setVisible(list.CanAllowUnsigned());
    };
    connect(kind, &QComboBox::currentIndexChanged, &dialog, show);
    show();
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        auto const& source = m_sources[std::size_t(kind->currentIndex())];
        NewRepository const wanted { name->text().trimmed(), address->text().trimmed(), more->text().trimmed(), isUnsigned->isChecked() && !isUnsigned->isHidden() };
        // What was typed stays there if this fails.
        if (!Perform(dialog.windowTitle(), tr("Do you want to add this repository?"), source.list->Add(wanted), wanted.allowUnsigned))
            return;
        dialog.accept();
        Load();
        if (auto const note = source.list->NoteAfterwards(); !note.isEmpty())
            m_note->setText(note);
    });
    dialog.resize(420, 240);
    dialog.exec();
}

}
