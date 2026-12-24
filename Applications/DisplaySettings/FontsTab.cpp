// SPDX-License-Identifier: BSD-2-Clause
#include "Tabs.h"

#include <LibVitre32QtTheme/QtTheme.h>

#include <QFontDialog>
#include <QGridLayout>
#include <QLabel>
#include <QPushButton>

namespace Vitre32 {

FontsTab::FontsTab()
{
    auto* layout = new QGridLayout(this);
    layout->setContentsMargins(8, 8, 8, 8);
    layout->setHorizontalSpacing(6);
    layout->setVerticalSpacing(8);
    QString const names[] = { tr("Default font:"), tr("Window title font:"), tr("Fixed-width font:") };
    for (int i = 0; i < 3; ++i) {
        auto& row = m_rows[i];
        auto* name = new QLabel(names[i]);
        name->setFixedWidth(100);
        row.label = new QLabel;
        row.label->setFrameStyle(int(QFrame::StyledPanel) | int(QFrame::Sunken));
        row.label->setAutoFillBackground(true);
        row.label->setBackgroundRole(QPalette::Base);
        row.label->setForegroundRole(QPalette::Text);
        row.label->setIndent(3);
        row.label->setMinimumHeight(22);
        auto* button = new QPushButton(QStringLiteral("..."));
        button->setFixedSize(30, 22);
        button->setAccessibleName(names[i]);
        layout->addWidget(name, i, 0);
        layout->addWidget(row.label, i, 1);
        layout->addWidget(button, i, 2);
        connect(button, &QPushButton::clicked, this, [this, &row, i, title = names[i]] {
            bool ok = false;
            auto const font = QFontDialog::getFont(&ok, row.font, this, title.chopped(1), i == 2 ? QFontDialog::MonospacedFonts : QFontDialog::FontDialogOptions {});
            if (!ok)
                return;
            row.font = font;
            row.changed = true;
            Show(row);
            Q_EMIT Modified();
        });
    }
    layout->setRowStretch(3, 1);
}

void FontsTab::Show(Row& row)
{
    row.label->setText(QStringLiteral("%1 %2").arg(row.font.family()).arg(row.font.pointSize()));
    row.label->setFont(row.font);
}

void FontsTab::Load(ConfigFile const&)
{
    static constexpr FontKind kinds[] = { FontKind::System, FontKind::Title, FontKind::Fixed };
    for (int i = 0; i < 3; ++i) {
        m_rows[i].font = LoadFont(kinds[i]);
        m_rows[i].changed = false;
        Show(m_rows[i]);
    }
}

void FontsTab::Save(ConfigFile& settings)
{
    for (auto const& row : m_rows) {
        if (!row.changed)
            continue;
        settings.Set("Fonts", row.familyKey, row.font.family().toStdString());
        settings.Set("Fonts", row.sizeKey, std::to_string(row.font.pointSize()));
    }
}

}
