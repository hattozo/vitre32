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
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QListWidget>
#include <QPainter>
#include <QVBoxLayout>

#include <algorithm>
#include <utility>

namespace Vitre {

static QString Tr(char const* text) { return QCoreApplication::translate("Vitre::AutoPlayWindow", text); }

namespace {

// One line for what, and one for the program, as measured in Windows 7
class ChoiceButton final : public QAbstractButton {
public:
    explicit ChoiceButton(AutoPlayWindow::Choice const& choice)
        : m_choice(choice)
    {
        setAccessibleName(choice.name);
        setAttribute(Qt::WA_Hover);
        setFocusPolicy(Qt::StrongFocus);
        setFixedHeight(42);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        if (HasVistaLook() && (underMouse() || hasFocus()))
            DrawVistaSelection(painter, rect(), hasFocus(), underMouse(), true);
        else if (underMouse() || hasFocus())
            painter.fillRect(rect(), palette().color(QPalette::Highlight));
        bool const isMarked = !HasVistaLook() && (underMouse() || hasFocus());
        m_choice.icon.paint(&painter, 9, 5, 32, 32);
        QRect const text(50, 5, width() - 56, 32);
        painter.setPen(palette().color(isMarked ? QPalette::HighlightedText : QPalette::Text));
        painter.drawText(text, Qt::AlignLeft | (m_choice.program.isEmpty() ? Qt::AlignVCenter : Qt::AlignTop), m_choice.name);
        if (!isMarked)
            painter.setPen(QColor(109, 109, 109));
        painter.drawText(text, Qt::AlignLeft | Qt::AlignBottom, m_choice.program);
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

// The name of a group and a line up to the edge
class GroupHeading final : public QWidget {
public:
    explicit GroupHeading(QString text)
        : m_text(std::move(text))
    {
        setFixedHeight(20);
        setAccessibleName(m_text);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setPen(HasVistaLook() ? QColor(0, 51, 153) : palette().color(QPalette::Text));
        painter.drawText(rect(), Qt::AlignLeft | Qt::AlignVCenter, m_text);
        int const from = fontMetrics().horizontalAdvance(m_text) + 8;
        painter.fillRect(from, height() / 2 + 1, std::max(0, width() - from), 1, QColor(223, 223, 223));
    }

private:
    QString m_text;
};

}

AutoPlayWindow::AutoPlayWindow(QIcon const& icon, QString const& name, QString const& key, QString const& kind, QList<Choice> choices)
{
    setAttribute(Qt::WA_DeleteOnClose);
    MarkAsDialog(*this);
    auto const act = [this, key](Choice const& choice, bool always) {
        if (always) {
            auto settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
            AutoPlay::Set(settings, key, AutoPlay::Action(choice.remembered));
            settings.Save(XdgPaths::SettingsFile());
        }
        close();
        if (choice.act)
            choice.act();
    };
    if (XdgPaths::IsSince("Vista"))
        MakeVista(icon, name, kind, choices, act);
    else
        MakeClassic(icon, name, kind, choices, act);
}

void AutoPlayWindow::MakeVista(QIcon const& icon, QString const& name, QString const& kind, QList<Choice> const& choices, Act const& act)
{
    setWindowTitle(Tr("AutoPlay"));
    setWindowIcon(QIcon::fromTheme(QStringLiteral("autoplay"), icon));
    setBackgroundRole(QPalette::Base);
    setAutoFillBackground(true);
    auto* column = new QVBoxLayout(this);
    column->setContentsMargins(11, 11, 11, 13);
    column->setSpacing(0);
    auto* top = new QHBoxLayout;
    top->setSpacing(9);
    auto* picture = new QLabel;
    picture->setPixmap(icon.pixmap(32, 32));
    auto* title = new QLabel(name);
    title->setTextFormat(Qt::PlainText); // what is written on a drive can't be trusted
    title->setWordWrap(true);
    auto large = title->font();
    large.setPixelSize(16);
    title->setFont(large);
    if (HasVistaLook()) {
        auto colors = title->palette();
        colors.setColor(QPalette::WindowText, QColor(0, 51, 153));
        title->setPalette(colors);
    }
    top->addWidget(picture);
    top->addWidget(title, 1);
    column->addLayout(top);
    column->addSpacing(9);
    auto* always = new QCheckBox(Tr("A&lways do this for %1:").arg(kind.size() > 1 && kind[1].isUpper() ? kind : kind.left(1).toLower() + kind.mid(1)));
    column->addWidget(always);
    QString group;
    bool isFirst = true;
    for (auto const& choice : choices) {
        if (!choice.act)
            continue; // the X does nothing, too
        if (choice.group != std::exchange(group, choice.group) || isFirst) {
            column->addSpacing(9);
            column->addWidget(new GroupHeading(choice.group));
            column->addSpacing(2);
        }
        auto* button = new ChoiceButton(choice);
        column->addWidget(button);
        if (std::exchange(isFirst, false))
            button->setFocus();
        connect(button, &QAbstractButton::clicked, this, [choice, always, act] { act(choice, always->isChecked()); });
    }
    column->addSpacing(14);
    auto* more = new QLabel(QStringLiteral("<a href=\"#\">%1</a>").arg(Tr("View more AutoPlay options in Control Panel")));
    connect(more, &QLabel::linkActivated, this, [this] {
        Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/FileManager"), QStringLiteral("control:/AutoPlay") });
        close();
    });
    column->addWidget(more);
    setFixedWidth(318);
}

// The name of the drive is the title, and there is a list with buttons.
void AutoPlayWindow::MakeClassic(QIcon const& icon, QString const& name, QString const& kind, QList<Choice> const& choices, Act const& act)
{
    setWindowTitle(QString(name).replace(QLatin1Char('\n'), QLatin1Char(' ')));
    setWindowIcon(icon);
    auto* column = new QVBoxLayout(this);
    column->setContentsMargins(11, 11, 11, 11);
    column->setSpacing(7);
    auto* text = new QLabel(Tr("Windows can perform the same action each time you insert a disk or connect a device with this kind of file:"));
    text->setWordWrap(true);
    column->addWidget(text);
    auto* line = new QHBoxLayout;
    auto* picture = new QLabel;
    picture->setPixmap(icon.pixmap(16, 16));
    line->addSpacing(10);
    line->addWidget(picture);
    line->addWidget(new QLabel(kind), 1);
    column->addLayout(line);
    column->addWidget(new QLabel(Tr("What do you want Windows to do?")));
    auto* list = new QListWidget;
    list->setIconSize({ 32, 32 });
    list->setAccessibleName(Tr("What do you want Windows to do?"));
    for (auto const& choice : choices) {
        auto* item = new QListWidgetItem(choice.icon, choice.program.isEmpty() ? choice.name : choice.name + QLatin1Char('\n') + choice.program, list);
        item->setSizeHint({ 200, 38 });
    }
    list->setCurrentRow(0);
    list->setFixedHeight(int(std::min<qsizetype>(choices.size(), 5)) * 38 + 5);
    column->addWidget(list);
    auto* always = new QCheckBox(Tr("&Always do the selected action."));
    column->addWidget(always);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    column->addWidget(buttons);
    auto const accept = [choices, list, always, act] {
        if (int const row = list->currentRow(); row >= 0)
            act(choices[row], always->isChecked());
    };
    connect(buttons, &QDialogButtonBox::accepted, this, accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QWidget::close);
    connect(list, &QListWidget::itemActivated, this, accept);
    setFixedWidth(346);
}

}
