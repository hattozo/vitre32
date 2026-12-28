// SPDX-License-Identifier: BSD-2-Clause
#include "XpTabs.h"

#include <LibVitreShell/Banner.h>

#include <QCheckBox>
#include <QComboBox>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusReply>
#include <QDialog>
#include <QGroupBox>
#include <QPainter>
#include <QPushButton>
#include <QStyledItemDelegate>
#include <QTreeWidget>
#include <QLabel>
#include <QRadioButton>

namespace Vitre {

XpTaskbarTab::XpTaskbarTab()
{
    (new QGroupBox(tr("Taskbar appearance"), this))->setGeometry(13, 13, 360, 168);
    (new QGroupBox(tr("Notification area"), this))->setGeometry(13, 188, 360, 158);
    m_bar = new QLabel(this);
    m_bar->setGeometry(25, 32, 336, 35);
    m_tray = new QLabel(this);
    m_tray->setGeometry(25, 208, 336, 35);
    auto const add = [&](QString const& text, int y) {
        auto* box = new QCheckBox(text, this);
        box->setGeometry(25, y, 330, 17);
        connect(box, &QCheckBox::clicked, this, [this] {
            ShowPreview();
            Q_EMIT Modified();
        });
        return box;
    };
    m_locked = add(tr("&Lock the taskbar"), 74);
    m_autoHide = add(tr("A&uto-hide the taskbar"), 95);
    m_onTop = add(tr("Keep the &taskbar on top of other windows"), 116);
    m_group = add(tr("&Group similar taskbar buttons"), 138);
    m_quickLaunch = add(tr("Show &Quick Launch"), 159);
    m_clock = add(tr("Show the cloc&k"), 250);
    auto* text = new QLabel(tr("You can keep the notification area uncluttered by hiding icons that you have not clicked recently."), this);
    text->setWordWrap(true);
    text->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    text->setGeometry(24, 276, 336, 30);
    m_hide = add(tr("&Hide inactive icons"), 311);
    m_hide->setFixedWidth(200);
    auto* customize = new QPushButton(tr("&Customize..."), this);
    customize->setGeometry(286, 312, 75, 23);
    customize->setAutoDefault(false);
    connect(m_hide, &QCheckBox::toggled, customize, &QWidget::setEnabled);
    connect(customize, &QPushButton::clicked, this, &XpTaskbarTab::Customize);
}

namespace {

struct Wish {
    char const* id;
    char const* name;
};
constexpr Wish s_wishes[] = {
    { "Auto", QT_TRANSLATE_NOOP("Vitre::XpTaskbarTab", "Hide when inactive") },
    { "Hide", QT_TRANSLATE_NOOP("Vitre::XpTaskbarTab", "Always hide") },
    { "Show", QT_TRANSLATE_NOOP("Vitre::XpTaskbarTab", "Always show") },
};

QString NameOfWish(QString const& id)
{
    for (auto const& wish : s_wishes) {
        if (id == QLatin1String(wish.id))
            return XpTaskbarTab::tr(wish.name);
    }
    return XpTaskbarTab::tr(s_wishes[0].name);
}

// A list to choose from, in the row that was clicked
class WishDelegate final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QWidget* createEditor(QWidget* parent, QStyleOptionViewItem const&, QModelIndex const& index) const override
    {
        if (index.column() != 1)
            return nullptr;
        auto* box = new QComboBox(parent);
        for (auto const& wish : s_wishes)
            box->addItem(XpTaskbarTab::tr(wish.name), QLatin1String(wish.id));
        connect(box, &QComboBox::activated, this, [this, box] { Q_EMIT const_cast<WishDelegate*>(this)->commitData(box); });
        return box;
    }
    void setEditorData(QWidget* editor, QModelIndex const& index) const override
    {
        auto* box = static_cast<QComboBox*>(editor);
        box->setCurrentIndex(std::max(0, box->findData(index.data(Qt::UserRole))));
    }
    void setModelData(QWidget* editor, QAbstractItemModel* model, QModelIndex const& index) const override
    {
        auto const* box = static_cast<QComboBox*>(editor);
        model->setData(index, box->currentData(), Qt::UserRole);
        model->setData(index, box->currentText());
    }
    QSize sizeHint(QStyleOptionViewItem const& option, QModelIndex const& index) const override
    {
        // Titles have some space
        return { QStyledItemDelegate::sizeHint(option, index).width(), index.data(Qt::UserRole + 1).toBool() ? 34 : 18 };
    }
    void paint(QPainter* painter, QStyleOptionViewItem const& option, QModelIndex const& index) const override
    {
        if (!index.data(Qt::UserRole + 1).toBool()) {
            QStyledItemDelegate::paint(painter, option, index);
            return;
        }
        if (index.column() != 0)
            return;
        auto bold = option.font;
        bold.setBold(true);
        painter->setFont(bold);
        painter->setPen(option.palette.color(QPalette::Text));
        painter->drawText(option.rect.x() + 14, option.rect.y() + 15, index.data().toString());
        QLinearGradient line(option.rect.x(), 0, option.rect.x() + 300, 0);
        line.setColorAt(0, QColor(0x70bfff));
        line.setColorAt(1, Qt::transparent);
        painter->fillRect(option.rect.x(), option.rect.y() + 20, 300, 1, line);
    }
};

}

