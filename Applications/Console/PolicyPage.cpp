// SPDX-License-Identifier: BSD-2-Clause
// The Local Group Policy Editor. The settings come from the files in PolicyDefinitions, and
// their state always from the file that the program in question reads itself.
#include "Console.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/PolicyFile.h>
#include <LibVitreShell/RootDialog.h>

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QSaveFile>
#include <QSpinBox>
#include <QStandardPaths>
#include <QTabWidget>
#include <QTemporaryFile>
#include <QTimer>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>

namespace Vitre {

namespace {

QString Tr(char const* text) { return QCoreApplication::translate("Vitre::Policy", text); }

using Policy::Info;
using Policy::Scope;
using Policy::State;
using Kind = Policy::Option::Kind;

// Those that this version of the desktop has, and of the programs that are here
bool IsThere(Info const& info, Scope scope)
{
    if (!(scope == Scope::Computer ? info.isForComputer : info.isForUser) || !Policy::IsForThis(info))
        return false;
    return info.needs.empty() || std::any_of(info.needs.begin(), info.needs.end(), [](auto const& program) { return !QStandardPaths::findExecutable(QString::fromStdString(program)).isEmpty(); });
}

QString StateText(PolicyFile::Found const& found)
{
    return found.isOther ? Tr("Custom: %1").arg(found.shown) : found.value.state == State::Enabled ? Tr("Enabled") : found.value.state == State::Disabled ? Tr("Disabled") : Tr("Not configured");
}

QString Supported(Info const& info)
{
    if (!info.target.empty())
        return Tr("%1. It is kept in %2.").arg(QString::fromStdString(info.folder).section(QLatin1Char('/'), -1), QString::fromStdString(info.target.substr(info.target.find(':') + 1)));
    return info.since == "2000" ? Tr("At least Windows 2000") : info.since == "XP" ? Tr("At least Windows XP") : info.since == "Vista" ? Tr("At least Windows Vista") : Tr("At least Windows 7");
}

bool WriteText(QWidget* parent, Scope scope, QString const& path, QByteArray const& text)
{
    if (scope == Scope::User) {
        QDir().mkpath(QFileInfo(path).path());
        QSaveFile file(path);
        if (file.open(QIODevice::WriteOnly) && file.write(text) == text.size() && file.commit())
            return true;
        QMessageBox::warning(parent, Tr("Local Group Policy Editor"), Tr("\"%1\" could not be saved.").arg(path));
        return false;
    }
    QTemporaryFile file(QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation) + QStringLiteral("/vitre32-policy.XXXXXX"));
    if (!file.open() || file.write(text) != text.size() || !file.flush())
        return false;
    return RootDialog::Run(parent, Tr("Local Group Policy Editor"), Tr("change the policies of this computer"),
        { QStandardPaths::findExecutable(QStringLiteral("install")), QStringLiteral("-D"), QStringLiteral("-m"), QStringLiteral("644"), QStringLiteral("-T"), QStringLiteral("--"), file.fileName(), path });
}

bool Write(QWidget* parent, Info const& info, Scope scope, Policy::Value const& value)
{
    auto const change = PolicyFile::Prepare(info, scope, value);
    if (!change.error.isEmpty()) {
        QMessageBox::warning(parent, Tr("Local Group Policy Editor"), change.error);
        return false;
    }
    return WriteText(parent, scope, change.path, change.text);
}

// A page with a list. In Windows 7 it is in a library that the import can't read, so it is
// drawn here, and also two pages for all policies.
QIcon PolicyIcon(bool all)
{
    if (!XdgPaths::IsSince("7"))
        return ConsoleWindow::Small("Console/policy", all ? 3 : 2, "text-x-generic");
    QPixmap picture(16, 16);
    picture.fill(Qt::transparent);
    QPainter painter(&picture);
    auto const page = [&](int x, int y, int width, int height, int lines) {
        painter.setPen(QColor(128, 128, 128));
        painter.setBrush(Qt::white);
        painter.drawRect(x, y, width - 1, height - 1);
        for (int line = 0; line < lines; ++line) {
            painter.fillRect(x + 2, y + 3 + 4 * line, 2, 2, QColor(60, 60, 60));
            painter.fillRect(x + 5, y + 3 + 4 * line, width - 7, 1, QColor(120, 150, 190));
        }
    };
    if (all) {
        page(0, 0, 10, 12, 2);
        page(5, 4, 10, 12, 2);
    } else {
        page(2, 1, 12, 14, 3);
    }
    painter.end();
    return QIcon(picture);
}

// Either half can be turned off as a whole.
void ShowProperties(QWidget* parent)
{
    auto* window = new QDialog(parent);
    window->setAttribute(Qt::WA_DeleteOnClose);
    window->setWindowTitle(Tr("Local Computer Policy Properties"));
    auto* column = new QVBoxLayout(window);
    auto* about = new QLabel(Tr("To turn off a part of the policies for a while without losing them, use these options. Policies of other programs are not affected."));
    about->setWordWrap(true);
    column->addWidget(about);
    QList<QCheckBox*> boxes;
    for (auto const scope : { Scope::Computer, Scope::User }) {
        auto* box = new QCheckBox(scope == Scope::Computer ? Tr("Disable &Computer Configuration settings") : Tr("Disable &User Configuration settings"));
        box->setChecked(Policy::IsOff(scope));
        boxes << box;
        column->addWidget(box);
    }
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    column->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::rejected, window, &QWidget::close);
    QObject::connect(buttons, &QDialogButtonBox::accepted, window, [window, boxes] {
        for (int i = 0; auto const scope : { Scope::Computer, Scope::User }) {
            if (bool const isOff = boxes[i++]->isChecked(); isOff != Policy::IsOff(scope) && !WriteText(window, scope, QString::fromStdString(Policy::FileOf(scope).string()), QByteArray::fromStdString(Policy::TextWithOff(scope, isOff))))
                return;
        }
        window->close();
    });
    window->setFixedWidth(380);
    window->show();
}

