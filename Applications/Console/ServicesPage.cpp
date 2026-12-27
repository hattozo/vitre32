// SPDX-License-Identifier: BSD-2-Clause
// "Services" (services.msc): what runs in the background, and what starts with the
// computer. It needs systemd; Task Manager has a shorter list of the same.
#include "Console.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/RootDialog.h>

#include <QAction>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QHash>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QSet>
#include <QStandardPaths>
#include <QTabWidget>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace Vitre {

namespace {

QString Tr(char const* text) { return QCoreApplication::translate("Vitre::Services", text); }

class ServicesPage final : public ConsolePage {
public:
    ServicesPage()
        : ConsolePage(true)
        , m_icon(ConsoleWindow::Small("Console/service", 0, "services-manager"))
    {
        m_list = new QTreeWidget;
        m_list->setHeaderLabels({ Tr("Name"), Tr("Description"), Tr("Status"), Tr("Startup Type"), Tr("Log On As") });
        m_list->setRootIsDecorated(false);
        m_list->setUniformRowHeights(true);
        m_list->setSortingEnabled(true);
        m_list->sortByColumn(0, Qt::AscendingOrder);
        m_list->setAccessibleName(Tr("Services"));
        m_list->setContextMenuPolicy(Qt::CustomContextMenu);
        for (int column = 0; int const width : { 130, 85, 63, 92, 86 })
            m_list->setColumnWidth(column++, width);
        m_list->header()->setStretchLastSection(false);
        SetRowHeights(*m_list);
        SetContent(m_list);
        // The pictures are those of the original, in its order on the bar.
        auto const make = [this](QString const& text, char const* act, int picture, char const* icon) {
            auto* action = Add(text, "", [this, act] { Do(QLatin1String(act)); }, OfItem);
            action->setIcon(ConsoleWindow::Small("Console/services", picture, icon));
            action->setProperty(OnBar, true);
            m_acts.insert(QLatin1String(act), action);
        };
        make(Tr("&Start"), "start", 0, "media-playback-start");
        make(Tr("Resu&me"), "thaw", 0, "media-playback-start");
        make(Tr("St&op"), "stop", 1, "media-playback-stop");
        make(Tr("Pa&use"), "freeze", 2, "media-playback-pause");
        make(Tr("R&estart"), "restart", 3, "view-refresh");
        AddSeparator(OfItem);
        m_properties = Add(Tr("P&roperties"), "document-properties", [this] { ShowProperties(); }, OfItem);
        GiveMenu(*m_list, [this](QPoint at) { return m_list->itemAt(at) != nullptr; });
        connect(m_list, &QTreeWidget::itemActivated, this, [this] { ShowProperties(); });
        connect(m_list, &QTreeWidget::itemSelectionChanged, this, &ServicesPage::ShowService);
        ShowService();
    }
    bool HasRefresh() const override { return true; }
    void Refresh() override { Load(); }
    QString ItemName() const override { return m_list->selectedItems().isEmpty() ? QString() : m_list->selectedItems().first()->text(0); }

protected:
    void Clicked(QString const& act) override { Do(act); }

private:
    QString Service() const { return m_list->selectedItems().isEmpty() ? QString() : m_list->selectedItems().first()->data(0, Qt::UserRole).toString(); }

    static bool IsPossible() { return !QStandardPaths::findExecutable(QStringLiteral("systemctl")).isEmpty(); }

    void Load()
    {
        if (!IsPossible()) {
            Q_EMIT Says(Tr("This needs systemd, which this computer doesn't use."));
            return;
        }
        auto* process = new QProcess(this);
        process->setStandardErrorFile(QProcess::nullDevice());
        connect(process, &QProcess::finished, this, [this, process] {
            process->deleteLater();
            Fill(process->readAllStandardOutput());
        });
        // All that are installed, also those that never ran, and what runs of templates. One
        // that has several names, such as display-manager, is there only once.
        process->start(QStringLiteral("sh"), { QStringLiteral("-c"), QStringLiteral("{ systemctl list-unit-files --type=service --no-legend --no-pager --plain | awk '$2 != \"alias\" { print $1 }' | grep -v '@\\.service$'; systemctl list-units --type=service --no-legend --no-pager --plain | awk '{ print $1 }'; } | sort -u | xargs -r systemctl show --no-pager --property=Id,Description,ActiveState,SubState,UnitFileState,User,LoadState,FreezerState --") });
    }