void XpTaskbarTab::Customize()
{
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Customize Notifications"));
    dialog.setFixedSize(348, 390);
    auto const text = [&](QString const& words, int y, int height) {
        auto* label = new QLabel(words, &dialog);
        label->setWordWrap(true);
        label->setAlignment(Qt::AlignLeft | Qt::AlignTop);
        label->setGeometry(12, y, 328, height);
    };
    text(tr("Windows displays icons for active and urgent notifications, and hides inactive ones. You can change this behavior for items in the list below."), 9, 42);
    text(tr("Select an item, then choose its notification behavior:"), 64, 15);
    auto* list = new QTreeWidget(&dialog);
    list->setGeometry(12, 81, 328, 207);
    list->setHeaderLabels({ tr("Name"), tr("Behavior") });
    list->setRootIsDecorated(false);
    list->setIconSize({ 16, 16 });
    list->setColumnWidth(0, 186);
    list->setAccessibleName(tr("Icons"));
    list->setItemDelegate(new WishDelegate(list));
    list->setEditTriggers(QAbstractItemView::NoEditTriggers);
    auto const addTitle = [&](QString const& title) {
        auto* item = new QTreeWidgetItem(list, { title });
        item->setData(0, Qt::UserRole + 1, true);
        item->setData(1, Qt::UserRole + 1, true);
        item->setFlags(Qt::ItemIsEnabled);
    };
    static constexpr std::tuple<char const*, char const*, char const*> own[] = {
        { "Vitre32.Volume", QT_TRANSLATE_NOOP("Vitre::XpTaskbarTab", "Volume"), "audio-volume-high" },
        { "Vitre32.Network", QT_TRANSLATE_NOOP("Vitre::XpTaskbarTab", "Network Connections"), "network-idle" },
        { "Vitre32.Hardware", QT_TRANSLATE_NOOP("Vitre::XpTaskbarTab", "Safely Remove Hardware"), "remove-hardware" },
        { "Vitre32.Power", QT_TRANSLATE_NOOP("Vitre::XpTaskbarTab", "Power"), "battery" },
    };
    auto const add = [&](QString const& id, QString const& title) {
        auto name = title.isEmpty() ? id : title;
        QString icon = id;
        for (auto const& [known, words, picture] : own) {
            if (id == QLatin1String(known)) {
                name = tr(words);
                icon = QLatin1String(picture);
            }
        }
        auto const wish = m_wishes.value(id, QStringLiteral("Auto"));
        auto* item = new QTreeWidgetItem(list, { name, NameOfWish(wish) });
        item->setIcon(0, QIcon::fromTheme(icon, QIcon::fromTheme(QStringLiteral("application-x-executable"))));
        item->setData(0, Qt::UserRole, id);
        item->setData(1, Qt::UserRole, wish);
        item->setFlags(item->flags() | Qt::ItemIsEditable);
    };
    QStringList now;
    addTitle(tr("Current Items"));
    QDBusReply<QStringList> const there = QDBusConnection::sessionBus().call(QDBusMessage::createMethodCall(QStringLiteral("org.vitre32.Taskbar"), QStringLiteral("/Tray"), QStringLiteral("org.vitre32.Tray"), QStringLiteral("Programs")), QDBus::Block, 1000);
    for (auto const& entry : there.value()) {
        auto const id = entry.section(QLatin1Char('\n'), 0, 0);
        if (now.contains(id))
            continue;
        now << id;
        add(id, entry.section(QLatin1Char('\n'), 1));
    }
    addTitle(tr("Past Items"));
    for (auto it = m_wishes.cbegin(); it != m_wishes.cend(); ++it) {
        if (!now.contains(it.key()))
            add(it.key(), {});
    }
    connect(list, &QTreeWidget::itemClicked, list, [list](QTreeWidgetItem* item) {
        if (item->flags() & Qt::ItemIsEditable)
            list->editItem(item, 1);
    });
    auto const button = [&](QString const& words, int x, int y, int width) {
        auto* made = new QPushButton(words, &dialog);
        made->setGeometry(x, y, width, 23);
        made->setAutoDefault(false);
        return made;
    };
    connect(button(tr("&Restore Defaults"), 248, 305, 93), &QPushButton::clicked, list, [list] {
        for (int i = 0; i < list->topLevelItemCount(); ++i) {
            auto* item = list->topLevelItem(i);
            if (item->flags() & Qt::ItemIsEditable) {
                item->setData(1, Qt::UserRole, QStringLiteral("Auto"));
                item->setText(1, NameOfWish(QStringLiteral("Auto")));
            }
        }
    });
    auto* ok = button(tr("OK"), 185, 357, 75);
    ok->setDefault(true);
    connect(ok, &QPushButton::clicked, &dialog, &QDialog::accept);
    connect(button(tr("Cancel"), 266, 357, 75), &QPushButton::clicked, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted)
        return;
    for (int i = 0; i < list->topLevelItemCount(); ++i) {
        auto const* item = list->topLevelItem(i);
        if (item->flags() & Qt::ItemIsEditable)
            m_wishes[item->data(0, Qt::UserRole).toString()] = item->data(1, Qt::UserRole).toString();
    }
    Q_EMIT Modified();
}

