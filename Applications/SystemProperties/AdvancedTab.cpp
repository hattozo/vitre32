// SPDX-License-Identifier: BSD-2-Clause
#include "AdvancedTab.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/Launcher.h>
#include <LibVitreWayland/ShellClient.h>

#include <QBoxLayout>
#include <QCheckBox>
#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QProcessEnvironment>
#include <QPushButton>
#include <QRegularExpression>
#include <QRegularExpressionValidator>
#include <QTreeWidget>
#include <QUrl>

namespace Vitre {

AdvancedTab::AdvancedTab()
{
    // The measures are those of Windows 2000.
    int y = 15;
    auto const add = [&](QString const& title, char const* icon, QString const& text, QString const& button, auto&& callback) {
        auto* group = new QGroupBox(title, this);
        group->setGeometry(14, y, 362, 101);
        auto* picture = new QLabel(group);
        picture->setPixmap(QIcon::fromTheme(QLatin1String(icon)).pixmap(32, 32));
        picture->setGeometry(9, 18, 32, 32);
        auto* label = new QLabel(text, group);
        label->setWordWrap(true);
        label->setAlignment(Qt::AlignLeft | Qt::AlignTop);
        label->setGeometry(57, 17, 295, 44);
        auto* push = new QPushButton(button, group);
        push->setGeometry(204, 66, 148, 23);
        connect(push, &QPushButton::clicked, this, callback);
        y += 109;
    };
    add(tr("Performance"), "utilities-system-monitor", tr("Performance options control the visual effects, which affect the speed of your computer."), tr("&Performance Options..."), [] {
        auto const own = QCoreApplication::applicationDirPath();
        Launcher::Run(XdgPaths::IsSince("Vista") ? QStringList { own + QStringLiteral("/Applets"), QStringLiteral("performance") } : QStringList { own + QStringLiteral("/DisplaySettings"), QStringLiteral("-t"), QStringLiteral("effects") });
    });
    add(tr("Environment Variables"), "preferences-system", tr("Environment variables tell your computer where to find certain types of information."), tr("&Environment Variables..."), [this] { EditVariables(); });
    add(tr("Startup and Recovery"), "my-computer", tr("Startup options tell your computer how to start your desktop. The session log says what went wrong."), tr("&Startup and Recovery..."), [this] { EditStartup(); });
}

void AdvancedTab::Load(ConfigFile const& settings)
{
    m_variables.clear();
    m_removed.clear();
    for (auto const& name : settings.Keys("Environment"))
        m_variables[QString::fromStdString(name)] = QString::fromStdString(settings.Get("Environment", name).value_or(""));
    m_runSetup = !settings.GetBool("Setup", "Done").value_or(false);
}

void AdvancedTab::Save(ConfigFile& settings)
{
    for (auto const& name : m_removed)
        settings.Remove("Environment", name.toStdString());
    for (auto it = m_variables.begin(); it != m_variables.end(); ++it)
        settings.Set("Environment", it.key().toStdString(), it.value().toStdString());
    settings.Set("Setup", "Done", m_runSetup ? "false" : "true");
}

// Asks for one variable. False if the user cancelled.
static bool AskForVariable(QWidget* parent, QString& name, QString& value)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(name.isEmpty() ? AdvancedTab::tr("New User Variable") : AdvancedTab::tr("Edit User Variable"));
    MarkAsDialog(dialog);
    auto* form = new QFormLayout(&dialog);
    auto* nameEdit = new QLineEdit(name);
    nameEdit->setValidator(new QRegularExpressionValidator(QRegularExpression(QStringLiteral("[A-Za-z_][A-Za-z0-9_]*")), nameEdit));
    auto* valueEdit = new QLineEdit(value);
    valueEdit->setMinimumWidth(240);
    form->addRow(AdvancedTab::tr("Variable &Name:"), nameEdit);
    form->addRow(AdvancedTab::tr("Variable &Value:"), valueEdit);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(buttons);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted || !nameEdit->hasAcceptableInput())
        return false;
    name = nameEdit->text();
    value = valueEdit->text();
    return true;
}