// One policy: a single window in Windows 7, and a sheet with tabs before
class PolicyWindow final : public QDialog {
public:
    PolicyWindow(QWidget* parent, QList<Info const*> all, int number, Scope scope, std::function<void()> changed)
        : QDialog(parent)
        , m_all(std::move(all))
        , m_scope(scope)
        , m_changed(std::move(changed))
        , m_isSheet(!XdgPaths::IsSince("7"))
    {
        setAttribute(Qt::WA_DeleteOnClose);
        m_name = new QLabel;
        m_name->setWordWrap(!m_isSheet);
        m_name->setTextFormat(Qt::PlainText);
        m_name->setAlignment(Qt::AlignLeft | Qt::AlignTop);
        m_previous = new QPushButton(m_isSheet ? Tr("&Previous Setting") : Tr("Previous Setting"));
        m_next = new QPushButton(m_isSheet ? Tr("&Next Setting") : Tr("Next Setting"));
        for (auto const& text : { Tr("Not &Configured"), Tr("&Enabled"), Tr("&Disabled") })
            m_states.addButton(new QRadioButton(text), int(m_states.buttons().size()));
        m_commentLabel = new QLabel(Tr("Comment:"));
        m_comment = new QPlainTextEdit;
        m_comment->setAccessibleName(Tr("Comment"));
        m_supported = new QPlainTextEdit;
        m_supported->setReadOnly(true);
        m_supported->setAccessibleName(Tr("Supported on"));
        m_frame = new QFrame;
        m_options = new QVBoxLayout(m_frame);
        m_help = new QPlainTextEdit;
        m_help->setReadOnly(true);
        m_help->setAccessibleName(Tr("Help"));
        m_icon = new QLabel;
        m_icon->setPixmap(PolicyIcon(false).pixmap(16, 16));
        auto* ok = new QPushButton(Tr("OK"));
        auto* cancel = new QPushButton(Tr("Cancel"));
        m_apply = new QPushButton(Tr("&Apply"));
        m_buttons = { ok, cancel, m_apply };
        m_isSheet ? MakeSheet() : MakeWindow();
        ok->setDefault(true);
        connect(ok, &QPushButton::clicked, this, [this] {
            if (Save())
                close();
        });
        connect(cancel, &QPushButton::clicked, this, &QWidget::close);
        connect(m_apply, &QPushButton::clicked, this, [this] { Save(); });
        connect(m_previous, &QPushButton::clicked, this, [this] { Move(-1); });
        connect(m_next, &QPushButton::clicked, this, [this] { Move(1); });
        connect(&m_states, &QButtonGroup::idClicked, this, [this] { Update(); });
        connect(m_comment, &QPlainTextEdit::textChanged, this, [this] { m_apply->setEnabled(true); });
        Show(number);
        m_states.checkedId() >= 0 ? m_states.checkedButton()->setFocus() : ok->setFocus();
    }

protected:
    void resizeEvent(QResizeEvent* event) override
    {
        QDialog::resizeEvent(event);
        if (!m_isSheet)
            Arrange();
    }

private:
    // As measured in Windows 7
    void MakeWindow()
    {
        m_optionsLabel = new QLabel(Tr("Options:"));
        m_helpLabel = new QLabel(Tr("Help:"));
        m_supportedLabel = new QLabel(Tr("Supported on:"));
        m_frame->setObjectName(QStringLiteral("options"));
        m_frame->setFrameStyle(int(QFrame::Box) | int(QFrame::Plain));
        m_frame->setBackgroundRole(QPalette::Base);
        m_frame->setAutoFillBackground(true);
        auto dark = m_frame->palette();
        dark.setColor(QPalette::WindowText, QColor(100, 100, 100));
        m_frame->setPalette(dark);
        for (QWidget* each : QList<QWidget*> { m_icon, m_name, m_previous, m_next, m_states.button(0), m_states.button(1), m_states.button(2), m_commentLabel, m_comment, m_supportedLabel, m_supported, m_optionsLabel, m_helpLabel, m_frame, m_help, m_buttons[0], m_buttons[1], m_buttons[2] })
            each->setParent(this);
        m_supported->viewport()->setBackgroundRole(QPalette::Window);
        setMinimumSize(560, 420);
        resize(686, 602);
        Arrange();
    }
    void Arrange()
    {
        int const width = this->width();
        int const height = this->height();
        m_icon->setGeometry(8, 14, 16, 16);
        m_name->setGeometry(31, 12, width - 345, 34);
        m_previous->setGeometry(width - 311, 14, 103, 28);
        m_next->setGeometry(width - 202, 14, 103, 28);
        for (int i = 0; i < 3; ++i)
            m_states.button(i)->setGeometry(9, 59 + 28 * i, 118, 18);
        m_commentLabel->setGeometry(132, 55, 84, 16);
        m_comment->setGeometry(218, 57, width - 229, 72);
        m_supportedLabel->setGeometry(132, 133, 84, 16);
        m_supported->setGeometry(218, 135, width - 229, 46);
        m_optionsLabel->setGeometry(6, 194, 200, 16);
        int const middle = width / 2 - 41;
        m_helpLabel->setGeometry(middle + 10, 194, 200, 16);
        int const high = height - 279;
        m_frame->setGeometry(4, 230, middle, high);
        m_help->setGeometry(middle + 8, 230, width - middle - 20, high);
        for (int i = 0; i < 3; ++i)
            m_buttons[i]->setGeometry(width - 246 + 81 * i, height - 34, 73, 24);
    }

