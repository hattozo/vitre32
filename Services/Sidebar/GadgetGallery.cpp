// SPDX-License-Identifier: BSD-2-Clause
#include "GadgetGallery.h"

#include "Gadget.h"

#include <QCoreApplication>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QVBoxLayout>

namespace Vitre {

GadgetGallery::GadgetGallery()
    : m_list(new QListWidget)
    , m_search(new QLineEdit)
    , m_details(new QLabel)
{
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowTitle(tr("Gadget Gallery"));
    setWindowIcon(QIcon::fromTheme(QStringLiteral("gadgets"), QIcon::fromTheme(QStringLiteral("sidebar"))));
    setFixedSize(474, 340);
    m_search->setPlaceholderText(tr("Search all gadgets"));
    m_search->setFixedWidth(198);
    m_search->setClearButtonEnabled(true);
    m_list->setViewMode(QListView::IconMode);
    m_list->setMovement(QListView::Static);
    m_list->setResizeMode(QListView::Adjust);
    m_list->setIconSize({ 64, 64 });
    m_list->setGridSize({ 108, 104 });
    m_list->setWordWrap(true);
    m_list->setAccessibleName(tr("Gadgets"));
    for (auto const& kind : Gadget::Kinds()) {
        auto const name = QCoreApplication::translate("Vitre::Gadget", kind.name);
        auto* item = new QListWidgetItem(QIcon(GadgetPicture(QLatin1String(kind.picture)).scaled(64, 64, Qt::KeepAspectRatio, Qt::SmoothTransformation)), name, m_list);
        item->setData(Qt::UserRole, QLatin1String(kind.id));
        item->setData(Qt::UserRole + 1, QCoreApplication::translate("Vitre::Gadget", kind.description));
    }
    auto* add = new QPushButton(tr("&Add"));
    add->setEnabled(false);
    auto* above = new QHBoxLayout;
    above->addStretch(1);
    above->addWidget(m_search);
    auto* below = new QHBoxLayout;
    m_details->setWordWrap(true);
    m_details->setText(tr("Double-click a gadget to add it to the Sidebar."));
    below->addWidget(m_details, 1);
    below->addWidget(add);
    auto* layout = new QVBoxLayout(this);
    layout->addLayout(above);
    layout->addWidget(m_list, 1);
    layout->addLayout(below);

    auto const choose = [this](QListWidgetItem const* item) {
        if (item)
            Q_EMIT Chosen(item->data(Qt::UserRole).toString());
    };
    connect(m_list, &QListWidget::itemActivated, this, choose);
    connect(add, &QPushButton::clicked, this, [this, choose] { choose(m_list->currentItem()); });
    connect(m_list, &QListWidget::currentItemChanged, this, [this, add](QListWidgetItem const* item) {
        add->setEnabled(item);
        if (item)
            m_details->setText(item->data(Qt::UserRole + 1).toString());
    });
    connect(m_search, &QLineEdit::textChanged, this, [this](QString const& text) {
        for (int i = 0; i < m_list->count(); ++i)
            m_list->item(i)->setHidden(!m_list->item(i)->text().contains(text.trimmed(), Qt::CaseInsensitive));
    });
}

}
