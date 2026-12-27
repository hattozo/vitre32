// SPDX-License-Identifier: BSD-2-Clause
// Which program opens what, as in Windows Vista and 7: the places are measured in 7. Their
// home with the four links is in ControlPages, as it has nothing but text.
#include "SettingsPages.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreShell/AutoPlay.h>
#include <LibVitreShell/CommandLink.h>
#include <LibVitreShell/Launcher.h>

#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QHash>
#include <QHeaderView>
#include <QLabel>
#include <QMimeDatabase>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QTreeWidget>

#include <algorithm>
#include <set>

namespace Vitre {

namespace {

constexpr int s_footHeight = 45; // of the gray strip
constexpr int s_typeRole = Qt::UserRole;

QString Tr(char const* text) { return QCoreApplication::translate("Vitre::DefaultPrograms", text); }

// One of a kind of files, or a protocol such as "mailto"
QString DescriptionOf(QMimeDatabase const& types, QString const& type)
{
    if (type.startsWith(QLatin1String("x-scheme-handler/")))
        return Tr("URL:%1 Protocol").arg(type.section(QLatin1Char('/'), 1).toUpper());
    auto const known = types.mimeTypeForName(type);
    return known.isValid() ? known.comment() : type;
}

// "Extensions" with a line, above those that belong to it
class GroupDelegate final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize sizeHint(QStyleOptionViewItem const& option, QModelIndex const& index) const override
    {
        return { QStyledItemDelegate::sizeHint(option, index).width(), index.parent().isValid() ? 20 : 22 };
    }
    void paint(QPainter* painter, QStyleOptionViewItem const& option, QModelIndex const& index) const override
    {
        if (index.parent().isValid()) {
            QStyledItemDelegate::paint(painter, option, index);
            return;
        }
        if (index.column() > 0)
            return;
        auto const* view = qobject_cast<QTreeView const*>(option.widget);
        int const width = view ? view->viewport()->width() : option.rect.width();
        QRect const area(option.rect.x() + 12, option.rect.y(), width - 24, option.rect.height());
        painter->save();
        painter->setClipping(false);
        painter->setPen(QColor(0, 51, 153));
        painter->drawText(area, Qt::AlignLeft | Qt::AlignVCenter, index.data().toString());
        int const from = area.x() + painter->fontMetrics().horizontalAdvance(index.data().toString()) + 6;
        painter->fillRect(from, area.center().y() + 1, area.right() - from, 1, QColor(213, 223, 229));
        painter->restore();
    }
};

QTreeWidget* MakeTable(QStringList const& headers, QWidget* parent)
{
    auto* table = new QTreeWidget(parent);
    table->setHeaderLabels(headers);
    table->setRootIsDecorated(false);
    table->setIndentation(0);
    table->setUniformRowHeights(false);
    table->setIconSize({ 16, 16 });
    table->setAllColumnsShowFocus(true);
    table->header()->setSectionsClickable(true);
    return table;
}

// The programs that say what they open
std::vector<DesktopEntry const*> ProgramsWithTypes(Launcher& launcher)
{
    std::vector<DesktopEntry const*> programs;
    std::set<std::string> names;
    for (auto const& entry : launcher.Entries()) {
        if (!entry.hidden && !entry.isOfOtherVersion && !entry.mimeTypes.empty() && names.insert(entry.name).second)
            programs.push_back(&entry);
    }
    return programs;
}

QStringList TypesOf(DesktopEntry const& program)
{
    QStringList types;
    for (auto const& type : program.mimeTypes)
        types << QString::fromStdString(type);
    types.removeDuplicates();
    return types;
}

// Which one "Choose defaults for this program" is about
QString s_program;

// "Set your default programs"

class ProgramsPage final : public SettingsPage {
public:
    explicit ProgramsPage(QWidget* parent)
        : SettingsPage(parent)
    {
        AddTitle(Tr("Set your default programs"), 20, 18);
        AddText(Tr("To set a program as the default for all file types and protocols it can open, click the program and then click Set as default."), 20, 45, 740);
        m_list = MakeTable({ Tr("Programs") }, this);
        m_list->header()->setStretchLastSection(true);
        m_list->setAccessibleName(Tr("Programs"));
        for (auto const* program : ProgramsWithTypes(m_launcher)) {
            auto* item = new QTreeWidgetItem(m_list, { QString::fromStdString(program->name) });
            item->setIcon(0, Launcher::IconFor(program));
            item->setData(0, Qt::UserRole, QString::fromStdString(program->id));
        }
        m_list->sortItems(0, Qt::AscendingOrder);
        m_icon = new QLabel(this);
        m_name = AddText({}, 322, 81, 400);
        m_maker = AddText({}, 322, 96, 400);
        m_about = new QPlainTextEdit(Tr("(Select a program for more information)"), this);
        m_about->setReadOnly(true);
        m_about->setEnabled(false);
        m_about->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
        m_about->setAccessibleName(Tr("Description"));
        m_state = AddText({}, 290, 298, 470);
        m_all = new CommandLink(Tr("&Set this program as default"), this, Tr("Use the selected program to open all file types and protocols it can open by default."));
        m_some = new CommandLink(Tr("&Choose defaults for this program"), this, Tr("Choose which file types and protocols the selected program opens by default."));
        m_all->hide();
        m_some->hide();
        connect(m_list, &QTreeWidget::currentItemChanged, this, &ProgramsPage::ShowProgram);
        connect(m_all, &QAbstractButton::clicked, this, [this] {
            if (auto const* program = Chosen(); program && !Launcher::SetDefault(TypesOf(*program), QString::fromStdString(program->id)))
                m_state->setText(Tr("The choice could not be saved."));
            else
                ShowProgram();
        });
        connect(m_some, &QAbstractButton::clicked, this, [this] {
            s_program = m_list->currentItem()->data(0, Qt::UserRole).toString();
            Q_EMIT SettingsPage::Chosen(QStringLiteral("SetProgramAssociations"));
        });
        AddFoot(tr("OK"));
        m_cancel->hide();
        // The list would choose its first one with the keyboard.
        QTimer::singleShot(0, this, [this] { m_accept->setFocus(); });
        // The one whose defaults were just chosen
        for (int i = 0; i < m_list->topLevelItemCount(); ++i) {
            if (!s_program.isEmpty() && m_list->topLevelItem(i)->data(0, Qt::UserRole).toString() == s_program)
                m_list->setCurrentItem(m_list->topLevelItem(i));
        }
    }
    bool HasPane() const override { return false; }
    int ContentHeight(int) const override { return 500; }

private:
    DesktopEntry const* Chosen() { return m_list->currentItem() ? m_launcher.Find(m_list->currentItem()->data(0, Qt::UserRole).toString()) : nullptr; }
    void ShowProgram()
    {
        auto const* program = Chosen();
        if (!program)
            return;
        m_icon->setPixmap(Launcher::IconFor(program).pixmap(32, 32));
        m_name->setText(QString::fromStdString(program->name));
        m_maker->setText(QString::fromStdString(program->id).startsWith(QLatin1String("org.vitre32.")) ? QStringLiteral("Vitre32") : QString::fromStdString(program->id).section(QLatin1String(".desktop"), 0, 0));
        m_about->setEnabled(true);
        m_about->setPlainText(program->comment.empty() ? Tr("(This program has no description.)") : QString::fromStdString(program->comment));
        auto const types = TypesOf(*program);
        qsizetype const count = std::ranges::count_if(types, [&](auto const& type) {
            auto const* now = m_launcher.DefaultForType(type);
            return now && now->id == program->id;
        });
        m_state->setText(count == types.size() ? Tr("This program has all its defaults") : Tr("This program has %1 out of %2 defaults").arg(count).arg(types.size()));
        m_all->setEnabled(count < types.size());
        m_all->show();
        m_some->show();
    }
    void resizeEvent(QResizeEvent* event) override
    {
        SettingsPage::resizeEvent(event);
        int const foot = height() - s_footHeight;
        m_list->setGeometry(20, 81, 250, foot - 20 - 81);
        m_icon->setGeometry(285, 83, 32, 32);
        int const wide = width() - 290 - 22;
        for (auto* label : { m_name, m_maker })
            label->resize(wide - 32, label->fontMetrics().height());
        m_about->setGeometry(290, 131, wide, 149);
        m_state->setGeometry(290, 298, wide, 17);
        m_all->setGeometry(290, 322, wide, m_all->heightForWidth(wide));
        m_some->setGeometry(290, m_all->geometry().bottom() + 1, wide, m_some->heightForWidth(wide));
        m_accept->move(width() - 22 - m_accept->width(), m_accept->y());
    }