    // From the dialogs 200 and 225 of gptext.dll
    void MakeSheet()
    {
        bool const isVista = XdgPaths::IsSince("Vista");
        auto const at = [isVista](int x, int y, int w, int h) { return isVista ? QRect(x * 7 / 4, y * 15 / 8, w * 7 / 4, h * 15 / 8) : QRect(x * 3 / 2, y * 13 / 8, w * 3 / 2, h * 13 / 8); };
        auto const size = at(0, 0, 252, 218).size();
        auto* tabs = new QTabWidget(this);
        QList<QWidget*> pages;
        for (auto const& name : isVista ? QStringList { Tr("Setting"), Tr("Explain"), Tr("Comment") } : QStringList { XdgPaths::IsSince("XP") ? Tr("Setting") : Tr("Policy"), Tr("Explain") }) {
            auto* page = new QWidget;
            page->setFixedSize(size);
            tabs->addTab(page, name);
            pages << page;
        }
        auto const put = [&](QWidget* what, int page, QRect const& where) {
            what->setParent(pages[page]);
            what->setGeometry(where);
        };
        put(m_icon, 0, QRect(at(7, 8, 16, 16).topLeft(), QSize(16, 16)));
        put(m_name, 0, at(20, 10, 225, 13));
        auto* line = new QFrame;
        line->setFrameStyle(int(QFrame::HLine) | int(QFrame::Sunken));
        put(line, 0, QRect(at(7, 25, 238, 1).topLeft(), QSize(at(0, 0, 238, 1).width(), 2)));
        for (int i = 0; i < 3; ++i)
            put(m_states.button(i), 0, at(7, 34 + 12 * i, 238, 10));
        m_frame->setFrameStyle(int(QFrame::StyledPanel) | int(QFrame::Sunken));
        put(m_frame, 0, at(7, 70, 238, XdgPaths::IsSince("XP") ? 115 : 125));
        if (XdgPaths::IsSince("XP")) {
            put(new QLabel(Tr("Supported on:")), 0, at(7, 187, 50, 9));
            m_supported->setFrameStyle(QFrame::NoFrame);
            m_supported->document()->setDocumentMargin(0);
            m_supported->viewport()->setAutoFillBackground(false);
            m_supported->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
            put(m_supported, 0, at(60, 187, 178, 9));
        } else {
            m_supported->setParent(this);
            m_supported->hide();
        }
        // Those two are on each page.
        put(m_previous, 0, at(7, 199, 75, 14));
        put(m_next, 0, at(86, 199, 75, 14));
        m_explained = new QLabel;
        m_explained->setTextFormat(Qt::PlainText);
        put(m_explained, 1, at(7, 7, 235, 10));
        put(m_help, 1, at(7, 19, 238, 176));
        if (isVista) {
            put(m_commentLabel, 2, at(7, 7, 235, 10));
            put(m_comment, 2, at(7, 19, 238, 176));
        } else {
            m_commentLabel->setParent(this);
            m_comment->setParent(this);
            m_commentLabel->hide();
            m_comment->hide(); // came with Windows Vista
        }
        connect(tabs, &QTabWidget::currentChanged, this, [this, pages](int page) {
            for (auto* button : { m_previous, m_next }) {
                button->setParent(pages[page]);
                button->show();
            }
        });
        auto* column = new QVBoxLayout(this);
        column->setContentsMargins(6, 7, 6, 7);
        column->setSpacing(7);
        column->addWidget(tabs);
        auto* row = new QHBoxLayout;
        row->setSpacing(6);
        row->addStretch();
        for (auto* button : m_buttons) {
            button->setFixedSize(75, 23);
            row->addWidget(button);
        }
        column->addLayout(row);
        column->setSizeConstraint(QLayout::SetFixedSize);
    }