    void Fill(QByteArray const& text)
    {
        auto const chosen = Service();
        m_list->setSortingEnabled(false);
        m_list->clear();
        auto const icon = m_icon;
        QSet<QString> seen;
        for (auto const& block : text.split('\n').join("\n").replace("\n\n", QByteArray(1, '\0')).split('\0')) {
            QHash<QByteArray, QString> values;
            for (auto const& line : block.split('\n')) {
                if (auto const equals = line.indexOf('='); equals > 0)
                    values.insert(line.left(equals), QString::fromUtf8(line.mid(equals + 1)));
            }
            auto const id = values.value("Id");
            if (id.isEmpty() || values.value("LoadState") == QLatin1String("not-found") || seen.contains(id))
                continue;
            seen.insert(id);
            auto const active = values.value("ActiveState");
            bool const isRunning = active == QLatin1String("active") || active == QLatin1String("reloading");
            bool const isPaused = values.value("FreezerState") == QLatin1String("frozen");
            auto const status = isPaused ? Tr("Paused") : isRunning ? Tr("Started") : active == QLatin1String("activating") ? Tr("Starting") : active == QLatin1String("deactivating") ? Tr("Stopping") : active == QLatin1String("failed") ? Tr("Failed") : QString();
            // "disabled" there only means that nothing starts it by itself.
            auto const file = values.value("UnitFileState");
            auto const startup = file.startsWith(QLatin1String("enabled")) ? Tr("Automatic") : file.startsWith(QLatin1String("masked")) ? Tr("Disabled") : Tr("Manual");
            auto const user = values.value("User");
            auto* item = new QTreeWidgetItem(m_list, { id.section(QLatin1String(".service"), 0, 0), values.value("Description"), status, startup, user.isEmpty() || user == QLatin1String("root") ? Tr("Local System") : user });
            item->setIcon(0, icon);
            item->setData(0, Qt::UserRole, id);
            item->setData(1, Qt::UserRole, isRunning);
            item->setData(2, Qt::UserRole, file);
            item->setData(3, Qt::UserRole, isPaused);
            if (id == chosen)
                item->setSelected(true);
        }
        m_list->setSortingEnabled(true);
        ShowService();
    }

    void ShowService()
    {
        auto const* item = m_list->selectedItems().isEmpty() ? nullptr : m_list->selectedItems().first();
        bool const isRunning = item && item->data(1, Qt::UserRole).toBool();
        auto const file = item ? item->data(2, Qt::UserRole).toString() : QString();
        m_properties->setEnabled(item);
        m_acts[QStringLiteral("start")]->setEnabled(item && !isRunning && file != QLatin1String("masked"));
        bool const isPaused = item && item->data(3, Qt::UserRole).toBool();
        m_acts[QStringLiteral("stop")]->setEnabled(isRunning);
        m_acts[QStringLiteral("restart")]->setEnabled(isRunning && !isPaused);
        m_acts[QStringLiteral("freeze")]->setEnabled(isRunning && !isPaused);
        m_acts[QStringLiteral("thaw")]->setEnabled(isPaused);
        Q_EMIT Changed();
        if (!item) {
            SetAbout(Tr("Select an item to view its description."));
            return;
        }
        auto const link = [](char const* act, QString const& text, QString const& rest) { return QStringLiteral("<a href=\"%1\">%2</a> %3<br>").arg(QLatin1String(act), text, rest); };
        auto text = QStringLiteral("<b>%1</b><br><br>").arg(item->text(0).toHtmlEscaped());
        if (isRunning)
            text += link("stop", Tr("Stop"), Tr("the service")) + (isPaused ? link("thaw", Tr("Resume"), Tr("the service")) : link("restart", Tr("Restart"), Tr("the service")));
        else if (file != QLatin1String("masked"))
            text += link("start", Tr("Start"), Tr("the service"));
        SetAbout(text + QStringLiteral("<br>") + Tr("Description:") + QStringLiteral("<br>") + item->text(1).toHtmlEscaped());
    }

