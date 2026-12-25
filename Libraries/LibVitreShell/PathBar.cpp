// SPDX-License-Identifier: BSD-2-Clause
#include "PathBar.h"

#include "Places.h"

#include <QCollator>
#include <QCompleter>
#include <QDir>
#include <QFileSystemModel>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QStackedLayout>
#include <QStyleOptionFrame>
#include <QStylePainter>
#include <QToolButton>

namespace Vitre {

static constexpr int s_mostEntries = 200; // of a menu

PathBar::PathBar(QWidget* parent)
    : QWidget(parent)
    , m_stack(new QStackedLayout(this))
    , m_buttons(new QWidget)
    , m_row(new QHBoxLayout(m_buttons))
    , m_more(new QToolButton)
    , m_edit(new QLineEdit)
{
    setFixedHeight(22);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_stack->setContentsMargins(2, 2, 2, 2);
    m_row->setContentsMargins(1, 0, 0, 0);
    m_row->setSpacing(0);
    m_row->addWidget(m_more);
    m_row->addStretch(1);
    m_more->setText(QStringLiteral("\u00ab"));
    m_more->setAutoRaise(true);
    m_more->setFocusPolicy(Qt::NoFocus);
    m_more->setAccessibleName(tr("Folders before"));
    connect(m_more, &QToolButton::clicked, this, [this] {
        QMenu menu;
        for (auto const& crumb : m_crumbs) {
            if (crumb.name->isHidden())
                menu.addAction(IconOfPlace(crumb.path), crumb.name->text(), this, [this, path = crumb.path] { Q_EMIT Chosen(path); });
        }
        menu.exec(m_more->mapToGlobal(QPoint(0, m_more->height())));
    });
    m_edit->setFrame(false);
    m_edit->setAccessibleName(tr("Folder"));
    m_edit->installEventFilter(this);
    auto* model = new QFileSystemModel(m_edit);
    model->setFilter(QDir::Dirs | QDir::NoDotAndDotDot | QDir::Drives);
    model->setRootPath(QString());
    m_edit->setCompleter(new QCompleter(model, m_edit));
    connect(m_edit, &QLineEdit::returnPressed, this, [this] {
        auto text = m_edit->text().trimmed();
        if (text == QLatin1String("~") || text.startsWith(QLatin1String("~/")))
            text.replace(0, 1, QDir::homePath());
        m_stack->setCurrentWidget(m_buttons);
        if (!text.isEmpty())
            Q_EMIT Chosen(QDir::cleanPath(QDir(m_path).absoluteFilePath(text)));
    });
    m_stack->addWidget(m_buttons);
    m_stack->addWidget(m_edit);
}

void PathBar::SetTitle(QIcon const& icon, QString const& title)
{
    for (auto const& crumb : m_crumbs) {
        delete crumb.name;
        delete crumb.arrow;
    }
    m_crumbs.clear();
    auto* name = new QToolButton;
    name->setIcon(icon);
    name->setText(title);
    name->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    name->setAutoRaise(true);
    name->setFocusPolicy(Qt::NoFocus);
    m_row->insertWidget(1, name);
    auto* arrow = new QToolButton;
    arrow->hide();
    m_row->insertWidget(2, arrow);
    m_crumbs.append({ m_path, name, arrow });
    m_stack->setCurrentWidget(m_buttons);
    Fit();
}

void PathBar::SetPath(QString const& path)
{
    m_path = path;
    for (auto const& crumb : m_crumbs) {
        // One of them may be what was clicked.
        crumb.name->hide();
        crumb.arrow->hide();
        crumb.name->deleteLater();
        crumb.arrow->deleteLater();
    }
    m_crumbs.clear();
    // From the nearest place that has a name of its own
    QStringList paths;
    auto const wine = WineDrive();
    for (QDir directory(path);; directory.setPath(QFileInfo(directory.absolutePath()).absolutePath())) {
        auto const step = directory.absolutePath();
        paths.prepend(step);
        if (step == QDir::homePath() || step == wine || QFileInfo(step).isRoot())
            break;
    }
    int at = 1;
    for (auto const& step : paths) {
        auto* name = new QToolButton;
        name->setText(QString(step == QDir::homePath() ? QFileInfo(step).fileName() : NameOfPlace(step)).replace(QLatin1Char('&'), QLatin1String("&&")));
        if (at == 1) {
            name->setIcon(step == QDir::homePath() ? QIcon::fromTheme(QStringLiteral("user-home"), QIcon::fromTheme(QStringLiteral("folder"))) : IconOfPlace(step));
            name->setIconSize({ 16, 16 });
            name->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        }
        auto* arrow = new QToolButton;
        arrow->setArrowType(Qt::RightArrow);
        arrow->setFixedWidth(13);
        arrow->setAccessibleName(tr("Folders in %1").arg(name->text()));
        for (auto* button : { name, arrow }) {
            button->setAutoRaise(true);
            button->setFocusPolicy(Qt::NoFocus);
            button->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
            m_row->insertWidget(at++, button);
        }
        connect(name, &QToolButton::clicked, this, [this, step] { Q_EMIT Chosen(step); });
        connect(arrow, &QToolButton::pressed, this, [this, arrow, step] { ShowChildren(*arrow, step); });
        m_crumbs.append({ step, name, arrow });
    }
    m_stack->setCurrentWidget(m_buttons);
    Fit();
}

void PathBar::ShowChildren(QToolButton& arrow, QString const& path)
{
    auto names = QDir(path).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    QCollator order;
    order.setNumericMode(true);
    order.setCaseSensitivity(Qt::CaseInsensitive);
    std::sort(names.begin(), names.end(), order);
    QMenu menu;
    auto const icon = QIcon::fromTheme(QStringLiteral("folder"));
    for (auto name : names.mid(0, s_mostEntries)) {
        auto const child = QDir(path).filePath(name);
        auto* action = menu.addAction(icon, name.replace(QLatin1Char('&'), QLatin1String("&&")), this, [this, child] { Q_EMIT Chosen(child); });
        if (m_path == child || m_path.startsWith(child + QLatin1Char('/')))
            menu.setDefaultAction(action);
    }
    if (names.isEmpty())
        menu.addAction(tr("(Empty)"))->setEnabled(false);
    menu.exec(arrow.mapToGlobal(QPoint(0, arrow.height())));
    arrow.setDown(false);
}

// The last ones matter most.
void PathBar::Fit()
{
    int space = width() - 4 - 30; // something to click at the end
    bool fits = true;
    for (qsizetype i = m_crumbs.size() - 1; i >= 0; --i) {
        auto const& crumb = m_crumbs[i];
        space -= crumb.name->sizeHint().width() + (crumb.arrow->isHidden() && m_crumbs.size() == 1 ? 0 : crumb.arrow->width());
        fits = fits && (space >= (i > 0 ? m_more->sizeHint().width() : 0) || i == m_crumbs.size() - 1);
        crumb.name->setVisible(fits);
        if (crumb.arrow->arrowType() != Qt::NoArrow)
            crumb.arrow->setVisible(fits);
    }
    m_more->setVisible(!fits);
}

void PathBar::Edit()
{
    m_edit->setText(m_path);
    m_stack->setCurrentWidget(m_edit);
    m_edit->setFocus();
    m_edit->selectAll();
}

void PathBar::resizeEvent(QResizeEvent*) { Fit(); }

void PathBar::mousePressEvent(QMouseEvent*) { Edit(); }

bool PathBar::eventFilter(QObject* object, QEvent* event)
{
    bool const isEscape = event->type() == QEvent::KeyPress && static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape;
    // Its completer's list takes the focus for a while.
    bool const isLeft = event->type() == QEvent::FocusOut && static_cast<QFocusEvent*>(event)->reason() != Qt::PopupFocusReason;
    if (object == m_edit && (isEscape || isLeft))
        m_stack->setCurrentWidget(m_buttons);
    if (isEscape) {
        nextInFocusChain()->setFocus();
        return true;
    }
    return QWidget::eventFilter(object, event);
}

void PathBar::paintEvent(QPaintEvent*)
{
    QStylePainter painter(this);
    QStyleOptionFrame option;
    option.initFrom(this);
    option.lineWidth = 2;
    option.midLineWidth = 0;
    option.state |= QStyle::State_Sunken;
    painter.drawPrimitive(QStyle::PE_PanelLineEdit, option);
}

}