    Info const& Now() const { return *m_all[m_number]; }

    void Show(int number)
    {
        m_number = number;
        auto const& info = Now();
        auto const found = PolicyFile::Read(info, m_scope);
        auto const name = QString::fromStdString(info.name);
        setWindowTitle(m_isSheet ? Tr("%1 Properties").arg(name) : name);
        if (m_explained)
            m_explained->setText(name);
        m_name->setText(name + (found.isOther ? QStringLiteral("\n") + StateText(found) : QString()));
        m_help->setPlainText(QString::fromStdString(info.help));
        m_supported->setPlainText(Supported(info));
        m_comment->setPlainText(QString::fromStdString(found.value.comment));
        // Other programs have no place for one.
        m_comment->setEnabled(info.target.empty());
        m_commentLabel->setEnabled(info.target.empty());
        m_states.setExclusive(false);
        for (auto* button : m_states.buttons())
            button->setChecked(false);
        m_states.setExclusive(true);
        if (!found.isOther)
            m_states.button(int(found.value.state))->setChecked(true);
        m_states.button(int(State::Disabled))->setEnabled(info.saysDisabled || info.target.empty());
        while (auto* item = m_options->takeAt(0)) {
            delete item->widget();
            delete item;
        }
        m_text = nullptr;
        m_list = nullptr;
        m_numberBox = nullptr;
        m_choice = nullptr;
        auto const value = QString::fromStdString(found.value.state == State::Enabled ? found.value.option : info.option.fallback);
        auto const add = [&](QWidget* widget) {
            m_options->addWidget(new QLabel(QString::fromStdString(info.option.label)));
            widget->setAccessibleName(QString::fromStdString(info.option.label));
            m_options->addWidget(widget, info.option.kind == Kind::List ? 1 : 0);
        };
        auto const touched = [this] { m_apply->setEnabled(true); };
        switch (info.option.kind) {
        case Kind::None:
            break;
        case Kind::Text:
            add(m_text = new QLineEdit(value));
            connect(m_text, &QLineEdit::textEdited, this, touched);
            break;
        case Kind::Number:
            add(m_numberBox = new QSpinBox);
            m_numberBox->setRange(0, 99999);
            m_numberBox->setValue(value.toInt());
            connect(m_numberBox, &QSpinBox::valueChanged, this, touched);
            break;
        case Kind::List:
            add(m_list = new QPlainTextEdit(QString(value).replace(QLatin1Char('|'), QLatin1Char('\n'))));
            connect(m_list, &QPlainTextEdit::textChanged, this, touched);
            break;
        case Kind::Choice:
            add(m_choice = new QComboBox);
            for (auto const& [text, each] : info.option.choices)
                m_choice->addItem(QString::fromStdString(text), QString::fromStdString(each));
            m_choice->setCurrentIndex(std::max(0, m_choice->findData(value)));
            connect(m_choice, &QComboBox::activated, this, touched);
            break;
        }
        if (info.option.kind != Kind::List)
            m_options->addStretch();
        m_previous->setEnabled(number > 0);
        m_next->setEnabled(number + 1 < m_all.size());
        Update();
        m_apply->setEnabled(false);
    }