    void Do(QString const& act)
    {
        auto const service = Service();
        bool const isStartup = act == QLatin1String("enable") || act == QLatin1String("disable") || act == QLatin1String("mask");
        if (service.isEmpty() || (!isStartup && (!m_acts.contains(act) || !m_acts[act]->isEnabled())))
            return;
        // These carry the desktop itself.
        static QStringList const s_needed { QStringLiteral("dbus.service"), QStringLiteral("dbus-broker.service"), QStringLiteral("systemd-logind.service"), QStringLiteral("vitre32-logon.service"), QStringLiteral("display-manager.service"), QStringLiteral("systemd-udevd.service"), QStringLiteral("systemd-journald.service"), QStringLiteral("polkit.service") };
        if (act != QLatin1String("start") && act != QLatin1String("enable") && act != QLatin1String("thaw") && s_needed.contains(service)
            && QMessageBox::warning(this, Tr("Services"), Tr("The desktop needs \"%1\". Without it, your session may end, and what is not saved is lost. Do you want to go on?").arg(service), QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
            return;
        auto const purpose = act == QLatin1String("start") ? Tr("start the service \"%1\"") : act == QLatin1String("stop") ? Tr("stop the service \"%1\"") : act == QLatin1String("restart") ? Tr("restart the service \"%1\"") : act == QLatin1String("freeze") ? Tr("pause the service \"%1\"") : act == QLatin1String("thaw") ? Tr("resume the service \"%1\"") : Tr("change how the service \"%1\" starts");
        auto const program = QStandardPaths::findExecutable(QStringLiteral("systemctl"));
        RootDialog::Run(this, Tr("Services"), purpose.arg(service), !isStartup || act == QLatin1String("mask")
                ? QStringList { program, act, QStringLiteral("--"), service }
                // One that is disabled must be allowed again before.
                : QStringList { QStringLiteral("/bin/sh"), QStringLiteral("-c"), QStringLiteral("\"$1\" unmask -- \"$2\" && \"$1\" \"$3\" -- \"$2\""), QStringLiteral("sh"), program, service, act });
        Load();
    }

    // The pages General and Dependencies, with the measures of dialog 211 of filemgmt.dll
    void ShowProperties()
    {
        auto const* item = m_list->selectedItems().value(0);
        if (!item)
            return;
        auto const service = Service();
        bool const isVista = XdgPaths::IsSince("Vista");
        auto const at = [isVista](int x, int y, int w, int h) { return isVista ? QRect(x * 7 / 4, y * 15 / 8, w * 7 / 4, h * 15 / 8) : QRect(x * 3 / 2, y * 13 / 8, w * 3 / 2, h * 13 / 8); };
        auto* window = new QDialog(this);
        window->setAttribute(Qt::WA_DeleteOnClose);
        window->setWindowTitle(Tr("%1 Properties (Local Computer)").arg(item->text(0)));
        auto* tabs = new QTabWidget(window);
        auto* general = new QWidget;
        general->setFixedSize(at(0, 0, 252, 218).size());
        tabs->addTab(general, Tr("General"));
        auto const put = [&](QWidget* what, QRect const& where) {
            what->setParent(general);
            what->setGeometry(where);
        };
        auto const field = [&](QString const& text, QRect const& where, char const* name) {
            auto* edit = new QPlainTextEdit(text);
            edit->setReadOnly(true);
            edit->setAccessibleName(Tr(name));
            edit->viewport()->setBackgroundRole(QPalette::Window);
            edit->document()->setDocumentMargin(1);
            put(edit, where);
            return edit;
        };
        auto const line = [&](QString const& text, QRect const& where, char const* name) {
            auto* edit = field(text, where, name);
            edit->setLineWrapMode(QPlainTextEdit::NoWrap);
            edit->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
            edit->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
            return edit;
        };
        auto* id = new QLabel(service);
        id->setTextFormat(Qt::PlainText);
        id->setTextInteractionFlags(Qt::TextSelectableByMouse);
        put(new QLabel(Tr("Service name:")), at(7, 9, 58, 9));
        put(id, at(67, 9, 178, 9));
        put(new QLabel(Tr("Display name:")), at(7, 28, 58, 9));
        line(item->text(0), at(67, 25, 178, 13), "Display name");
        put(new QLabel(Tr("Description:")), at(7, 46, 58, 9));
        field(item->text(1), at(67, 43, 178, 22), "Description");
        put(new QLabel(Tr("Path to executable:")), at(7, 71, 90, 9));
        auto* path = line({}, at(7, 81, 238, 13), "Path to executable");
        put(new QLabel(Tr("Startup type:")), at(7, 105, 58, 9));
        auto* startup = new QComboBox;
        startup->addItems({ Tr("Automatic"), Tr("Manual"), Tr("Disabled") });
        auto const file = item->data(2, Qt::UserRole).toString();
        int const before = file.startsWith(QLatin1String("enabled")) ? 0 : file.startsWith(QLatin1String("masked")) ? 2 : 1;
        startup->setCurrentIndex(before);
        // The others say themselves what starts them.
        startup->setEnabled(file == QLatin1String("enabled") || file == QLatin1String("disabled") || file == QLatin1String("masked"));
        put(startup, QRect(at(67, 103, 178, 1).topLeft(), QSize(at(0, 0, 178, 1).width(), isVista ? 23 : 21)));
        auto* rule = new QFrame;
        rule->setFrameStyle(int(QFrame::HLine) | int(QFrame::Sunken));
        put(rule, QRect(at(7, 130, 238, 1).topLeft(), QSize(at(0, 0, 238, 1).width(), 2)));
        put(new QLabel(Tr("Service status:")), at(7, 137, 58, 9));
        put(new QLabel(item->text(2).isEmpty() ? Tr("Stopped") : item->text(2)), at(67, 137, 178, 9));
        for (int i = 0; auto const& [act, text] : { std::pair { "start", Tr("&Start") }, { "stop", Tr("S&top") }, { "freeze", Tr("&Pause") }, { "thaw", Tr("&Resume") } }) {
            auto* button = new QPushButton(text);
            button->setEnabled(m_acts[QLatin1String(act)]->isEnabled());
            connect(button, &QPushButton::clicked, window, [this, window, act] {
                window->close();
                Do(QLatin1String(act));
            });
            put(button, at(7 + 60 * i + i / 3, 152, 56, 14));
            ++i;
        }

        auto* others = new QWidget;
        auto* list = new QVBoxLayout(others);
        list->setContentsMargins(11, 11, 11, 11);
        auto* about = new QLabel(Tr("Some services depend on other services. If a service is stopped, or is not running properly, dependent services can be affected."));
        about->setWordWrap(true);
        list->addWidget(about);
        auto const tree = [&](QString const& name) {
            list->addWidget(new QLabel(name));
            auto* names = new QTreeWidget;
            names->setHeaderHidden(true);
            names->setRootIsDecorated(false);
            names->setAccessibleName(name);
            list->addWidget(names, 1);
            return names;
        };
        auto* needs = tree(Tr("This service depends on the following system components:"));
        auto* neededBy = tree(Tr("The following system components depend on this service:"));
        tabs->addTab(others, Tr("Dependencies"));

        auto* process = new QProcess(window);
        connect(process, &QProcess::finished, window, [this, process, path, needs, neededBy] {
            for (auto const& each : QString::fromUtf8(process->readAllStandardOutput()).split(QLatin1Char('\n'))) {
                auto const key = each.section(QLatin1Char('='), 0, 0);
                auto const value = each.section(QLatin1Char('='), 1);
                // With all that it is started with
                if (key == QLatin1String("ExecStart") && path->toPlainText().isEmpty())
                    path->setPlainText(value.section(QLatin1String("argv[]="), 1).section(QLatin1String(" ;"), 0, 0));
                auto* names = key == QLatin1String("Requires") || key == QLatin1String("Requisite") || key == QLatin1String("BindsTo") ? needs : key == QLatin1String("RequiredBy") || key == QLatin1String("BoundBy") ? neededBy : nullptr;
                if (!names)
                    continue;
                for (auto const& name : value.split(QLatin1Char(' '), Qt::SkipEmptyParts)) {
                    if (names->findItems(name, Qt::MatchExactly).isEmpty())
                        (new QTreeWidgetItem(names, { name }))->setIcon(0, m_icon);
                }
            }
            for (auto* names : { needs, neededBy }) {
                if (names->topLevelItemCount() == 0)
                    (new QTreeWidgetItem(names, { Tr("<No Dependencies>") }))->setDisabled(true);
            }
        });
        process->start(QStringLiteral("systemctl"), { QStringLiteral("show"), QStringLiteral("--no-pager"), QStringLiteral("--property=ExecStart,Requires,Requisite,BindsTo,RequiredBy,BoundBy"), QStringLiteral("--"), service });

        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        connect(buttons, &QDialogButtonBox::rejected, window, &QWidget::close);
        connect(buttons, &QDialogButtonBox::accepted, window, [this, window, startup, before] {
            window->close();
            if (int const now = startup->currentIndex(); now != before)
                Do(now == 0 ? QStringLiteral("enable") : now == 1 ? QStringLiteral("disable") : QStringLiteral("mask"));
        });
        auto* column = new QVBoxLayout(window);
        column->setContentsMargins(6, 7, 6, 7);
        column->setSpacing(7);
        column->addWidget(tabs);
        column->addWidget(buttons);
        column->setSizeConstraint(QLayout::SetFixedSize);
        window->show();
    }

    QTreeWidget* m_list;
    QIcon m_icon;
    QAction* m_properties;
    QHash<QString, QAction*> m_acts;
};

}

ConsolePage* MakeServicesPage() { return new ServicesPage; }

}
