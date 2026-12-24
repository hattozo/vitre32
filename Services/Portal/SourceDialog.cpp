// SPDX-License-Identifier: BSD-2-Clause
#include "SourceDialog.h"

#include <LibVitre32Shell/Launcher.h>

#include <QDialogButtonBox>
#include <QGuiApplication>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QScreen>
#include <QVBoxLayout>

namespace Vitre32 {

static constexpr int s_isWindowRole = Qt::UserRole;
static constexpr int s_idRole = Qt::UserRole + 1;

SourceDialog::SourceDialog(CaptureDisplay const& display, Launcher& launcher, QString const& program, bool screens, bool windows, bool multiple)
    : m_display(display)
    , m_launcher(launcher)
    , m_screens(screens)
    , m_windows(windows)
    , m_list(new QListWidget)
    , m_buttons(new QDialogButtonBox)
{
    setWindowTitle(tr("Share Screen"));
    setWindowIcon(QIcon::fromTheme(QStringLiteral("video-display")));
    auto* text = new QLabel(program.isEmpty() ? tr("A program wants to share your screen. Choose what it may see:")
                                              : tr("%1 wants to share your screen. Choose what it may see:").arg(program));
    text->setTextFormat(Qt::PlainText); // the name comes from the program
    text->setWordWrap(true);
    m_list->setIconSize({ 16, 16 });
    m_list->setSelectionMode(multiple ? QAbstractItemView::ExtendedSelection : QAbstractItemView::SingleSelection);
    m_buttons->addButton(tr("Share"), QDialogButtonBox::AcceptRole);
    m_buttons->addButton(QDialogButtonBox::Cancel);
    auto* layout = new QVBoxLayout(this);
    layout->addWidget(text);
    layout->addWidget(m_list);
    layout->addWidget(m_buttons);
    resize(400, 280);

    connect(m_buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(m_buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_list, &QListWidget::itemSelectionChanged, this, &SourceDialog::UpdateButtons);
    connect(m_list, &QListWidget::itemDoubleClicked, this, &QDialog::accept);
    connect(&display, &CaptureDisplay::TargetsChanged, this, &SourceDialog::Fill);
    Fill();
    if (m_list->count() == 1)
        m_list->setCurrentRow(0);
}

void SourceDialog::Fill()
{
    auto const chosen = Choices();
    m_list->clear();
    for (auto const* target : m_display.Targets()) {
        // Not this dialog, which is about to close.
        if (target->appId == QGuiApplication::desktopFileName() || !(target->isWindow ? m_windows : m_screens))
            continue;
        QIcon icon = QIcon::fromTheme(QStringLiteral("video-display"));
        QString title = target->title;
        if (target->isWindow) {
            icon = Launcher::IconFor(m_launcher.FindForWindow(target->appId));
            if (title.isEmpty())
                title = target->appId;
        } else {
            title = tr("Screen %1").arg(target->id);
            for (auto const* screen : QGuiApplication::screens()) {
                if (screen->name() == target->id) {
                    auto const size = screen->size() * screen->devicePixelRatio();
                    title += tr(" (%1x%2)").arg(size.width()).arg(size.height());
                }
            }
        }
        auto* item = new QListWidgetItem(icon, title.simplified());
        item->setData(s_isWindowRole, target->isWindow);
        item->setData(s_idRole, target->id);
        // Screens first.
        int row = m_list->count();
        while (!target->isWindow && row > 0 && m_list->item(row - 1)->data(s_isWindowRole).toBool())
            --row;
        m_list->insertItem(row, item);
        for (auto const& choice : chosen) {
            if (choice.isWindow == target->isWindow && choice.id == target->id)
                item->setSelected(true);
        }
    }
    UpdateButtons();
}

void SourceDialog::UpdateButtons()
{
    for (auto* button : m_buttons->buttons()) {
        if (m_buttons->buttonRole(button) == QDialogButtonBox::AcceptRole)
            button->setEnabled(!m_list->selectedItems().isEmpty());
    }
}

std::vector<SourceDialog::Choice> SourceDialog::Choices() const
{
    std::vector<Choice> choices;
    for (auto const* item : m_list->selectedItems())
        choices.push_back({ item->data(s_isWindowRole).toBool(), item->data(s_idRole).toString() });
    return choices;
}

}
