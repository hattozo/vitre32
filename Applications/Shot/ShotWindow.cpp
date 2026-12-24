// SPDX-License-Identifier: BSD-2-Clause
#include "ShotWindow.h"

#include <QApplication>
#include <QBoxLayout>
#include <QButtonGroup>
#include <QCheckBox>
#include <QFileDialog>
#include <QGroupBox>
#include <QKeyEvent>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
#include <QSpinBox>
#include <QStandardPaths>
#include <QTimer>

namespace Vitre32 {

static constexpr QSize s_previewSize(320, 200);

ShotWindow::ShotWindow()
    : m_preview(new QLabel)
    , m_size(new QLabel)
    , m_kind(new QButtonGroup(this))
    , m_delay(new QSpinBox)
    , m_cursor(new QCheckBox(tr("Include the mouse &pointer")))
    , m_copy(new QPushButton(tr("&Copy")))
    , m_save(new QPushButton(tr("&Save As...")))
{
    setWindowTitle(tr("Screenshot"));
    setWindowIcon(QIcon::fromTheme(QStringLiteral("applets-screenshooter")));
    m_preview->setFrameStyle(int(QFrame::StyledPanel) | int(QFrame::Sunken));
    m_preview->setAlignment(Qt::AlignCenter);
    m_preview->setFixedSize(s_previewSize + QSize(8, 8));
    m_preview->setBackgroundRole(QPalette::Dark);
    m_preview->setAutoFillBackground(true);
    m_delay->setRange(0, 60);
    m_delay->setSuffix(tr(" seconds"));

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(8, 8, 8, 8);
    layout->setSpacing(8);
    layout->addWidget(m_preview, 0, Qt::AlignHCenter);
    layout->addWidget(m_size, 0, Qt::AlignHCenter);
    auto* group = new QGroupBox(tr("New screenshot"));
    auto* column = new QVBoxLayout(group);
    std::pair<ShotKind, QString> const kinds[] = { { ShotKind::Desktop, tr("&Whole desktop") }, { ShotKind::Screen, tr("Active &monitor") },
        { ShotKind::Region, tr("&Region") }, { ShotKind::Window, tr("Active wi&ndow") } };
    for (auto const& [kind, name] : kinds) {
        auto* button = new QRadioButton(name);
        m_kind->addButton(button, int(kind));
        column->addWidget(button);
    }
    m_kind->button(int(ShotKind::Desktop))->setChecked(true);
    auto* row = new QHBoxLayout;
    auto* label = new QLabel(tr("&Delay:"));
    label->setBuddy(m_delay);
    row->addWidget(label);
    row->addWidget(m_delay);
    row->addStretch(1);
    column->addLayout(row);
    column->addWidget(m_cursor);
    layout->addWidget(group);
    auto* buttons = new QHBoxLayout;
    auto* take = new QPushButton(tr("&Take Screenshot"));
    take->setDefault(true);
    buttons->addWidget(take);
    buttons->addStretch(1);
    buttons->addWidget(m_copy);
    buttons->addWidget(m_save);
    layout->addLayout(buttons);
    layout->setSizeConstraint(QLayout::SetFixedSize);

    connect(take, &QPushButton::clicked, this, &ShotWindow::TakeAsChosen);
    connect(m_save, &QPushButton::clicked, this, &ShotWindow::Save);
    connect(m_copy, &QPushButton::clicked, this, [this] {
        if (!CopyShot(m_image))
            QMessageBox::warning(this, windowTitle(), tr("The screenshot could not be copied."));
    });
    Show({});
}

void ShotWindow::Show(QImage const& image)
{
    m_image = image;
    m_copy->setEnabled(!image.isNull());
    m_save->setEnabled(!image.isNull());
    if (image.isNull()) {
        m_preview->setText({});
        m_size->setText(tr("There is no screenshot yet."));
        return;
    }
    bool const fits = image.width() <= s_previewSize.width() && image.height() <= s_previewSize.height();
    m_preview->setPixmap(QPixmap::fromImage(fits ? image : image.scaled(s_previewSize, Qt::KeepAspectRatio, Qt::SmoothTransformation)));
    m_size->setText(tr("%1 x %2 pixels").arg(image.width()).arg(image.height()));
}

void ShotWindow::Take(ShotKind kind)
{
    m_kind->button(int(kind))->setChecked(true);
    Take(ShotOptions { .kind = kind });
}

void ShotWindow::TakeAsChosen()
{
    ShotOptions const options { .kind = ShotKind(m_kind->checkedId()), .delay = m_delay->value(), .withCursor = m_cursor->isChecked() };
    // This window must not be in the picture, nor its shadow.
    hide();
    QTimer::singleShot(200, this, [this, options] { Take(options); });
}

void ShotWindow::Take(ShotOptions const& options)
{
    QString error;
    auto const image = TakeShot(options, error);
    if (!error.isEmpty())
        QMessageBox::warning(nullptr, windowTitle(), error);
    if (image.isNull() && !m_shown) {
        qApp->quit();
        return;
    }
    if (!image.isNull())
        Show(image);
    m_shown = true;
    show();
}

void ShotWindow::closeEvent(QCloseEvent*) { qApp->quit(); }

void ShotWindow::keyPressEvent(QKeyEvent* event)
{
    if (event->matches(QKeySequence::Cancel))
        close();
    else if (event->matches(QKeySequence::Copy) && m_copy->isEnabled())
        m_copy->click();
    else if (event->matches(QKeySequence::Save) && m_save->isEnabled())
        m_save->click();
    else
        QWidget::keyPressEvent(event);
}

void ShotWindow::Save()
{
    auto const directory = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    auto const path = QFileDialog::getSaveFileName(this, tr("Save Screenshot"), directory + QLatin1Char('/') + ShotName(), tr("Pictures (*.png *.jpg *.bmp *.webp)"));
    if (!path.isEmpty() && !m_image.save(path))
        QMessageBox::warning(this, windowTitle(), tr("%1 could not be saved.").arg(path));
}

}
