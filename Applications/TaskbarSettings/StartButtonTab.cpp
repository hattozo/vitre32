// SPDX-License-Identifier: BSD-2-Clause
#include "StartButtonTab.h"

#include <QFileDialog>
#include <QFileInfo>
#include <QGridLayout>
#include <QGroupBox>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QStandardPaths>

namespace Vitre {

static QString const s_text = QStringLiteral("Start");

StartButtonTab::StartButtonTab()
    : m_text(new QLineEdit)
    , m_preview(new QLabel)
    , m_name(new QLabel)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(8, 8, 8, 8);
    auto* group = new QGroupBox(tr("Start Button"));
    auto* grid = new QGridLayout(group);
    grid->setVerticalSpacing(8);
    grid->setColumnStretch(2, 1);
    auto* label = new QLabel(tr("&Text:"));
    label->setBuddy(m_text);
    m_text->setMaxLength(40);
    m_text->setPlaceholderText(tr("Only the icon"));
    grid->addWidget(label, 0, 0);
    grid->addWidget(m_text, 0, 1, 1, 4);
    grid->addWidget(new QLabel(tr("Icon:")), 1, 0);
    m_preview->setFixedSize(24, 24);
    m_preview->setAlignment(Qt::AlignCenter);
    m_preview->setFrameStyle(int(QFrame::StyledPanel) | int(QFrame::Sunken));
    m_name->setTextFormat(Qt::PlainText);
    auto* choose = new QPushButton(tr("&Browse..."));
    auto* reset = new QPushButton(tr("Use &Logo"));
    grid->addWidget(m_preview, 1, 1);
    grid->addWidget(m_name, 1, 2);
    grid->addWidget(choose, 1, 3);
    grid->addWidget(reset, 1, 4);
    layout->addWidget(group);
    layout->addStretch(1);

    connect(m_text, &QLineEdit::textEdited, this, &SettingsTab::Modified);
    connect(reset, &QPushButton::clicked, this, [this] {
        SetIcon({});
        Q_EMIT Modified();
    });
    connect(choose, &QPushButton::clicked, this, [this] {
        auto const start = m_icon.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::PicturesLocation) : m_icon;
        auto const path = QFileDialog::getOpenFileName(this, tr("Select Icon"), start, tr("Pictures (*.png *.svg *.ico *.jpg *.jpeg *.bmp *.gif *.webp)"));
        if (path.isEmpty())
            return;
        if (QPixmap(path).isNull()) {
            QMessageBox::warning(this, tr("Select Icon"), tr("\"%1\" is not a picture that can be shown.").arg(QFileInfo(path).fileName()));
            return;
        }
        SetIcon(path);
        Q_EMIT Modified();
    });
}

void StartButtonTab::SetIcon(QString const& path)
{
    m_icon = path;
    m_preview->setPixmap((path.isEmpty() ? QIcon::fromTheme(QStringLiteral("start-here")) : QIcon(path)).pixmap(16, 16));
    m_name->setText(path.isEmpty() ? tr("Windows logo") : QFileInfo(path).fileName());
}

void StartButtonTab::Load(ConfigFile const& settings)
{
    m_text->setText(QString::fromStdString(settings.Get("Taskbar", "StartText").value_or(s_text.toStdString())));
    SetIcon(QString::fromStdString(settings.Get("Taskbar", "StartIcon").value_or("")));
}

void StartButtonTab::Save(ConfigFile& settings)
{
    if (m_text->text() == s_text)
        settings.Remove("Taskbar", "StartText");
    else
        settings.Set("Taskbar", "StartText", m_text->text().trimmed().toStdString());
    if (m_icon.isEmpty())
        settings.Remove("Taskbar", "StartIcon");
    else
        settings.Set("Taskbar", "StartIcon", m_icon.toStdString());
}

void StartButtonTab::Defaults()
{
    m_text->setText(s_text);
    SetIcon({});
    Q_EMIT Modified();
}

}
