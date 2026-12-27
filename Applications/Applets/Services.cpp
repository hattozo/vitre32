// SPDX-License-Identifier: BSD-2-Clause
// "Services" (services.msc): what runs in the background, and what starts with the
// computer. It needs systemd; Task Manager has a shorter list of the same.
#include "Widgets.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/HelpMenu.h>
#include <LibVitreShell/RootDialog.h>

#include <QActionGroup>
#include <QCoreApplication>
#include <QHash>
#include <QHeaderView>
#include <QLabel>
#include <QMainWindow>
#include <QMenuBar>
#include <QMessageBox>
#include <QPointer>
#include <QProcess>
#include <QSplitter>
#include <QStandardPaths>
#include <QStatusBar>
#include <QToolBar>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace Vitre {

namespace {

QString Tr(char const* text) { return QCoreApplication::translate("Vitre::Services", text); }

class ServicesWindow final : public QMainWindow {
public:
    ServicesWindow()
    {
        setAttribute(Qt::WA_DeleteOnClose);
        setWindowTitle(Tr("Services"));
        setWindowIcon(QIcon::fromTheme(QStringLiteral("services-manager"), QIcon::fromTheme(QStringLiteral("preferences-system"))));
        auto* middle = new QSplitter;
        m_about = new QLabel(Tr("Select an item to view its description."));
        m_about->setAlignment(Qt::AlignLeft | Qt::AlignTop);
        m_about->setWordWrap(true);
        m_about->setMargin(8);
        m_about->setTextFormat(Qt::RichText);
        m_about->setBackgroundRole(QPalette::Base);
        m_about->setAutoFillBackground(true);
        m_about->setMinimumWidth(120);
        connect(m_about, &QLabel::linkActivated, this, [this](QString const& act) { Do(act); });
        m_list = new QTreeWidget;
        m_list->setHeaderLabels({ Tr("Name"), Tr("Description"), Tr("Status"), Tr("Startup Type"), Tr("Log On As") });
        m_list->setRootIsDecorated(false);
        m_list->setUniformRowHeights(true);
        m_list->setAllColumnsShowFocus(true);
        m_list->setSortingEnabled(true);
        m_list->sortByColumn(0, Qt::AscendingOrder);
        m_list->setAccessibleName(Tr("Services"));
        m_list->setContextMenuPolicy(Qt::CustomContextMenu);
        for (int column = 0; int const width : { 170, 210, 70, 80, 90 })
            m_list->setColumnWidth(column++, width);
        middle->addWidget(m_about);
        middle->addWidget(m_list);
        middle->setStretchFactor(1, 1);
        middle->setChildrenCollapsible(false);
        middle->setSizes({ 170, 540 });
        setCentralWidget(middle);

        auto const make = [this](QString const& text, char const* act, char const* icon) {
            auto* action = new QAction(QIcon::fromTheme(QLatin1String(icon)), text, this);
            connect(action, &QAction::triggered, this, [this, act] { Do(QLatin1String(act)); });
            m_acts.insert(QLatin1String(act), action);
            return action;
        };
        auto* start = make(Tr("&Start"), "start", "media-playback-start");
        auto* stop = make(Tr("St&op"), "stop", "media-playback-stop");
        auto* again = make(Tr("R&estart"), "restart", "view-refresh");
        auto* automatic = make(Tr("Start &automatically"), "enable", "");
        auto* manual = make(Tr("Start &manually"), "disable", "");
        auto* file = menuBar()->addMenu(Tr("&File"));
        file->addAction(Tr("E&xit"), this, &QWidget::close);
        auto* action = menuBar()->addMenu(Tr("&Action"));
        action->addActions({ start, stop, again });
        action->addSeparator();
        action->addActions({ automatic, manual });
        action->addSeparator();
        auto* refresh = action->addAction(QIcon::fromTheme(QStringLiteral("view-refresh")), Tr("Re&fresh"), QKeySequence(Qt::Key_F5), this, [this] { Load(); });
        auto* view = menuBar()->addMenu(Tr("&View"));
        for (auto const& [text, is] : { std::pair { Tr("&Extended"), true }, { Tr("&Standard"), false } }) {
            auto* choice = view->addAction(text, this, [this, is] { m_about->setVisible(is); });
            choice->setCheckable(true);
            choice->setChecked(is);
            m_views.addAction(choice);
        }
        AddHelpMenu(*this, Tr("Services"));
        auto* tools = addToolBar(Tr("Tools"));
        tools->setMovable(false);
        tools->setIconSize({ 16, 16 });
        tools->addAction(refresh);
        tools->addSeparator();
        tools->addActions({ start, stop, again });
        setContextMenuPolicy(Qt::NoContextMenu);
        connect(m_list, &QTreeWidget::itemSelectionChanged, this, &ServicesWindow::ShowService);
        connect(m_list, &QWidget::customContextMenuRequested, this, [this, action](QPoint at) {
            if (m_list->itemAt(at))
                action->popup(m_list->viewport()->mapToGlobal(at));
        });
        statusBar();
        resize(720, 480);
        Load();
        ShowService();
    }

private:
    QString Service() const { return m_list->selectedItems().isEmpty() ? QString() : m_list->selectedItems().first()->data(0, Qt::UserRole).toString(); }

    static bool IsPossible() { return !QStandardPaths::findExecutable(QStringLiteral("systemctl")).isEmpty(); }