void XpTaskbarTab::Load(ConfigFile const& settings)
{
    auto const show = [&](QCheckBox* box, char const* key, bool usual) { box->setChecked(settings.GetBool("Taskbar", key).value_or(usual)); };
    show(m_locked, "Locked", true);
    show(m_autoHide, "AutoHide", false);
    show(m_onTop, "AlwaysOnTop", true);
    show(m_group, "Group", true);
    show(m_quickLaunch, "ShowQuickLaunch", false);
    show(m_clock, "ShowClock", true);
    show(m_hide, "HideInactive", true);
    m_wishes.clear();
    for (auto const& key : settings.Keys("TrayIcons"))
        m_wishes[QString::fromStdString(key)] = QString::fromStdString(settings.Get("TrayIcons", key).value_or("Auto"));
    ShowPreview();
}

void XpTaskbarTab::Save(ConfigFile& settings)
{
    for (auto const& [key, box] : { std::pair { "Locked", m_locked }, { "AutoHide", m_autoHide }, { "AlwaysOnTop", m_onTop }, { "Group", m_group }, { "ShowQuickLaunch", m_quickLaunch }, { "ShowClock", m_clock }, { "HideInactive", m_hide } })
        settings.Set("Taskbar", key, box->isChecked() ? "true" : "false");
    for (auto it = m_wishes.cbegin(); it != m_wishes.cend(); ++it)
        settings.Set("TrayIcons", it.key().toStdString(), it.value().toStdString());
}

// explorer.exe has a picture for all that these can be.
void XpTaskbarTab::ShowPreview()
{
    int const number = (m_quickLaunch->isChecked() ? 0 : 4) + (m_group->isChecked() ? 0 : 2) + (m_locked->isChecked() ? 0 : 1);
    m_bar->setPixmap(ImportedBitmap(m_autoHide->isChecked() ? "TaskbarHidden" : ("TaskbarLook" + std::to_string(number)).c_str()));
    auto const hiding = ImportedBitmap(m_clock->isChecked() ? "TaskbarHidesClock" : "TaskbarHides");
    m_tray->setPixmap(m_hide->isChecked() && !hiding.isNull() ? hiding : ImportedBitmap(m_clock->isChecked() ? "TaskbarTrayClock" : "TaskbarTray"));
}

XpStartTab::XpStartTab()
{
    m_picture = new QLabel(this);
    m_picture->setGeometry(15, 13, 300, 180);
    auto const add = [&](QString const& text, QString const& description, int y) {
        auto* choice = new QRadioButton(text, this);
        choice->setGeometry(15, y, 260, 17);
        auto* label = new QLabel(description, this);
        label->setWordWrap(true);
        label->setAlignment(Qt::AlignLeft | Qt::AlignTop);
        label->setGeometry(34, y + 18, 250, 30);
        connect(choice, &QRadioButton::clicked, this, [this] {
            ShowPreview();
            Q_EMIT Modified();
        });
        return choice;
    };
    m_new = add(tr("&Start menu"), tr("Select this menu style for easy access to the Internet, e-mail, and your favorite programs."), 219);
    m_classic = add(tr("Classic Start &menu"), tr("Select this option to use the menu style from earlier versions of Windows."), 284);
}

void XpStartTab::Load(ConfigFile const& settings)
{
    bool const isClassic = settings.GetBool("StartMenu", "Classic").value_or(false);
    (isClassic ? m_classic : m_new)->setChecked(true);
    ShowPreview();
}

void XpStartTab::Save(ConfigFile& settings) { settings.Set("StartMenu", "Classic", m_classic->isChecked() ? "true" : "false"); }

void XpStartTab::ShowPreview() { m_picture->setPixmap(ImportedBitmap(m_classic->isChecked() ? "StartMenuOld" : "StartMenuNew")); }

}