void AdvancedTab::EditVariables()
{
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Environment Variables"));
    dialog.setFixedSize(366, 420);
    MarkAsDialog(dialog);
    auto* layout = new QVBoxLayout(&dialog);
    auto const list = [&](QString const& title) {
        auto* group = new QGroupBox(title);
        auto* column = new QVBoxLayout(group);
        auto* tree = new QTreeWidget;
        tree->setHeaderLabels({ tr("Variable"), tr("Value") });
        tree->setRootIsDecorated(false);
        tree->setColumnWidth(0, 100);
        column->addWidget(tree);
        layout->addWidget(group);
        return std::pair(tree, column);
    };
    auto const [mine, column] = list(tr("&User variables, set when you log on"));
    auto const [all, unused] = list(tr("Variables of this session"));
    auto const environment = QProcessEnvironment::systemEnvironment();
    auto names = environment.keys();
    names.sort();
    for (auto const& name : names)
        new QTreeWidgetItem(all, { name, environment.value(name) });

    auto variables = m_variables;
    auto const fill = [&, mine = mine] {
        mine->clear();
        for (auto it = variables.begin(); it != variables.end(); ++it)
            new QTreeWidgetItem(mine, { it.key(), it.value() });
    };
    fill();
    auto* row = new QHBoxLayout;
    row->addStretch(1);
    auto const button = [&](QString const& text, auto callback) {
        auto* push = new QPushButton(text);
        push->setFixedSize(75, 23);
        push->setAutoDefault(false);
        row->addWidget(push);
        connect(push, &QPushButton::clicked, &dialog, callback);
    };
    auto const edit = [&](QString name, QString value) {
        auto const before = name;
        if (!AskForVariable(&dialog, name, value))
            return;
        variables.remove(before);
        variables[name] = value;
        fill();
    };
    button(tr("&New..."), [&] { edit({}, {}); });
    button(tr("&Edit..."), [&, mine = mine] {
        if (auto const* item = mine->currentItem())
            edit(item->text(0), item->text(1));
    });
    button(tr("&Delete"), [&, mine = mine] {
        if (auto const* item = mine->currentItem()) {
            variables.remove(item->text(0));
            fill();
        }
    });
    column->addLayout(row);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted || variables == m_variables)
        return;
    for (auto it = m_variables.begin(); it != m_variables.end(); ++it) {
        if (!variables.contains(it.key()))
            m_removed << it.key();
    }
    for (auto it = variables.begin(); it != variables.end(); ++it)
        m_removed.removeAll(it.key());
    m_variables = variables;
    Q_EMIT Modified();
}

void AdvancedTab::EditStartup()
{
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Startup and Recovery"));
    MarkAsDialog(dialog);
    auto* layout = new QVBoxLayout(&dialog);
    auto* startup = new QGroupBox(tr("System startup"));
    auto* setup = new QCheckBox(tr("&Run the setup wizard at the next logon"));
    setup->setChecked(m_runSetup);
    (new QVBoxLayout(startup))->addWidget(setup);
    layout->addWidget(startup);
    auto* recovery = new QGroupBox(tr("Session log"));
    auto* row = new QHBoxLayout(recovery);
    auto const log = QString::fromStdString((XdgPaths::StateHome() / "Vitre32/Session.log").string());
    row->addWidget(new QLabel(log), 1);
    auto* open = new QPushButton(tr("&Open"));
    row->addWidget(open);
    connect(open, &QPushButton::clicked, &dialog, [log] {
        Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/FileManager"), QStringLiteral("--open"), log });
    });
    layout->addWidget(recovery);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted || setup->isChecked() == m_runSetup)
        return;
    m_runSetup = setup->isChecked();
    Q_EMIT Modified();
}

}