    void Load()
    {
        if (!IsPossible()) {
            statusBar()->showMessage(Tr("This needs systemd, which this computer doesn't use."));
            return;
        }
        auto* process = new QProcess(this);
        process->setStandardErrorFile(QProcess::nullDevice());
        connect(process, &QProcess::finished, this, [this, process] {
            process->deleteLater();
            Fill(process->readAllStandardOutput());
        });
        // All that are installed, also those that never ran
        process->start(QStringLiteral("sh"), { QStringLiteral("-c"), QStringLiteral("systemctl list-unit-files --type=service --no-legend --no-pager --plain | sed 's/ .*//' | grep -v '@\\.service$' | xargs -r systemctl show --no-pager --property=Id,Description,ActiveState,SubState,UnitFileState,User,LoadState --") });
    }

    void Fill(QByteArray const& text)
    {
        auto const chosen = Service();
        m_list->setSortingEnabled(false);
        m_list->clear();
        auto const icon = windowIcon();
        for (auto const& block : text.split('\n').join("\n").replace("\n\n", QByteArray(1, '\0')).split('\0')) {
            QHash<QByteArray, QString> values;
            for (auto const& line : block.split('\n')) {
                if (auto const equals = line.indexOf('='); equals > 0)
                    values.insert(line.left(equals), QString::fromUtf8(line.mid(equals + 1)));
            }
            auto const id = values.value("Id");
            if (id.isEmpty() || values.value("LoadState") == QLatin1String("not-found"))
                continue;
            bool const isRunning = values.value("ActiveState") == QLatin1String("active");
            bool const hasFailed = values.value("ActiveState") == QLatin1String("failed");
            auto const file = values.value("UnitFileState");
            auto const startup = file.startsWith(QLatin1String("enabled")) || file == QLatin1String("static") || file == QLatin1String("generated") || file == QLatin1String("alias") || file == QLatin1String("indirect") ? (file.startsWith(QLatin1String("enabled")) ? Tr("Automatic") : Tr("Manual"))
                : file == QLatin1String("masked")                                                                                                                                                                                                                                                                    ? Tr("Disabled")
                                                                                                                                                                                                                                                                                                                      : Tr("Manual");
            auto const user = values.value("User");
            auto* item = new QTreeWidgetItem(m_list, { id.section(QLatin1String(".service"), 0, 0), values.value("Description"), hasFailed ? Tr("Failed") : isRunning ? Tr("Started") : QString(), startup, user.isEmpty() || user == QLatin1String("root") ? Tr("Local System") : user });
            item->setIcon(0, icon);
            item->setData(0, Qt::UserRole, id);
            item->setData(1, Qt::UserRole, isRunning);
            item->setData(2, Qt::UserRole, file);
            if (id == chosen)
                item->setSelected(true);
        }
        m_list->setSortingEnabled(true);
        statusBar()->showMessage(Tr("%1 services").arg(m_list->topLevelItemCount()));
        ShowService();
    }

    void ShowService()
    {
        auto const* item = m_list->selectedItems().isEmpty() ? nullptr : m_list->selectedItems().first();
        bool const isRunning = item && item->data(1, Qt::UserRole).toBool();
        auto const file = item ? item->data(2, Qt::UserRole).toString() : QString();
        m_acts[QStringLiteral("start")]->setEnabled(item && !isRunning && file != QLatin1String("masked"));
        m_acts[QStringLiteral("stop")]->setEnabled(isRunning);
        m_acts[QStringLiteral("restart")]->setEnabled(isRunning);
        m_acts[QStringLiteral("enable")]->setEnabled(file == QLatin1String("disabled"));
        m_acts[QStringLiteral("disable")]->setEnabled(file == QLatin1String("enabled"));
        if (!item) {
            m_about->setText(Tr("Select an item to view its description."));
            return;
        }
        auto const link = [](char const* act, QString const& text, QString const& rest) { return QStringLiteral("<a href=\"%1\">%2</a> %3<br>").arg(QLatin1String(act), text, rest); };
        auto text = QStringLiteral("<b>%1</b><br><br>").arg(item->text(0).toHtmlEscaped());
        if (isRunning)
            text += link("stop", Tr("Stop"), Tr("the service")) + link("restart", Tr("Restart"), Tr("the service"));
        else if (file != QLatin1String("masked"))
            text += link("start", Tr("Start"), Tr("the service"));
        m_about->setText(text + QStringLiteral("<br>") + Tr("Description:") + QStringLiteral("<br>") + item->text(1).toHtmlEscaped());
    }

    void Do(QString const& act)
    {
        auto const service = Service();
        if (service.isEmpty() || !m_acts.contains(act) || !m_acts[act]->isEnabled())
            return;
        // These carry the desktop itself.
        static QStringList const s_needed { QStringLiteral("dbus.service"), QStringLiteral("dbus-broker.service"), QStringLiteral("systemd-logind.service"), QStringLiteral("greetd.service"), QStringLiteral("display-manager.service"), QStringLiteral("systemd-udevd.service"), QStringLiteral("systemd-journald.service"), QStringLiteral("polkit.service") };
        if (act != QLatin1String("start") && act != QLatin1String("enable") && s_needed.contains(service)
            && QMessageBox::warning(this, Tr("Services"), Tr("The desktop needs \"%1\". Without it, your session may end, and what is not saved is lost. Do you want to go on?").arg(service), QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
            return;
        auto const purpose = act == QLatin1String("start") ? Tr("start the service \"%1\"") : act == QLatin1String("stop") ? Tr("stop the service \"%1\"") : act == QLatin1String("restart") ? Tr("restart the service \"%1\"") : Tr("change how the service \"%1\" starts");
        auto const program = QStandardPaths::findExecutable(QStringLiteral("systemctl"));
        RootDialog::Run(this, Tr("Services"), purpose.arg(service), { program, act, QStringLiteral("--"), service });
        Load();
    }

    QTreeWidget* m_list;
    QLabel* m_about;
    QActionGroup m_views { this };
    QHash<QString, QAction*> m_acts;
};

}

void ShowServices() { (new ServicesWindow)->show(); }

}
