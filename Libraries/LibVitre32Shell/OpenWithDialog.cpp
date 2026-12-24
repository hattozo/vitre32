// SPDX-License-Identifier: BSD-2-Clause
#include "OpenWithDialog.h"

#include "Launcher.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QVBoxLayout>

namespace Vitre32 {

static constexpr int s_idRole = Qt::UserRole;

OpenWithDialog::OpenWithDialog(QString const& subject, std::vector<DesktopEntry> suitable, std::vector<DesktopEntry> all, QWidget* parent)
    : QDialog(parent)
    , m_suitable(std::move(suitable))
    , m_all(std::move(all))
    , m_list(new QListWidget)
    , m_showAll(new QCheckBox(tr("&Show all programs")))
    , m_default(new QCheckBox)
{
    setWindowTitle(tr("Open With"));
    setWindowIcon(QIcon::fromTheme(QStringLiteral("system-run")));
    std::erase_if(m_all, [](auto const& entry) { return entry.hidden; });

    auto* icon = new QLabel;
    icon->setPixmap(windowIcon().pixmap(32, 32));
    icon->setAlignment(Qt::AlignTop);
    auto* text = new QLabel(subject.isEmpty() ? tr("Choose a program:") : tr("Choose a program to open \"%1\":").arg(subject));
    text->setTextFormat(Qt::PlainText); // names can contain anything
    text->setWordWrap(true);
    text->setBuddy(m_list);
    auto* top = new QHBoxLayout;
    top->setSpacing(12);
    top->addWidget(icon);
    top->addWidget(text, 1);

    m_list->setIconSize({ 32, 32 });
    m_list->setUniformItemSizes(true);
    m_list->setMinimumSize(300, 180);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
    m_open = buttons->addButton(tr("&Open"), QDialogButtonBox::AcceptRole);
    m_default->hide();

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(8, 8, 8, 8);
    layout->addLayout(top);
    layout->addWidget(m_list, 1);
    layout->addWidget(m_showAll);
    layout->addWidget(m_default);
    layout->addWidget(buttons);
    m_open->setDefault(true); // which it can only be within a window

    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_list, &QListWidget::itemActivated, this, &QDialog::accept);
    connect(m_list, &QListWidget::currentItemChanged, this, [this](auto* current) { m_open->setEnabled(current); });
    connect(m_showAll, &QCheckBox::toggled, this, &OpenWithDialog::Fill);
    m_showAll->setChecked(m_suitable.empty());
    Fill();
    m_list->setFocus();
}

void OpenWithDialog::Fill()
{
    auto const chosen = Chosen();
    m_list->clear();
    auto programs = m_suitable;
    if (m_showAll->isChecked()) {
        for (auto const& entry : m_all) {
            if (std::none_of(m_suitable.begin(), m_suitable.end(), [&](auto const& other) { return other.id == entry.id; }))
                programs.push_back(entry);
        }
    }
    for (auto const& entry : programs) {
        auto* item = new QListWidgetItem(Launcher::IconFor(&entry), QString::fromStdString(entry.name), m_list);
        item->setData(s_idRole, QString::fromStdString(entry.id));
        item->setToolTip(QString::fromStdString(entry.comment));
        item->setSizeHint({ 0, 38 });
    }
    m_list->setCurrentRow(0);
    m_open->setEnabled(m_list->currentItem());
    Select(chosen);
}

void OpenWithDialog::OfferDefault(QString const& typeName)
{
    m_default->setText(tr("&Always use it for files of this type (%1)").arg(typeName));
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
