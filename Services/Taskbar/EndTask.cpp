// SPDX-License-Identifier: BSD-2-Clause
#include "EndTask.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreTheme/Skin.h>
#include <LibVitreWayland/ShellClient.h>

#include <QAbstractButton>
#include <QApplication>
#include <QCoreApplication>
#include <QDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QStyleOption>
#include <QTimer>
#include <QVariantAnimation>
#include <QVBoxLayout>

namespace Vitre {

static QString Tr(char const* text) { return QCoreApplication::translate("EndTask", text); }

static void Ask(ShellWindow& window)
{
    auto* dialog = new QDialog;
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle(Tr("End Program - %1").arg(window.Title()));
    auto* layout = new QVBoxLayout(dialog);
    layout->setContentsMargins(11, 11, 11, 11);
    layout->setSpacing(12);
    for (auto const& text : { Tr("This program is not responding."), Tr("To return to Windows and check the status of the program, click Cancel."),
             Tr("If you choose to end the program immediately, you will lose any unsaved data. To end the program now, click End Now.") }) {
        auto* label = new QLabel(text);
        label->setWordWrap(true);
        label->setFixedWidth(320);
        layout->addWidget(label);
    }
    auto* row = new QHBoxLayout;
    row->addStretch(1);
    auto* end = new QPushButton(Tr("&End Now"));
    auto* cancel = new QPushButton(Tr("Cancel"));
    for (auto* button : { end, cancel }) {
        button->setFixedSize(75, 23);
        row->addWidget(button);
    }
    layout->addLayout(row);
    cancel->setDefault(true);
    cancel->setFocus();
    QObject::connect(end, &QPushButton::clicked, &window, [&window] { window.Kill(); });
    QObject::connect(end, &QPushButton::clicked, dialog, &QDialog::close);
    QObject::connect(cancel, &QPushButton::clicked, dialog, &QDialog::close);
    // It may have been slow only.
    QObject::connect(&window, &QObject::destroyed, dialog, &QDialog::close);
    layout->setSizeConstraint(QLayout::SetFixedSize);
    MarkAsDialog(*dialog);
    dialog->show();
}

void EndTask(ShellWindow& window)
{
    window.Close();
    QTimer::singleShot(3000, &window, [&window] { Ask(window); });
}

namespace {

// A choice with a green arrow
class CommandLink final : public QAbstractButton {
public:
    CommandLink(QString const& text, QWidget* parent)
        : QAbstractButton(parent)
    {
        setText(text);
        setAccessibleName(text);
        setAttribute(Qt::WA_Hover);
        setFocusPolicy(Qt::StrongFocus);
        resize(479, 41);
        // The one with the keyboard glows slowly.
        m_glow.setStartValue(0.0);
        m_glow.setKeyValueAt(0.5, 1.0);
        m_glow.setEndValue(0.0);
        m_glow.setDuration(2000);
        m_glow.setLoopCount(-1);
        connect(&m_glow, &QVariantAnimation::valueChanged, this, [this] { update(); });
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        QtCanvas canvas(painter);
        auto const* skin = ThemeWatcher::Instance().Current().GetSkin();
        int const state = isDown() ? 2 : underMouse() ? 1 : hasFocus() ? 4 : 0;
        if (skin && skin->Has("button.commandlinkglyph")) {
            skin->Draw(canvas, FromQRect(rect()), "button.commandlink", state);
            if (state == 4)
                skin->DrawFaded(canvas, FromQRect(rect()), "button.commandlink", 5, m_glow.currentValue().toDouble());
            auto const size = skin->SizeOf("button.commandlinkglyph");
            skin->Draw(canvas, { 6, (height() - size.height) / 2, size.width, size.height }, "button.commandlinkglyph", state);
        } else if (hasFocus()) {
            QStyleOptionFocusRect option;
            option.initFrom(this);
            style()->drawPrimitive(QStyle::PE_FrameFocusRect, &option, &painter, this);
        }
        auto large = font();
        large.setPixelSize(16);
        painter.setFont(large);
        painter.setPen(underMouse() ? QColor(7, 74, 229) : QColor(21, 28, 85));
        painter.drawText(rect().adjusted(32, 0, 0, -1), Qt::AlignLeft | Qt::AlignVCenter, text());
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
    void focusInEvent(QFocusEvent* event) override
    {
        m_glow.start();
        QAbstractButton::focusInEvent(event);
    }
    void focusOutEvent(QFocusEvent* event) override
    {
        m_glow.stop();
        QAbstractButton::focusOutEvent(event);
    }

private:
    QVariantAnimation m_glow;
};

// The arrow in a circle that shows more
class Expander final : public QAbstractButton {
public:
    explicit Expander(QWidget* parent)
        : QAbstractButton(parent)
    {
        setCheckable(true);
        setAttribute(Qt::WA_Hover);
        resize(220, 21);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        QtCanvas canvas(painter);
        // Each state is a part of its own.
        static constexpr char const* states[] = { "normal", "hover", "pressed", "expandednormal", "expandedhover", "expandedpressed" };
        auto const part = std::string("taskdialog.expandobutton(") + states[(isChecked() ? 3 : 0) + (isDown() ? 2 : underMouse() ? 1 : 0)] + ')';
        if (auto const* skin = ThemeWatcher::Instance().Current().GetSkin(); skin && skin->Has(part)) {
            auto const size = skin->SizeOf(part);
            skin->Draw(canvas, { 0, (height() - size.height) / 2, size.width, size.height }, part);
        }
        painter.drawText(rect().adjusted(27, 0, 0, -1), Qt::AlignLeft | Qt::AlignVCenter, text());
    }
};

// The base of both windows, which goes away when there is nothing left to ask
class HangQuestion : public QDialog {
public:
    explicit HangQuestion(ShellWindow& window)
        : m_window(&window)
    {
        setAttribute(Qt::WA_DeleteOnClose);
        MarkAsDialog(*this);
        SetWindowProgram(*this, QStringLiteral("org.vitre32.NotResponding"));
        QObject::connect(&window, &QObject::destroyed, this, &QDialog::close);
        // It answers again.
        QObject::connect(&window, &ShellWindow::Changed, this, [this, &window] {
            if (!window.Title().endsWith(QLatin1String("(Not Responding)")))
                close();
        });
    }

