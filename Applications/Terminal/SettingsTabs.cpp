// SPDX-License-Identifier: BSD-2-Clause
#include "SettingsTabs.h"

#include <LibVitre32QtTheme/QtTheme.h>

#include <QBoxLayout>
#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QFontDialog>
#include <QGroupBox>
#include <QLabel>
#include <QPushButton>
#include <QRadioButton>
#include <QSpinBox>

namespace Vitre32 {

static QVBoxLayout* AddGroup(QBoxLayout& parent, QString const& title)
{
    auto* group = new QGroupBox(title);
    auto* layout = new QVBoxLayout(group);
    layout->setContentsMargins(8, 8, 8, 8);
    layout->setSpacing(4);
    parent.addWidget(group);
    return layout;
}

static QButtonGroup* AddChoices(QBoxLayout& layout, SettingsTab& tab, QStringList const& names)
{
    auto* group = new QButtonGroup(&tab);
    for (int i = 0; i < names.size(); ++i) {
        auto* button = new QRadioButton(names[i]);
        group->addButton(button, i);
        layout.addWidget(button);
    }
    QObject::connect(group, &QButtonGroup::idClicked, &tab, &SettingsTab::Modified);
    return group;
}

TerminalTab::TerminalTab()
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(10, 10, 10, 10);
    m_bell = AddChoices(*AddGroup(*layout, tr("Bell mode")), *this, { tr("&Audible bell"), tr("&Visible bell"), tr("&No bell") });
    m_confirm = new QCheckBox(tr("&Confirm exit when process is active"));
    AddGroup(*layout, tr("Exit behavior"))->addWidget(m_confirm);
    connect(m_confirm, &QCheckBox::clicked, this, &SettingsTab::Modified);
    layout->addStretch(1);
}

void TerminalTab::Load(ConfigFile const&)
{
    auto const settings = TerminalSettings::Load();
    m_bell->button(settings.bell == TerminalSettings::Bell::Beep ? 0 : settings.bell == TerminalSettings::Bell::Visible ? 1 : 2)->setChecked(true);
    m_confirm->setChecked(settings.confirmClose);
}

void TerminalTab::Save(ConfigFile& settings)
{
    static constexpr char const* bells[] = { "Beep", "Visible", "None" };
    settings.Set("Terminal", "Bell", bells[m_bell->checkedId()]);
    settings.Set("Terminal", "ConfirmClose", m_confirm->isChecked() ? "true" : "false");
}

ViewTab::ViewTab()
    : m_defaultFont(new QCheckBox(tr("&Use system default")))
    , m_fontName(new QLabel)
    , m_blink(new QCheckBox(tr("&Blink cursor")))
    , m_history(new QSpinBox)
    , m_scrollBar(new QCheckBox(tr("&Show terminal scrollbar")))
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(10, 10, 10, 10);
    auto* font = AddGroup(*layout, tr("Terminal font"));
    font->addWidget(m_defaultFont);
    auto* row = new QHBoxLayout;
    m_fontName->setFrameStyle(int(QFrame::StyledPanel) | int(QFrame::Sunken));
    m_fontName->setMinimumHeight(24);
    m_fontName->setIndent(3);
    auto* choose = new QPushButton(tr("&Choose..."));
    m_chooseFont = choose;
    row->addWidget(m_fontName, 1);
    row->addWidget(choose);
    font->addLayout(row);

    m_shape = AddChoices(*AddGroup(*layout, tr("Cursor shape")), *this, { tr("B&lock"), tr("U&nderline"), tr("&Vertical bar") });
    AddGroup(*layout, tr("Cursor behavior"))->addWidget(m_blink);
    auto* scrollback = AddGroup(*layout, tr("Scrollback"));
    auto* lines = new QHBoxLayout;
    m_history->setRange(0, 1000000);
    m_history->setFixedWidth(100);
    m_history->setAccessibleName(tr("Lines of history"));
    lines->addWidget(m_history);
    lines->addWidget(new QLabel(tr("lines")), 1);
    scrollback->addLayout(lines);
    scrollback->addWidget(m_scrollBar);
    layout->addStretch(1);

    for (auto* box : { m_defaultFont, m_blink, m_scrollBar })
        connect(box, &QCheckBox::clicked, this, &SettingsTab::Modified);
    connect(m_defaultFont, &QCheckBox::toggled, this, &ViewTab::ShowFont);
    connect(m_history, &QSpinBox::valueChanged, this, &SettingsTab::Modified);
    connect(choose, &QPushButton::clicked, this, [this] {
        bool ok = false;
        auto const chosen = QFontDialog::getFont(&ok, m_font, this, tr("Terminal font"), QFontDialog::MonospacedFonts);
        if (!ok)
            return;
        m_font = chosen;
        ShowFont();
        Q_EMIT Modified();
    });
}

void ViewTab::ShowFont()
{
    auto const font = m_defaultFont->isChecked() ? LoadFont(FontKind::Fixed) : m_font;
    m_fontName->setText(QStringLiteral("%1 %2").arg(font.family()).arg(font.pointSize()));
    m_fontName->setFont(font);
    m_chooseFont->setEnabled(!m_defaultFont->isChecked());
}

void ViewTab::Load(ConfigFile const&)
{
    auto const settings = TerminalSettings::Load();
    QSignalBlocker const blocker(m_history);
    m_font = settings.font;
    m_defaultFont->setChecked(!settings.customFont);
    m_shape->button(int(settings.cursorShape))->setChecked(true);
    m_blink->setChecked(settings.cursorBlink);
    m_history->setValue(settings.historySize);
    m_scrollBar->setChecked(settings.showScrollBar);
    ShowFont();
}

void ViewTab::Save(ConfigFile& settings)
{
    if (m_defaultFont->isChecked()) {
        settings.Remove("Terminal", "Font");
        settings.Remove("Terminal", "FontSize");
    } else {
        settings.Set("Terminal", "Font", m_font.family().toStdString());
        settings.Set("Terminal", "FontSize", std::to_string(m_font.pointSize()));
    }
    static constexpr char const* shapes[] = { "Block", "Underline", "Bar" };
    settings.Set("Terminal", "CursorShape", shapes[m_shape->checkedId()]);
    settings.Set("Terminal", "CursorBlink", m_blink->isChecked() ? "true" : "false");
    settings.Set("Terminal", "HistorySize", std::to_string(m_history->value()));
    settings.Set("Terminal", "ShowScrollBar", m_scrollBar->isChecked() ? "true" : "false");
}

SettingsWindow* MakeSettingsWindow(QWidget* parent)
{
    auto* window = new SettingsWindow(QCoreApplication::translate("Terminal", "Terminal Settings"), parent);
    window->AddTab(new ViewTab, QCoreApplication::translate("Terminal", "View"), QStringLiteral("view"));
    window->AddTab(new TerminalTab, QCoreApplication::translate("Terminal", "Terminal"), QStringLiteral("terminal"));
    return window;
}

}
