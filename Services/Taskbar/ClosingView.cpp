// SPDX-License-Identifier: BSD-2-Clause
#include "ClosingView.h"

#include <LibVitreQtTheme/LanguageTexts.h>
#include <LibVitreShell/LogonView.h>

#include <QAbstractButton>
#include <QKeyEvent>
#include <QPainter>
#include <QScrollBar>
#include <QWheelEvent>

#include <algorithm>

namespace Vitre {

// Of dialog 20 in winsrv.dll at 96 dpi, from its corner
static constexpr QSize s_size(466, 564);
static constexpr int s_title = 69; // the middle of the line
static constexpr int s_firstLine = 109;
static constexpr QRect s_list(0, 123, 440, 202);
static constexpr int s_secondLine = 341;
static constexpr int s_question = 360;
static constexpr QRect s_forceButton(201, 443, 123, 28);
static constexpr QRect s_cancelButton(338, 443, 123, 28);

static QFont Letters(int pixels)
{
    QFont font(FamilyForLanguage("Segoe UI"));
    font.setPixelSize(pixels);
    return font;
}

ClosingView::ClosingView(std::optional<Power::Action> action)
    : m_action(action)
    , m_force(MakeLogonButton(QString(), this))
    , m_cancel(MakeLogonButton(QString(), this))
    , m_scrollBar(new QScrollBar(Qt::Vertical, this))
{
    setFocusProxy(m_cancel);
    m_scrollBar->hide();
    connect(m_scrollBar, &QScrollBar::valueChanged, this, qOverload<>(&QWidget::update));
    connect(m_force, &QAbstractButton::clicked, this, [this] { m_isAsking ? Q_EMIT Forced() : AskAgain(true); });
    connect(m_cancel, &QAbstractButton::clicked, this, [this] { m_isAsking ? AskAgain(false) : Q_EMIT Canceled(); });
    AskAgain(false);
}

void ClosingView::AskAgain(bool isAsking)
{
    m_isAsking = isAsking;
    auto const label = [](QAbstractButton& button, QString const& text) {
        button.setText(text);
        button.setAccessibleName(QString(text).remove(QLatin1Char('&')));
    };
    label(*m_force, isAsking ? tr("&Yes") : !m_action ? tr("&Force log off") : *m_action == Power::Action::Restart ? tr("&Force restart") : tr("&Force shut down"));
    label(*m_cancel, isAsking ? tr("&No") : tr("&Cancel"));
    // Enter must not end anything by accident.
    m_cancel->setFocus();
    update();
}

void ClosingView::SetPrograms(QList<Program> const& programs, bool areInBackground)
{
    if (programs == m_programs && areInBackground == m_areInBackground)
        return;
    m_programs = programs;
    m_areInBackground = areInBackground;
    Arrange();
    update();
}

QPoint ClosingView::Corner() const { return { (width() - s_size.width()) / 2, std::max(-40, (height() - s_size.height()) / 2) }; }

void ClosingView::Arrange()
{
    auto const corner = Corner();
    m_force->setGeometry(s_forceButton.translated(corner));
    m_cancel->setGeometry(s_cancelButton.translated(corner));
    int height = 0;
    for (auto const& program : m_programs)
        height += HeightOf(program);
    // The last one has some empty space below it.
    int const beyond = std::max(0, height - 20 - s_list.height());
    m_scrollBar->setRange(0, beyond);
    m_scrollBar->setPageStep(s_list.height());
    m_scrollBar->setSingleStep(31);
    m_scrollBar->setGeometry(QRect(s_list.right() + 10, s_list.top(), 17, s_list.height()).translated(corner));
    m_scrollBar->setVisible(beyond > 0);
}

void ClosingView::resizeEvent(QResizeEvent*) { Arrange(); }

void ClosingView::wheelEvent(QWheelEvent* event) { m_scrollBar->setValue(m_scrollBar->value() - event->angleDelta().y() / 2); }

void ClosingView::keyPressEvent(QKeyEvent* event)
{
    if (event->key() == Qt::Key_Escape)
        m_cancel->click();
    else if (auto* button = event->key() == Qt::Key_Left ? m_force : event->key() == Qt::Key_Right ? m_cancel : nullptr)
        button->setFocus();
    event->accept();
}

// Only between the two buttons
bool ClosingView::focusNextPrevChild(bool)
{
    (m_cancel->hasFocus() ? m_force : m_cancel)->setFocus();
    return true;
}

void ClosingView::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.translate(Corner());
    painter.setPen(Qt::white);
    painter.setFont(Letters(21));
    auto const count = int(m_programs.size());
    painter.drawText(QRect(0, s_title - 20, s_size.width(), 40), Qt::AlignLeft | Qt::AlignVCenter,
        m_areInBackground ? tr("Waiting for background programs to close.") : count == 1 ? tr("1 program still needs to close:") : tr("%1 programs still need to close:").arg(count));
    // Lines that fade out at both ends
    for (int const y : { s_firstLine, s_secondLine }) {
        for (int x = 0; x < s_size.width(); ++x) {
            int const fromEnd = std::min(x, s_size.width() - 1 - x);
            painter.fillRect(x, y, 1, 1, QColor(255, 255, 255, std::min(89, fromEnd * 89 / 8)));
        }
    }
    painter.setFont(Letters(16));
    auto const ending = !m_action ? tr("logging off") : *m_action == Power::Action::Restart ? tr("restarting") : tr("shutting down");
    auto const force = !m_action ? tr("force log off") : *m_action == Power::Action::Restart ? tr("force restart") : tr("force shut down");
    painter.drawText(QRect(0, s_question, s_size.width() + 20, 50), Qt::AlignLeft | Qt::AlignTop,
        m_isAsking ? tr("If you %1 you may lose work that you haven't saved.\nDo you still want to %2?").arg(force, m_action && *m_action != Power::Action::Restart ? tr("force shutdown") : force)
                   : tr("To close the program that is preventing Windows from\n%1, click Cancel, and then close the program.").arg(ending));
    painter.setClipRect(s_list.adjusted(0, 0, 0, 14));
    int y = s_list.top() - m_scrollBar->value();
    for (auto const& program : m_programs) {
        program.icon.paint(&painter, QRect(0, y + (program.isWaitedFor ? 16 : 7), 32, 32));
        painter.setPen(Qt::white);
        painter.setFont(Letters(15));
        QRect const line(40, y + 9, s_list.width() - 40, 24);
        auto const name = program.isWaitedFor ? tr("(Waiting for) %1").arg(program.name) : program.name;
        painter.drawText(line, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, painter.fontMetrics().elidedText(name, Qt::ElideRight, line.width()));
        if (program.isWaitedFor) {
            painter.setPen(QColor(255, 204, 153));
            painter.setFont(Letters(13));
            painter.drawText(line.translated(0, 22), Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, tr("This program is preventing Windows from %1.").arg(ending));
        }
        y += HeightOf(program);
    }
}

}