    void Update()
    {
        bool const isOn = m_states.checkedId() == int(State::Enabled);
        for (QWidget* widget : { static_cast<QWidget*>(m_text), static_cast<QWidget*>(m_list), static_cast<QWidget*>(m_numberBox), static_cast<QWidget*>(m_choice) }) {
            if (widget)
                widget->setEnabled(isOn);
        }
        m_apply->setEnabled(true);
    }

    bool Save()
    {
        if (!m_apply->isEnabled() || m_states.checkedId() < 0)
            return true;
        auto const& info = Now();
        auto const option = m_text ? m_text->text() : m_list ? m_list->toPlainText().trimmed().replace(QLatin1Char('\n'), QLatin1Char('|')) : m_numberBox ? QString::number(m_numberBox->value()) : m_choice ? m_choice->currentData().toString() : QString();
        Policy::Value const value { State(m_states.checkedId()), option.toStdString(), m_comment->toPlainText().simplified().toStdString() };
        // Whoever changed it in the meantime
        auto const found = PolicyFile::Read(info, m_scope);
        if (found.isOther || !(found.value == value)) {
            if (value.state == State::Enabled && (m_text || m_list) && option.trimmed().isEmpty()) {
                QMessageBox::warning(this, windowTitle(), Tr("Type something under Options, or choose \"Not Configured\"."));
                return false;
            }
            if (!Write(this, info, m_scope, value))
                return false;
            m_changed();
        }
        m_apply->setEnabled(false);
        return true;
    }

    void Move(int by)
    {
        if (Save())
            Show(m_number + by);
    }

    QList<Info const*> const m_all;
    Scope const m_scope;
    std::function<void()> m_changed;
    bool const m_isSheet;
    int m_number { 0 };
    QLabel* m_icon;
    QLabel* m_explained { nullptr };
    QLabel* m_optionsLabel { nullptr };
    QLabel* m_helpLabel { nullptr };
    QLabel* m_supportedLabel { nullptr };
    QFrame* m_frame;
    QList<QPushButton*> m_buttons;
    QLabel* m_name;
    QLabel* m_commentLabel;
    QPushButton* m_previous;
    QPushButton* m_next;
    QPushButton* m_apply;
    QButtonGroup m_states;
    QPlainTextEdit* m_comment;
    QPlainTextEdit* m_supported;
    QPlainTextEdit* m_help;
    QVBoxLayout* m_options;
    QLineEdit* m_text { nullptr };
    QPlainTextEdit* m_list { nullptr };
    QSpinBox* m_numberBox { nullptr };
    QComboBox* m_choice { nullptr };
};

