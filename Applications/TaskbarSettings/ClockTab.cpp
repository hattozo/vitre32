// SPDX-License-Identifier: BSD-2-Clause
#include "ClockTab.h"

#include <LibVitreQtTheme/LanguageTexts.h>
#include <QBoxLayout>
#include <QCheckBox>
#include <QDateTime>
#include <QFrame>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QRadioButton>
#include <QTimer>

namespace Vitre {

static QString const s_24hour = QStringLiteral("HH:mm");
static QString const s_24hourSeconds = QStringLiteral("HH:mm:ss");
static QString const s_12hour = QStringLiteral("h:mm AP");
static QString const s_12hourSeconds = QStringLiteral("h:mm:ss AP");

ClockTab::ClockTab()
    : m_24hour(new QRadioButton(tr("&24-hour")))
    , m_12hour(new QRadioButton(tr("&12-hour")))
    , m_seconds(new QCheckBox(tr("Show &seconds")))
    , m_custom(new QRadioButton(tr("&Custom:")))
    , m_format(new QLineEdit)
    , m_preview(new QLabel)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(8, 8, 8, 8);
    auto* group = new QGroupBox(tr("Time Format"));
    auto* column = new QVBoxLayout(group);
    column->setSpacing(8);
    column->addWidget(new QLabel(tr("Set the date/time format used by the taskbar clock.")));
    column->addWidget(m_24hour);
    column->addWidget(m_12hour);
    column->addWidget(m_seconds);
    auto* line = new QFrame;
    line->setFrameStyle(int(QFrame::HLine) | int(QFrame::Sunken));
    column->addWidget(line);
    column->addWidget(m_custom);
    m_format->setAccessibleName(tr("Custom format"));
    m_format->setToolTip(tr("HH or hh: hours, mm: minutes, ss: seconds, AP: AM or PM,\nddd: day of the week, d: day, MMM: month, yyyy: year"));
    column->addWidget(m_format);
    auto* row = new QHBoxLayout;
    auto* label = new QLabel(tr("Preview:"));
    label->setFixedWidth(118);
    m_preview->setFrameStyle(int(QFrame::StyledPanel) | int(QFrame::Sunken));
    m_preview->setAlignment(Qt::AlignCenter);
    m_preview->setFixedHeight(36);
    row->addWidget(label);
    row->addWidget(m_preview, 1);
    column->addLayout(row);
    layout->addWidget(group);
    layout->addStretch(1);

    for (auto* button : { m_24hour, m_12hour, m_custom })
        connect(button, &QRadioButton::clicked, this, &ClockTab::Chosen);
    connect(m_seconds, &QCheckBox::clicked, this, &ClockTab::Chosen);
    connect(m_format, &QLineEdit::textEdited, this, [this] {
        UpdatePreview();
        Q_EMIT Modified();
    });
    auto* timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, &ClockTab::UpdatePreview);
    timer->start(1000);
}

void ClockTab::Show(QString const& format)
{
    bool const seconds = format == s_24hourSeconds || format == s_12hourSeconds;
    bool const known = seconds || format == s_24hour || format == s_12hour;
    (!known ? m_custom : format.endsWith(QLatin1String("AP")) ? m_12hour : m_24hour)->setChecked(true);
    m_seconds->setChecked(seconds);
    m_seconds->setEnabled(known);
    m_format->setEnabled(!known);
    m_format->setText(format);
    UpdatePreview();
}

void ClockTab::Chosen()
{
    if (m_custom->isChecked()) {
        m_seconds->setEnabled(false);
        m_format->setEnabled(true);
        m_format->setFocus();
    } else if (m_12hour->isChecked()) {
        Show(m_seconds->isChecked() ? s_12hourSeconds : s_12hour);
    } else {
        Show(m_seconds->isChecked() ? s_24hourSeconds : s_24hour);
    }
    Q_EMIT Modified();
}

void ClockTab::ShowSeconds(bool show)
{
    auto format = m_format->text();
    if (show == format.contains(QLatin1String("ss")))
        return;
    if (show)
        format.replace(QLatin1String("mm"), QLatin1String("mm:ss"));
    else
        format.remove(QLatin1String(":ss")).remove(QLatin1String("ss"));
    Show(format);
    Q_EMIT Modified();
}

void ClockTab::UpdatePreview()
{
    m_preview->setText(QDateTime::currentDateTime().toString(m_format->text()));
    Q_EMIT SecondsShown(m_format->text().contains(QLatin1String("ss")));
}

void ClockTab::Load(ConfigFile const& settings) { Show(QString::fromStdString(settings.Get("Taskbar", "ClockFormat").value_or(UsualClockFormat().toStdString()))); }

void ClockTab::Save(ConfigFile& settings)
{
    if (auto const format = m_format->text().trimmed(); format.isEmpty())
        settings.Remove("Taskbar", "ClockFormat");
    else
        settings.Set("Taskbar", "ClockFormat", format.toStdString());
}

void ClockTab::Defaults()
{
    Show(s_12hour);
    Q_EMIT Modified();
}

}
