// SPDX-License-Identifier: BSD-2-Clause
#include "OpenWithDialog.h"

#include "Launcher.h"

#include <QCheckBox>
#include <QFileDialog>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>

#include <algorithm>

namespace Vitre {

static constexpr int s_idRole = Qt::UserRole;

// The measures are those of Windows 2000, which also asks for a description of
// the type here. Unix knows that already.
OpenWithDialog::OpenWithDialog(QString const& subject, std::vector<DesktopEntry> suitable, std::vector<DesktopEntry> all, QWidget* parent)
    : QDialog(parent)
    , m_suitable(std::move(suitable))
    , m_all(std::move(all))
    , m_list(new QListWidget(this))
    , m_default(new QCheckBox(this))
    , m_open(new QPushButton(tr("OK"), this))
{
    setWindowTitle(tr("Open With"));
    setWindowIcon(QIcon::fromTheme(QStringLiteral("system-run")));
    setFixedSize(322, 341);
    std::erase_if(m_all, [](auto const& entry) { return entry.hidden; });

    auto* icon = new QLabel(this);
    icon->setPixmap(QIcon::fromTheme(QStringLiteral("system-search"), windowIcon()).pixmap(32, 32));
    icon->setGeometry(12, 12, 32, 32);
    auto* text = new QLabel(this);
    text->setTextFormat(Qt::PlainText); // names can contain anything
    text->setWordWrap(true);
    text->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    auto const name = text->fontMetrics().elidedText(subject, Qt::ElideMiddle, 220);
    text->setText(subject.isEmpty() ? tr("Click the program you want to use.\nIf the program is not listed, click Other.")
                                    : tr("Click the program you want to use to open '%1'.\nIf the program is not listed, click Other.").arg(name));
    text->setGeometry(54, 13, 257, 42);
    auto* label = new QLabel(tr("&Choose the program you want to use:"), this);
    label->setBuddy(m_list);
    label->setGeometry(54, 63, 257, 16);
    m_list->setGeometry(54, 82, 257, 180);
    m_list->setIconSize({ 16, 16 });
    m_list->setUniformItemSizes(true);
    m_default->setGeometry(54, 270, 257, 17);
    m_default->hide();

    auto* cancel = new QPushButton(tr("Cancel"), this);
    auto* other = new QPushButton(tr("O&ther..."), this);
    int x = 75;
    for (auto* button : { m_open, cancel, other }) {
        button->setGeometry(x, 307, 75, 23);
        x += 81;
    }
    cancel->setAutoDefault(false);
    other->setAutoDefault(false);
    m_open->setDefault(true);

    connect(m_open, &QPushButton::clicked, this, &QDialog::accept);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(other, &QPushButton::clicked, this, &OpenWithDialog::Browse);
    connect(m_list, &QListWidget::itemActivated, this, &QDialog::accept);
    connect(m_list, &QListWidget::currentItemChanged, this, [this](auto* current) { m_open->setEnabled(current); });
    Fill();
    m_list->setFocus();
}

void OpenWithDialog::Fill()
{
    auto const chosen = Chosen();
    m_list->clear();
    for (auto const* programs : { &m_added, &m_suitable, &m_all }) {
        for (auto const& entry : *programs) {
            auto const id = QString::fromStdString(entry.id);
            bool isKnown = false;
            for (int i = 0; i < m_list->count(); ++i)
                isKnown = isKnown || m_list->item(i)->data(s_idRole) == id;
            if (isKnown)
                continue;
            auto* item = new QListWidgetItem(Launcher::IconFor(&entry), QString::fromStdString(entry.name), m_list);
            item->setData(s_idRole, id);
            item->setToolTip(QString::fromStdString(entry.comment).toHtmlEscaped());
        }
    }
    // Any other is only there for the user to pick it.
    m_list->setCurrentRow(m_suitable.empty() && m_added.empty() ? -1 : 0);
    m_open->setEnabled(m_list->currentItem());
    Select(chosen);
}

void OpenWithDialog::Browse()
{
    auto const path = QFileDialog::getOpenFileName(this, tr("Open With"), QStringLiteral("/usr/bin"), tr("Programs (*)"));
    if (path.isEmpty())
        return;
    auto const entry = Launcher::AddProgram(QFileInfo(path));
    if (!entry) {
        QMessageBox::warning(this, windowTitle(), tr("\"%1\" is not a program.").arg(QFileInfo(path).fileName()));
        return;
    }
    m_added.insert(m_added.begin(), *entry);
    Fill();
    Select(QString::fromStdString(entry->id));
    m_list->setFocus();
}

void OpenWithDialog::OfferDefault(QString const& typeName, bool checked)
{
    m_default->setText(tr("&Always use this program to open these files"));
    m_default->setToolTip(tr("Files of the type \"%1\"").arg(typeName).toHtmlEscaped());
    m_default->setChecked(checked);
    m_default->show();
}

void OpenWithDialog::SetSuitable(std::vector<DesktopEntry> programs)
{
    m_suitable = std::move(programs);
    Fill();
}

void OpenWithDialog::Select(QString const& id)
{
    for (int i = 0; i < m_list->count(); ++i) {
        if (m_list->item(i)->data(s_idRole) == id)
            m_list->setCurrentRow(i);
    }
}

QString OpenWithDialog::Chosen() const { return m_list->currentItem() ? m_list->currentItem()->data(s_idRole).toString() : QString(); }

bool OpenWithDialog::IsDefault() const { return m_default->isChecked(); }

}