    Launcher m_launcher;
    QTreeWidget* m_list;
    QLabel* m_icon;
    QLabel* m_name;
    QLabel* m_maker;
    QPlainTextEdit* m_about;
    QLabel* m_state;
    CommandLink* m_all;
    CommandLink* m_some;
};

// Fills a table with endings and protocols. `types` limits it to these.
void FillTypes(QTreeWidget& table, Launcher& launcher, QStringList const* types, std::function<void(QTreeWidgetItem&, QString const& type, DesktopEntry const*)> const& finish)
{
    QMimeDatabase const known;
    auto* endings = new QTreeWidgetItem(&table, { Tr("Extensions") });
    auto* protocols = new QTreeWidgetItem(&table, { Tr("Protocols") });
    for (auto* group : { endings, protocols }) {
        group->setFlags(Qt::ItemIsEnabled);
        group->setFirstColumnSpanned(true);
    }
    // Each program and icon only once, as there are more than a thousand endings
    QHash<QString, DesktopEntry const*> programs;
    QHash<QString, QIcon> icons;
    auto const add = [&](QTreeWidgetItem& group, QString const& name, QString const& type) {
        if (types && !types->contains(type))
            return;
        auto program = programs.constFind(type);
        if (program == programs.constEnd())
            program = programs.insert(type, launcher.DefaultForType(type));
        auto icon = icons.constFind(type);
        if (icon == icons.constEnd())
            icon = icons.insert(type, type.startsWith(QLatin1String("x-scheme-handler/")) ? Launcher::IconFor(*program) : Launcher::IconForFile(QFileInfo(QStringLiteral("/nonexistent/file") + name)));
        auto* item = new QTreeWidgetItem(&group, { name, DescriptionOf(known, type) });
        item->setIcon(0, *icon);
        item->setData(0, s_typeRole, type);
        finish(*item, type, *program);
    };
    QMap<QString, QString> all;
    for (auto const& type : known.allMimeTypes()) {
        for (auto const& suffix : type.suffixes()) {
            if (auto const ending = QLatin1Char('.') + suffix; !all.contains(ending))
                all.insert(ending, known.mimeTypeForFile(QStringLiteral("file") + ending, QMimeDatabase::MatchExtension).name());
        }
    }
    for (auto it = all.cbegin(); it != all.cend(); ++it)
        add(*endings, it.key(), it.value());
    QStringList schemes;
    for (auto const& entry : launcher.Entries()) {
        for (auto const& type : entry.mimeTypes) {
            if (type.starts_with("x-scheme-handler/"))
                schemes << QString::fromStdString(type);
        }
    }
    schemes.removeDuplicates();
    schemes.sort();
    for (auto const& type : schemes)
        add(*protocols, type.section(QLatin1Char('/'), 1).toUpper(), type);
    for (auto* group : { endings, protocols }) {
        group->setHidden(group->childCount() == 0);
        group->setExpanded(true);
    }
}

// "Associate a file type or protocol with a program"

class AssociationsPage final : public SettingsPage {
public:
    explicit AssociationsPage(QWidget* parent)
        : SettingsPage(parent)
    {
        AddTitle(Tr("Associate a file type or protocol with a specific program"), 20, 18);
        AddText(Tr("Click on an extension to view the program that currently opens it by default. To change the default program, click Change program."), 20, 45, 740);
        m_icon = new QLabel(this);
        m_icon->setGeometry(27, 79, 32, 32);
        m_icon->setPixmap(QIcon::fromTheme(QStringLiteral("unknown"), QIcon::fromTheme(QStringLiteral("text-x-generic"))).pixmap(32, 32));
        m_ending = AddText(Tr("No extension or protocol selected"), 62, 76, 540);
        m_kind = AddText({}, 62, 91, 540);
        m_opens = AddText({}, 62, 106, 540);
        for (auto* label : { m_kind, m_opens })
            label->setFixedHeight(label->fontMetrics().height());
        m_change = new QPushButton(Tr("&Change program..."), this);
        m_change->setEnabled(false);
        m_table = MakeTable({ Tr("Name"), Tr("Description"), Tr("Current Default") }, this);
        m_table->setItemDelegate(new GroupDelegate(m_table));
        m_table->setAccessibleName(Tr("File types and protocols"));
        FillTypes(*m_table, m_launcher, nullptr, [](QTreeWidgetItem& item, QString const&, DesktopEntry const* program) { item.setText(2, NameOf(program)); });
        m_table->header()->resizeSection(0, 144);
        m_table->header()->resizeSection(1, 312);
        connect(m_table, &QTreeWidget::currentItemChanged, this, &AssociationsPage::ShowType);
        connect(m_table, &QTreeWidget::itemDoubleClicked, this, &AssociationsPage::Change);
        connect(m_change, &QPushButton::clicked, this, &AssociationsPage::Change);
        AddFoot(tr("Close"));
        m_cancel->hide();
    }
    bool HasPane() const override { return false; }
    int ContentHeight(int) const override { return 400; }

private:
    static QString NameOf(DesktopEntry const* program) { return program ? QString::fromStdString(program->name) : Tr("Unknown application"); }
    void ShowType()
    {
        auto const* item = m_table->currentItem();
        bool const isType = item && item->parent();
        m_change->setEnabled(isType);
        if (!isType)
            return;
        m_icon->setPixmap(item->icon(0).pixmap(32, 32));
        m_ending->setText(item->text(0));
        m_kind->setText(item->text(1));
        m_opens->setText(item->text(2));
    }
    void Change()
    {
        auto* item = m_table->currentItem();
        if (!item || !item->parent())
            return;
        auto const type = item->data(0, s_typeRole).toString();
        auto const id = m_launcher.Choose(type, item->text(1).isEmpty() ? item->text(0) : item->text(1), this);
        if (id.isEmpty() || !Launcher::SetDefault(type, id))
            return;
        auto const name = NameOf(m_launcher.Find(id));
        // All endings of the same type go there, too.
        for (int i = 0; i < item->parent()->childCount(); ++i) {
            if (auto* other = item->parent()->child(i); other->data(0, s_typeRole).toString() == type)
                other->setText(2, name);
        }
        ShowType();
    }
    void resizeEvent(QResizeEvent* event) override
    {
        SettingsPage::resizeEvent(event);
        m_change->setGeometry(width() - 22 - 129, 88, 129, 23);
        m_table->setGeometry(20, 129, width() - 42, height() - s_footHeight - 20 - 129);
        m_accept->move(width() - 22 - m_accept->width(), m_accept->y());
    }