    bool IsAbout(ShellWindow const& window) const { return m_window == &window; }

private:
    ShellWindow const* m_window; // only compared
};

// The one before Vista
class EndProcessDialog final : public HangQuestion {
public:
    explicit EndProcessDialog(ShellWindow& window)
        : HangQuestion(window)
    {
        setWindowTitle(Tr("Microsoft Windows"));
        auto* text = new QLabel(Tr("The application is not responding. The program may respond again if you wait.\n\nDo you want to end this process?"), this);
        text->setWordWrap(true);
        text->setAlignment(Qt::AlignLeft | Qt::AlignTop);
        text->setGeometry(10, 11, 272, 56);
        auto* end = new QPushButton(Tr("End Process"), this);
        auto* cancel = new QPushButton(Tr("Cancel"), this);
        end->setGeometry(107, 81, 84, 23);
        cancel->setGeometry(197, 81, 84, 23);
        end->setDefault(true);
        end->setFocus();
        setFixedSize(294, 115);
        QObject::connect(end, &QPushButton::clicked, &window, [&window] { window.Kill(); });
        QObject::connect(end, &QPushButton::clicked, this, &QDialog::close);
        QObject::connect(cancel, &QPushButton::clicked, this, &QDialog::close);
    }
};

class HangDialog final : public HangQuestion {
public:
    HangDialog(ShellWindow& window, QString const& name, QIcon const& icon)
        : HangQuestion(window)
        , m_expander(new Expander(this))
        , m_details(new QLabel(this))
    {
        setWindowTitle(name);
        setWindowIcon(icon);
        auto* title = new QLabel(Tr("%1 is not responding").arg(name), this);
        auto large = font();
        large.setPixelSize(16);
        title->setFont(large);
        title->setStyleSheet(QStringLiteral("color: #003399"));
        title->setGeometry(10, 9, s_width - 20, 24);
        auto* text = new QLabel(Tr("If you close the program, you might lose information."), this);
        text->setGeometry(10, 46, s_width - 20, 16);
        auto* close = new CommandLink(Tr("Close the program"), this);
        auto* wait = new CommandLink(Tr("Wait for the program to respond"), this);
        close->move(11, 77);
        wait->move(11, 118);
        wait->setFocus();
        m_expander->setText(Tr("View problem details"));
        m_expander->move(10, s_white + 9);
        QStringList lines { Tr("Title:\t%1").arg(window.Title()), Tr("Program:\t%1").arg(window.AppId()) };
        if (window.ProcessId() > 0) {
            QFileInfo const program(QStringLiteral("/proc/%1/exe").arg(window.ProcessId()));
            lines << Tr("File:\t%1").arg(program.symLinkTarget()) << Tr("Process:\t%1").arg(window.ProcessId());
        }
        m_details->setText(lines.join(QLatin1Char('\n')));
        m_details->setTextInteractionFlags(Qt::TextSelectableByMouse);
        m_details->setGeometry(37, s_white + 42, s_width - 50, 70);
        m_details->hide();
        setFixedSize(s_width, s_white + s_strip);
        QObject::connect(m_expander, &QAbstractButton::toggled, this, [this](bool isOpen) {
            m_expander->setText(isOpen ? Tr("Hide problem details") : Tr("View problem details"));
            m_details->setVisible(isOpen);
            setFixedHeight(s_white + s_strip + (isOpen ? 80 : 0));
        });
        QObject::connect(close, &QAbstractButton::clicked, &window, [&window] { window.Kill(); });
        QObject::connect(close, &QAbstractButton::clicked, this, &QDialog::close);
        QObject::connect(wait, &QAbstractButton::clicked, this, &QDialog::close);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.fillRect(rect(), Qt::white);
        painter.fillRect(0, s_white, width(), height() - s_white, QColor(240, 240, 240));
        painter.fillRect(0, s_white, width(), 1, QColor(223, 223, 223));
    }

private:
    static constexpr int s_width = 502;
    static constexpr int s_white = 169;
    static constexpr int s_strip = 40;
    Expander* m_expander;
    QLabel* m_details;
};

}

void AskAboutHanging(ShellWindow& window, QString const& name, QIcon const& icon)
{
    for (auto* other : QApplication::topLevelWidgets()) {
        if (auto* question = dynamic_cast<HangQuestion*>(other); question && question->isVisible() && question->IsAbout(window)) {
            question->activateWindow();
            return;
        }
    }
    QDialog* question = nullptr;
    if (XdgPaths::IsSince("Vista"))
        question = new HangDialog(window, name, icon);
    else
        question = new EndProcessDialog(window);
    question->show();
}

}