class PolicyPage final : public ConsolePage {
public:
    // The folders in this one, then its policies; or all of them for "All Settings"
    PolicyPage(Scope scope, QList<ConsoleNode> const& folders, QList<Info const*> policies)
        : ConsolePage(true)
        , m_scope(scope)
        , m_policies(std::move(policies))
    {
        m_list = new QTreeWidget;
        m_list->setHeaderLabels(XdgPaths::IsSince("Vista") ? QStringList { Tr("Setting"), Tr("State"), Tr("Comment") } : XdgPaths::IsSince("XP") ? QStringList { Tr("Setting"), Tr("State") } : QStringList { Tr("Policy"), Tr("Setting") });
        m_list->setRootIsDecorated(false);
        m_list->setUniformRowHeights(true);
        m_list->setAccessibleName(Tr("Settings"));
        m_list->setColumnWidth(0, 350);
        m_list->setColumnWidth(1, 100);
        if (m_list->columnCount() > 2)
            m_list->setColumnWidth(2, 200);
        m_list->header()->setStretchLastSection(false);
        for (int column = 1; column < m_list->columnCount(); ++column)
            m_list->headerItem()->setTextAlignment(column, Qt::AlignCenter);
        for (auto const& folder : folders) {
            auto* item = new QTreeWidgetItem(m_list, { folder.name });
            item->setIcon(0, folder.icon);
            item->setData(0, Qt::UserRole, folder.id);
        }
        auto const icon = PolicyIcon(false);
        for (int i = 0; i < m_policies.size(); ++i) {
            auto* item = new QTreeWidgetItem(m_list, { QString::fromStdString(m_policies[i]->name) });
            item->setIcon(0, icon);
            item->setData(0, Qt::UserRole + 1, i);
            for (int column = 1; column < m_list->columnCount(); ++column)
                item->setTextAlignment(column, Qt::AlignCenter);
        }
        SetRowHeights(*m_list);
        SetContent(m_list);
        m_edit = Add(Tr("&Edit"), "document-properties", [this] { Edit(m_list->selectedItems().value(0)); }, OfItem);
        connect(m_list, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem const* item) { Edit(item); });
        connect(m_list, &QTreeWidget::itemSelectionChanged, this, [this] { Describe(); });
        GiveMenu(*m_list, [this](QPoint at) { return m_list->itemAt(at) != nullptr; });
        m_soon.setSingleShot(true);
        m_soon.setInterval(100);
        connect(&m_soon, &QTimer::timeout, this, [this] { Refresh(); });
        connect(&m_watcher, &QFileSystemWatcher::fileChanged, &m_soon, qOverload<>(&QTimer::start));
        connect(&m_watcher, &QFileSystemWatcher::directoryChanged, &m_soon, qOverload<>(&QTimer::start));
        Describe();
    }

    void Refresh() override
    {
        QStringList wanted;
        for (int row = 0; row < m_list->topLevelItemCount(); ++row) {
            auto* item = m_list->topLevelItem(row);
            auto const number = item->data(0, Qt::UserRole + 1);
            if (!number.isValid())
                continue;
            auto const& info = *m_policies[number.toInt()];
            auto const found = PolicyFile::Read(info, m_scope);
            item->setText(1, StateText(found));
            if (m_list->columnCount() > 2)
                item->setText(2, found.value.comment.empty() ? Tr("No") : Tr("Yes"));
            for (auto const& file : PolicyFile::Files(info, m_scope)) {
                if (QFileInfo::exists(file))
                    wanted << file;
                auto directory = QFileInfo(file).path();
                while (!QFileInfo::exists(directory))
                    directory = QFileInfo(directory).path();
                wanted << directory;
            }
        }
        // Another program, or somebody with an editor, may change them.
        wanted.removeDuplicates();
        for (auto const& path : std::as_const(wanted)) {
            if (!m_watcher.files().contains(path) && !m_watcher.directories().contains(path))
                m_watcher.addPath(path);
        }
        if (!m_policies.isEmpty())
            Q_EMIT Says(Tr("%1 setting(s)").arg(m_policies.size()));
    }

    QString ItemName() const override { return m_list->selectedItems().isEmpty() ? QString() : m_list->selectedItems().first()->text(0); }

protected:
    void Clicked(QString const&) override { Edit(m_list->selectedItems().value(0)); }