    Launcher m_launcher;
    QLabel* m_icon;
    QLabel* m_ending;
    QLabel* m_kind;
    QLabel* m_opens;
    QPushButton* m_change;
    QTreeWidget* m_table;
};

// What one program opens

class ProgramTypesPage final : public SettingsPage {
public:
    explicit ProgramTypesPage(QWidget* parent)
        : SettingsPage(parent)
    {
        auto const* program = m_launcher.Find(s_program);
        AddTitle(Tr("Set associations for a program"), 20, 18);
        AddText(Tr("Select the extensions you want this program to open by default, and then click Save."), 20, 45, 740);
        auto* icon = new QLabel(this);
        icon->setGeometry(27, 79, 32, 32);
        icon->setPixmap(Launcher::IconFor(program).pixmap(32, 32));
        AddText(program ? QString::fromStdString(program->name) : QString(), 67, 81, 500);
        AddText(program ? QString::fromStdString(program->comment) : QString(), 67, 97, 620)->setFixedHeight(fontMetrics().height());
        m_all = new QCheckBox(Tr("Select &All"), this);
        m_all->move(26, 124);
        m_table = MakeTable({ Tr("Name"), Tr("Description"), Tr("Current Default") }, this);
        m_table->setItemDelegate(new GroupDelegate(m_table));
        m_table->setAccessibleName(Tr("File types and protocols"));
        auto const types = program ? TypesOf(*program) : QStringList();
        FillTypes(*m_table, m_launcher, &types, [&](QTreeWidgetItem& item, QString const&, DesktopEntry const* now) {
            bool const isOurs = now && program && now->id == program->id;
            item.setText(2, now ? QString::fromStdString(now->name) : Tr("Unknown application"));
            item.setCheckState(0, isOurs ? Qt::Checked : Qt::Unchecked);
            if (isOurs) // Only another program can take it away.
                item.setFlags(item.flags() & ~Qt::ItemIsUserCheckable);
        });
        m_table->header()->resizeSection(0, 144);
        m_table->header()->resizeSection(1, 312);
        connect(m_all, &QCheckBox::clicked, this, [this](bool isOn) {
            for (auto* item : Items()) {
                if (item->flags() & Qt::ItemIsUserCheckable)
                    item->setCheckState(0, isOn ? Qt::Checked : Qt::Unchecked);
            }
        });
        AddFoot(tr("Save"));
    }
    bool HasPane() const override { return false; }
    int ContentHeight(int) const override { return 400; }

private:
    QList<QTreeWidgetItem*> Items() const
    {
        QList<QTreeWidgetItem*> items;
        for (int i = 0; i < m_table->topLevelItemCount(); ++i) {
            for (int j = 0; j < m_table->topLevelItem(i)->childCount(); ++j)
                items << m_table->topLevelItem(i)->child(j);
        }
        return items;
    }
    void Accept() override
    {
        QStringList chosen;
        for (auto const* item : Items()) {
            if ((item->flags() & Qt::ItemIsUserCheckable) && item->checkState(0) == Qt::Checked)
                chosen << item->data(0, s_typeRole).toString();
        }
        chosen.removeDuplicates();
        if (!chosen.isEmpty())
            Launcher::SetDefault(chosen, s_program);
        SettingsPage::Accept();
    }
    void resizeEvent(QResizeEvent* event) override
    {
        SettingsPage::resizeEvent(event);
        m_table->setGeometry(20, 146, width() - 42, height() - s_footHeight - 20 - 146);
        m_cancel->move(width() - 22 - m_cancel->width(), m_cancel->y());
        m_accept->move(m_cancel->x() - 9 - m_accept->width(), m_accept->y());
    }

