// SPDX-License-Identifier: BSD-2-Clause
#include "AutoPlayWindow.h"

#include "Look.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreExplorer/VistaViews.h>
#include <LibVitreShell/AutoPlay.h>
#include <LibVitreShell/Launcher.h>
#include <LibVitreWayland/ShellClient.h>

#include <QAbstractButton>
#include <QCheckBox>
#include <QCoreApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QPainter>
#include <QVBoxLayout>

#include <utility>

namespace Vitre {

static QString Tr(char const* text) { return QCoreApplication::translate("Vitre::AutoPlayWindow", text); }

namespace {

class ChoiceButton final : public QAbstractButton {
public:
    explicit ChoiceButton(AutoPlayWindow::Choice const& choice)
        : m_choice(choice)
    {
        setAccessibleName(choice.name);
        setAttribute(Qt::WA_Hover);
        setFocusPolicy(Qt::StrongFocus);
        setFixedHeight(46);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        bool const isLit = underMouse() || hasFocus();
        bool const isVista = HasVistaLook();
        if (isVista)
            DrawVistaSelection(painter, rect().adjusted(0, 1, -1, -1), hasFocus(), underMouse(), true);
        else if (isLit)
            painter.fillRect(rect(), palette().color(QPalette::Highlight));
        m_choice.icon.paint(&painter, 8, 7, 32, 32);
        painter.setPen(palette().color(isLit && !isVista ? QPalette::HighlightedText : QPalette::Text));
        QRect const text(48, 6, width() - 54, 34);
        painter.drawText(text, int(Qt::AlignLeft | (m_choice.program.isEmpty() ? Qt::AlignVCenter : Qt::AlignTop)) | int(Qt::TextWordWrap), m_choice.name);
        if (!m_choice.program.isEmpty()) {
            if (!isLit || isVista)
                painter.setPen(palette().color(QPalette::PlaceholderText));
            painter.drawText(text, Qt::AlignLeft | Qt::AlignBottom, m_choice.program);
        }
    }
    void keyPressEvent(QKeyEvent* event) override
    {
        if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter)
            click();
        else if (event->key() == Qt::Key_Up || event->key() == Qt::Key_Down)
            focusNextPrevChild(event->key() == Qt::Key_Down);
        else
            QAbstractButton::keyPressEvent(event);
    }

private:
    AutoPlayWindow::Choice m_choice;
};

}

AutoPlayWindow::AutoPlayWindow(QIcon const& icon, QString const& name, QString const& key, QString const& kind, QList<Choice> choices)
{
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowTitle(Tr("AutoPlay"));
    setWindowIcon(QIcon::fromTheme(QStringLiteral("autoplay"), icon));
    MarkAsDialog(*this);
    setBackgroundRole(QPalette::Base);
    setAutoFillBackground(true);
    auto* column = new QVBoxLayout(this);
    column->setContentsMargins(11, 11, 11, 11);
    column->setSpacing(4);
    auto* top = new QHBoxLayout;
    auto* picture = new QLabel;
    picture->setPixmap(icon.pixmap(48, 48));
    auto* title = new QLabel(name);
    title->setTextFormat(Qt::PlainText); // what is written on a drive can't be trusted
    title->setWordWrap(true);
    auto large = title->font();
    large.setPixelSize(16);
    title->setFont(large);
    top->addWidget(picture);
    top->addSpacing(6);
    top->addWidget(title, 1);
    column->addLayout(top);
    column->addSpacing(6);
    auto* always = new QCheckBox(Tr("A&lways do this for %1").arg(kind.toLower()));
    column->addWidget(always);
    column->addSpacing(6);
    auto* heading = new QLabel(Tr("General options"));
    if (HasVistaLook()) {
        auto colors = heading->palette();
        colors.setColor(QPalette::WindowText, QColor(0, 51, 153));
        heading->setPalette(colors);
    }
    column->addWidget(heading);
    bool isFirst = true;
    for (auto const& choice : choices) {
        auto* button = new ChoiceButton(choice);
        column->addWidget(button);
        if (std::exchange(isFirst, false))
            button->setFocus();
        connect(button, &QAbstractButton::clicked, this, [this, choice, always, key] {
            if (always->isChecked()) {
                auto settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
                AutoPlay::Set(settings, key, AutoPlay::Action(choice.remembered));
                settings.Save(XdgPaths::SettingsFile());
            }
            close();
            if (choice.act)
                choice.act();
        });
    }
    if (XdgPaths::IsSince("Vista")) {
        column->addSpacing(8);
        auto* more = new QLabel(QStringLiteral("<a href=\"#\">%1</a>").arg(Tr("View more AutoPlay options in Control Panel")));
        connect(more, &QLabel::linkActivated, this, [this] {
            Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/FileManager"), QStringLiteral("control:/AutoPlay") });
            close();
        });
        column->addWidget(more);
    }
    setFixedWidth(320);
}

}
