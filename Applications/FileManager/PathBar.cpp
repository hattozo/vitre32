// SPDX-License-Identifier: BSD-2-Clause
#include "PathBar.h"

#include <QCompleter>
#include <QDir>
#include <QFileSystemModel>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QToolButton>

namespace Vitre32 {

PathBar::PathBar(QWidget* parent)
    : QWidget(parent)
    , m_buttons(new QWidget)
    , m_row(new QHBoxLayout(m_buttons))
    , m_edit(new QLineEdit)
{
    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(5, 1, 3, 1);
    layout->setSpacing(6);
    layout->addWidget(new QLabel(tr("Location:")));
    layout->addWidget(m_buttons, 1);
    layout->addWidget(m_edit, 1);
    m_row->setContentsMargins(0, 0, 0, 0);
    m_row->setSpacing(1);
    m_edit->hide();
    m_edit->installEventFilter(this);
    // A long path must not make the window wide.
    m_buttons->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    m_buttons->setFixedHeight(22);
    // Offers the directories that match.
    auto* completer = new QCompleter(this);
    auto* directories = new QFileSystemModel(completer);
    directories->setFilter(QDir::AllDirs | QDir::NoDotAndDotDot);
    directories->setRootPath(QString());
    completer->setModel(directories);
    m_edit->setCompleter(completer);
    m_edit->setAccessibleName(tr("Location"));
    connect(m_edit, &QLineEdit::returnPressed, this, [this] {
        auto path = m_edit->text().trimmed();
        if (path == QLatin1String("~") || path.startsWith(QLatin1String("~/")))
            path.replace(0, 1, QDir::homePath());
        StopEditing();
        if (!path.isEmpty())
            Q_EMIT Chosen(QDir(m_path).absoluteFilePath(path));
    });
}

void PathBar::SetPath(QString const& path)
{
    m_path = path;
    StopEditing();
    while (auto* item = m_row->takeAt(0)) {
        if (item->widget())
            item->widget()->deleteLater(); // perhaps the button being clicked
        delete item;
    }

    QStringList places { QStringLiteral("/") };
    for (auto const& part : path.split(QLatin1Char('/'), Qt::SkipEmptyParts))
        places << (places.size() == 1 ? places.last() + part : places.last() + QLatin1Char('/') + part);
    // The last few directories; the buttons of long paths would not fit.
    static constexpr int maximum = 6;
    if (places.size() > maximum)
        places.remove(1, places.size() - maximum);
    for (auto const& place : places) {
        auto* button = new QToolButton;
        bool const current = place == places.last();
        button->setText(place == QLatin1String("/") ? place : place.section(QLatin1Char('/'), -1).replace(QLatin1Char('&'), QLatin1String("&&")));
        button->setIcon(QIcon::fromTheme(place == QLatin1String("/") ? QStringLiteral("drive-harddisk")
                : place == QDir::homePath()                          ? QStringLiteral("user-home")
                                                                     : QStringLiteral("folder")));
        button->setIconSize({ 16, 16 });
        button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        button->setAutoRaise(true);
        button->setFocusPolicy(Qt::NoFocus);
        button->setCheckable(true);
        button->setChecked(current);
        button->setToolTip(place);
        if (current) {
            auto font = button->font();
            font.setBold(true);
            button->setFont(font);
        }
        connect(button, &QToolButton::clicked, this, [this, button, place, current] {
            button->setChecked(current);
            Q_EMIT Chosen(place);
        });
        m_row->addWidget(button);
    }
    m_row->addStretch(1);
}

void PathBar::Edit()
{
    m_buttons->hide();
    m_edit->setText(m_path);
    m_edit->show();
    m_edit->selectAll();
    m_edit->setFocus();
}

void PathBar::StopEditing()
{
    m_edit->setText(m_path);
    m_edit->setVisible(m_alwaysText);
    m_buttons->setVisible(!m_alwaysText);
}

void PathBar::SetAlwaysText(bool always)
{
    m_alwaysText = always;
    StopEditing();
}

bool PathBar::eventFilter(QObject* object, QEvent* event)
{
    if (event->type() == QEvent::KeyPress && static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape) {
        StopEditing();
        return true;
    }
    if (event->type() == QEvent::FocusOut && static_cast<QFocusEvent*>(event)->reason() != Qt::PopupFocusReason)
        StopEditing();
    return QWidget::eventFilter(object, event);
}

}