    Launcher m_launcher;
    QCheckBox* m_all;
    QTreeWidget* m_table;
};

// "AutoPlay"

class AutoPlayPage final : public SettingsPage {
public:
    explicit AutoPlayPage(QWidget* parent)
        : SettingsPage(parent)
    {
        auto const settings = Settings();
        AddTitle(Tr("Choose what happens when you insert each type of media or device"), 60, 10);
        m_on = new QCheckBox(Tr("&Use AutoPlay for all media and devices"), this);
        m_on->move(60, 35);
        m_on->setChecked(AutoPlay::IsOn(settings));
        m_media = AddHeading(Tr("Media"), 60, 62, 697);
        int y = 88;
        for (auto const& kind : AutoPlay::Kinds()) {
            bool const isDrive = qstrcmp(kind.key, "Drive") == 0;
            if (isDrive) {
                m_devices = AddHeading(Tr("Devices"), 60, y + 12, 697);
                y += 38;
            }
            auto* icon = new QLabel(this);
            icon->setPixmap(QIcon::fromTheme(QLatin1String(kind.icon), QIcon::fromTheme(QStringLiteral("drive-optical"))).pixmap(16, 16));
            icon->setGeometry(60, y + 3, 16, 16);
            AddText(AutoPlay::NameOf(kind), 79, y + 4, 200);
            auto* box = new QComboBox(this);
            box->setGeometry(281, y, 350, 23);
            box->setAccessibleName(AutoPlay::NameOf(kind));
            using Action = AutoPlay::Action;
            for (auto const action : { Action::Default, Action::Play, Action::Open, Action::Nothing, Action::Ask }) {
                if (action != Action::Play || kind.canPlay)
                    box->addItem(AutoPlay::NameOf(action), int(action));
            }
            auto italic = box->font();
            italic.setItalic(true);
            box->setItemData(0, italic, Qt::FontRole);
            box->setCurrentIndex(box->findData(int(AutoPlay::Chosen(settings, QLatin1String(kind.key)))));
            box->setEnabled(m_on->isChecked());
            connect(m_on, &QCheckBox::toggled, box, &QWidget::setEnabled);
            m_boxes << box;
            y += isDrive ? 30 : qstrcmp(kind.key, "VideoDisc") == 0 || qstrcmp(kind.key, "Disc") == 0 ? 49 : 30;
        }
        auto* usual = new QPushButton(Tr("&Reset all defaults"), this);
        usual->setGeometry(60, y + 18, 118, 23);
        connect(usual, &QPushButton::clicked, this, [this] {
            for (auto* box : std::as_const(m_boxes))
                box->setCurrentIndex(0);
        });
        m_end = y + 60;
        AddFoot(tr("Save"));
    }
    bool HasPane() const override { return false; }
    int ContentHeight(int) const override { return m_end + s_footHeight; }

private:
    void Accept() override
    {
        auto settings = Settings();
        settings.Set("AutoPlay", "Enabled", m_on->isChecked() ? "true" : "false");
        for (qsizetype i = 0; i < m_boxes.size(); ++i)
            AutoPlay::Set(settings, QLatin1String(AutoPlay::Kinds()[i].key), AutoPlay::Action(m_boxes[i]->currentData().toInt()));
        Save(settings);
        SettingsPage::Accept();
    }
    void resizeEvent(QResizeEvent* event) override
    {
        SettingsPage::resizeEvent(event);
        for (auto* rule : { m_media, m_devices })
            rule->resize(width() - 28 - rule->x(), 1);
        m_cancel->move(width() - 40 - m_cancel->width(), m_cancel->y());
        m_accept->move(m_cancel->x() - 9 - m_accept->width(), m_accept->y());
    }

    QCheckBox* m_on;
    QWidget* m_media;
    QWidget* m_devices { nullptr };
    QList<QComboBox*> m_boxes;
    int m_end { 0 };
};

}

SettingsPage* MakeDefaultsPage(QString const& page, QWidget* parent)
{
    if (page == QLatin1String("SetDefaultPrograms"))
        return new ProgramsPage(parent);
    if (page == QLatin1String("SetAssociations"))
        return new AssociationsPage(parent);
    if (page == QLatin1String("SetProgramAssociations"))
        return new ProgramTypesPage(parent);
    if (page == QLatin1String("AutoPlay"))
        return new AutoPlayPage(parent);
    return nullptr;
}

}