private:
    void Edit(QTreeWidgetItem const* item)
    {
        if (!item)
            return;
        if (auto const folder = item->data(0, Qt::UserRole).toString(); !folder.isEmpty()) {
            Q_EMIT Wants(folder);
            return;
        }
        (new PolicyWindow(window(), m_policies, item->data(0, Qt::UserRole + 1).toInt(), m_scope, [page = QPointer(this)] {
            if (page)
                page->Refresh();
        }))->show();
    }

    void Describe()
    {
        auto const* item = m_list->selectedItems().value(0);
        auto const number = item ? item->data(0, Qt::UserRole + 1) : QVariant();
        m_edit->setEnabled(number.isValid());
        Q_EMIT Changed();
        if (!number.isValid()) {
            SetAbout(item ? QStringLiteral("<b>%1</b>").arg(item->text(0).toHtmlEscaped()) : Tr("Select an item to view its description."));
            return;
        }
        auto const& info = *m_policies[number.toInt()];
        SetAbout(QStringLiteral("<b>%1</b><br><br>%2<br><br>%3<br>%4<br><br>%5<br><br>%6").arg(QString::fromStdString(info.name).toHtmlEscaped(), Tr("Edit <a href=\"#\">policy setting</a>"), Tr("Requirements:"), Supported(info).toHtmlEscaped(), Tr("Description:"), QString::fromStdString(info.help).toHtmlEscaped().replace(QLatin1Char('\n'), QLatin1String("<br>"))));
    }

    Scope const m_scope;
    QList<Info const*> const m_policies;
    QTreeWidget* m_list;
    QAction* m_edit;
    QFileSystemWatcher m_watcher;
    QTimer m_soon;
};

ConsoleNode FolderNode(Scope scope, QString const& path, QString const& name)
{
    auto const icon = ConsoleWindow::Small("Console/policies", 0, "folder");
    auto const prefix = path.isEmpty() ? QString() : path + QLatin1Char('/');
    QStringList names;
    QList<Info const*> own;
    for (auto const& info : Policy::All()) {
        if (!IsThere(info, scope))
            continue;
        auto const folder = QString::fromStdString(info.folder);
        if (folder == path)
            own << &info;
        else if (folder.startsWith(prefix))
            names << folder.mid(prefix.size()).section(QLatin1Char('/'), 0, 0);
    }
    names.removeDuplicates();
    names.sort(Qt::CaseInsensitive);
    std::sort(own.begin(), own.end(), [](auto const* a, auto const* b) { return a->name < b->name; });
    ConsoleNode node { (scope == Scope::Computer ? QStringLiteral("computer:") : QStringLiteral("user:")) + path, name, icon };
    for (auto const& each : std::as_const(names))
        node.children << FolderNode(scope, prefix + each, each);
    if (path.isEmpty() && XdgPaths::IsSince("7")) { // came with it
        QList<Info const*> all;
        for (auto const& info : Policy::All()) {
            if (IsThere(info, scope))
                all << &info;
        }
        std::sort(all.begin(), all.end(), [](auto const* a, auto const* b) { return a->name < b->name; });
        node.children << ConsoleNode { node.id + QStringLiteral("*"), Tr("All Settings"), PolicyIcon(true), [scope, all] { return new PolicyPage(scope, {}, all); } };
    }
    node.make = [scope, folders = node.children, own] { return new PolicyPage(scope, folders, own); };
    return node;
}

}

ConsoleNode PolicyNode()
{
    auto const icon = ConsoleWindow::Small("Console/policies", 2, "text-x-generic");
    auto const computer = ConsoleWindow::Small("Console/policies", 4, "computer");
    auto const user = ConsoleWindow::Small("Console/policies", 5, "system-users");
    // Without a domain there is nothing in these, as in the original.
    auto const others = [](char const* scope) {
        auto const folder = ConsoleWindow::Small("Console/policies", 0, "folder");
        return QList<ConsoleNode> { { QLatin1String(scope) + QStringLiteral("-software"), Tr("Software Settings"), folder }, { QLatin1String(scope) + QStringLiteral("-windows"), Tr("Windows Settings"), folder } };
    };
    return { QStringLiteral("policy"), Tr("Local Computer Policy"), icon, {},
        { { QStringLiteral("computer"), Tr("Computer Configuration"), computer, {}, others("computer") + QList<ConsoleNode> { FolderNode(Scope::Computer, {}, Tr("Administrative Templates")) }, true, Tr("Administrators can use the Computer Configuration node in Group Policy to set policies that are applied to computers, regardless of who logs on to the computers.") },
            { QStringLiteral("user"), Tr("User Configuration"), user, {}, others("user") + QList<ConsoleNode> { FolderNode(Scope::User, {}, Tr("Administrative Templates")) }, true, Tr("Administrators use the User Configuration node in Group Policy to set policies that are applied to users, regardless of which computer they log on to.") } },
        true, {}, ShowProperties };
}

}
