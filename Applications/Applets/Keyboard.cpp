// SPDX-License-Identifier: BSD-2-Clause
#include "Widgets.h"

#include <QComboBox>
#include <QDialog>
#include <QFile>
#include <QGroupBox>
#include <QLineEdit>
#include <QListWidget>
#include <QTextStream>

namespace Vitre {

namespace {

// Windows has four delays, and 31 rates from 2 to 30 letters per second.
constexpr int s_delays[] = { 1000, 750, 500, 250 };
constexpr int s_slowestRate = 2;
constexpr int s_fastestRate = 32;
// The time of one blink, and none at all
constexpr int s_blinks[] = { 0, 2400, 2000, 1600, 1300, 1060, 800, 600, 400 };

class SpeedTab final : public SettingsTab {
    Q_OBJECT
public:
    SpeedTab()
    {
        (new QGroupBox(tr("Character repeat"), this))->setGeometry(13, 14, 355, 234);
        Picture(this, "keyboard-repeat-delay", 35, 42);
        Text(this, tr("Repeat delay:"), 86, 40, 200);
        Text(this, tr("Long"), 86, 64, 30);
        m_delay = Slider(this, 117, 60, 198, 3, tr("Repeat delay"));
        Text(this, tr("Short"), 317, 64, 40);
        Picture(this, "keyboard-repeat-rate", 35, 118);
        Text(this, tr("Repeat rate:"), 86, 115, 200);
        Text(this, tr("Slow"), 86, 139, 30);
        m_rate = Slider(this, 117, 135, 198, s_fastestRate - s_slowestRate, tr("Repeat rate"));
        Text(this, tr("Fast"), 317, 139, 40);
        Text(this, tr("Click here and hold down a key to test repeat rate:"), 34, 188, 314);
        auto* test = new QLineEdit(this);
        test->setGeometry(34, 206, 314, 22);
        test->setAccessibleName(tr("Test"));
        test->setToolTip(tr("Apply the settings first."));
        (new QGroupBox(tr("Cursor blink rate"), this))->setGeometry(13, 258, 355, 78);
        Text(this, tr("None"), 86, 288, 30);
        m_blink = Slider(this, 117, 284, 198, int(std::size(s_blinks)) - 1, tr("Cursor blink rate"));
        Text(this, tr("Fast"), 317, 288, 40);
        for (auto* slider : { m_delay, m_rate, m_blink })
            connect(slider, &QSlider::valueChanged, this, &SettingsTab::Modified);
    }

    void Load(ConfigFile const& settings) override
    {
        auto const nearest = [](auto const& values, int wanted) {
            int best = 0;
            for (int i = 0; i < int(std::size(values)); ++i) {
                if (std::abs(values[i] - wanted) < std::abs(values[best] - wanted))
                    best = i;
            }
            return best;
        };
        for (auto const& [slider, value] : { std::pair { m_delay, nearest(s_delays, settings.GetInt("Keyboard", "RepeatDelay").value_or(500)) },
                 { m_rate, settings.GetInt("Keyboard", "RepeatRate").value_or(30) - s_slowestRate },
                 { m_blink, nearest(s_blinks, settings.GetInt("Keyboard", "CursorBlink").value_or(1060)) } }) {
            QSignalBlocker const blocker(slider);
            slider->setValue(value);
        }
    }
    void Save(ConfigFile& settings) override
    {
        settings.Set("Keyboard", "RepeatDelay", std::to_string(s_delays[m_delay->value()]));
        settings.Set("Keyboard", "RepeatRate", std::to_string(m_rate->value() + s_slowestRate));
        settings.Set("Keyboard", "CursorBlink", std::to_string(s_blinks[m_blink->value()]));
    }

private:
    QSlider* m_delay;
    QSlider* m_rate;
    QSlider* m_blink;
};

struct Layout {
    QString id;     // "de" or "de(nodeadkeys)"
    QString name;
};

// What the X keyboard extension knows: its list has a section for each kind.
QList<Layout> KnownLayouts()
{
    QList<Layout> layouts;
    for (auto const* path : { "/usr/share/X11/xkb/rules/evdev.lst", "/usr/share/X11/xkb/rules/base.lst", "/usr/local/share/X11/xkb/rules/base.lst", "/usr/X11R6/share/X11/xkb/rules/base.lst", "/usr/pkg/share/X11/xkb/rules/base.lst" }) {
        QFile file(QString::fromLatin1(path));
        if (!file.open(QIODevice::ReadOnly))
            continue;
        QTextStream stream(&file);
        QString section;
        while (!stream.atEnd()) {
            auto const line = stream.readLine().trimmed();
            if (line.startsWith(QLatin1Char('!'))) {
                section = line.mid(1).trimmed();
                continue;
            }
            auto const id = line.section(QLatin1Char(' '), 0, 0);
            auto const rest = line.mid(id.size()).trimmed();
            if (section == QLatin1String("layout") && !rest.isEmpty() && id != QLatin1String("custom"))
                layouts << Layout { id, rest };
            else if (section == QLatin1String("variant") && rest.contains(QLatin1Char(':')))
                layouts << Layout { QStringLiteral("%1(%2)").arg(rest.section(QLatin1Char(':'), 0, 0), id), rest.section(QLatin1Char(':'), 1).trimmed() };
        }
        break;
    }
    std::sort(layouts.begin(), layouts.end(), [](auto const& a, auto const& b) { return a.name.localeAwareCompare(b.name) < 0; });
    return layouts;
}

class LayoutsTab final : public SettingsTab {
    Q_OBJECT
public:
    LayoutsTab()
        : m_known(KnownLayouts())
    {
        (new QGroupBox(tr("Installed input locales"), this))->setGeometry(13, 14, 355, 170);
        Text(this, tr("Keyboard layouts, the first one is the default:"), 23, 34, 330);
        m_list = new QListWidget(this);
        m_list->setGeometry(23, 52, 335, 92);
        m_list->setAccessibleName(tr("Keyboard layouts"));
        auto* add = Button(this, tr("A&dd..."), 23, 152, 104);
        m_remove = Button(this, tr("&Remove"), 139, 152, 104);
        m_first = Button(this, tr("&Set as Default"), 255, 152, 104);
        (new QGroupBox(tr("Hot keys for input locales"), this))->setGeometry(13, 196, 355, 62);
        Text(this, tr("Switch between input locales:"), 23, 224, 160);
        m_switch = new QComboBox(this);
        m_switch->setGeometry(190, 220, 168, 21);
        m_switch->setAccessibleName(tr("Switch between input locales"));
        for (auto const& [name, option] : { std::pair { tr("(None)"), "" }, { tr("Left Alt+Shift"), "grp:lalt_lshift_toggle" }, { tr("Ctrl+Shift"), "grp:ctrl_shift_toggle" }, { tr("Super+Space"), "grp:win_space_toggle" }, { tr("Caps Lock"), "grp:caps_toggle" } })
            m_switch->addItem(name, QString::fromLatin1(option));
        connect(add, &QPushButton::clicked, this, &LayoutsTab::Add);
        connect(m_remove, &QPushButton::clicked, this, [this] {
            delete m_list->currentItem();
            Update();
            Q_EMIT Modified();
        });
        connect(m_first, &QPushButton::clicked, this, [this] {
            m_list->insertItem(0, m_list->takeItem(m_list->currentRow()));
            m_list->setCurrentRow(0);
            Q_EMIT Modified();
        });
        connect(m_list, &QListWidget::currentRowChanged, this, &LayoutsTab::Update);
        connect(m_switch, &QComboBox::activated, this, &SettingsTab::Modified);
    }

    void Load(ConfigFile const& settings) override
    {
        auto const get = [&](char const* key) { return QString::fromStdString(settings.Get("Keyboard", key).value_or("")); };
        m_list->clear();
        auto const variants = get("Variant").split(QLatin1Char(','));
        int number = 0;
        for (auto const& layout : get("Layout").split(QLatin1Char(','), Qt::SkipEmptyParts)) {
            auto const variant = variants.value(number++);
            AddItem(variant.isEmpty() ? layout : QStringLiteral("%1(%2)").arg(layout, variant));
        }
        m_otherOptions.clear();
        m_switch->setCurrentIndex(0);
        for (auto const& option : get("Options").split(QLatin1Char(','), Qt::SkipEmptyParts)) {
            if (int const index = m_switch->findData(option); index > 0)
                m_switch->setCurrentIndex(index);
            else
                m_otherOptions << option; // the user's own stay
        }
        if (m_list->count() == 0)
            AddItem(QStringLiteral("us"));
        m_list->setCurrentRow(0);
        m_wasEmpty = get("Layout").isEmpty();
        Update();
    }

    void Save(ConfigFile& settings) override
    {
        QStringList layouts;
        QStringList variants;
        for (int i = 0; i < m_list->count(); ++i) {
            auto const id = m_list->item(i)->data(Qt::UserRole).toString();
            layouts << id.section(QLatin1Char('('), 0, 0);
            variants << id.section(QLatin1Char('('), 1).remove(QLatin1Char(')'));
        }
        // The system's own choice is left alone while nothing else is wanted.
        if (!(m_wasEmpty && layouts == QStringList { QStringLiteral("us") } && variants == QStringList { QString() })) {
            settings.Set("Keyboard", "Layout", layouts.join(QLatin1Char(',')).toStdString());
            settings.Set("Keyboard", "Variant", variants.join(QLatin1Char(',')).toStdString());
        }
        auto options = m_otherOptions;
        if (auto const option = m_switch->currentData().toString(); !option.isEmpty())
            options << option;
        settings.Set("Keyboard", "Options", options.join(QLatin1Char(',')).toStdString());
    }

private:
    void AddItem(QString const& id)
    {
        auto name = id;
        for (auto const& layout : m_known) {
            if (layout.id == id)
                name = layout.name;
        }
        (new QListWidgetItem(name, m_list))->setData(Qt::UserRole, id);
    }

    void Update()
    {
        m_remove->setEnabled(m_list->count() > 1 && m_list->currentRow() >= 0);
        m_first->setEnabled(m_list->currentRow() > 0);
        m_switch->setEnabled(m_list->count() > 1);
    }

    void Add()
    {
        QDialog dialog(this);
        dialog.setWindowTitle(tr("Add Input Locale"));
        dialog.setFixedSize(330, 330);
        auto* search = new QLineEdit(&dialog);
        search->setGeometry(11, 11, 308, 21);
        search->setPlaceholderText(tr("Search"));
        search->setAccessibleName(tr("Search"));
        auto* list = new QListWidget(&dialog);
        list->setGeometry(11, 40, 308, 246);
        for (auto const& layout : m_known)
            (new QListWidgetItem(layout.name, list))->setData(Qt::UserRole, layout.id);
        auto* ok = Button(&dialog, tr("OK"), 163, 296);
        ok->setDefault(true);
        ok->setEnabled(false);
        auto* cancel = Button(&dialog, tr("Cancel"), 244, 296);
        connect(search, &QLineEdit::textChanged, list, [list](QString const& text) {
            for (int i = 0; i < list->count(); ++i)
                list->item(i)->setHidden(!list->item(i)->text().contains(text, Qt::CaseInsensitive));
        });
        connect(list, &QListWidget::itemSelectionChanged, ok, [list, ok] { ok->setEnabled(!list->selectedItems().isEmpty()); });
        connect(list, &QListWidget::itemActivated, &dialog, &QDialog::accept);
        connect(ok, &QPushButton::clicked, &dialog, &QDialog::accept);
        connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
        // The X keyboard extension can switch between four at most.
        if (m_list->count() >= 4 || dialog.exec() != QDialog::Accepted || list->selectedItems().isEmpty())
            return;
        AddItem(list->selectedItems().first()->data(Qt::UserRole).toString());
        if (m_list->count() > 1 && m_switch->currentIndex() == 0)
            m_switch->setCurrentIndex(1);
        Update();
        Q_EMIT Modified();
    }

    QList<Layout> const m_known;
    QListWidget* m_list;
    QPushButton* m_remove;
    QPushButton* m_first;
    QComboBox* m_switch;
    QStringList m_otherOptions;
    bool m_wasEmpty { false };
};

}

void ShowKeyboard()
{
    UseLetters(Letters::Old);
    auto* window = new SettingsWindow(SpeedTab::tr("Keyboard Properties"));
    window->setAttribute(Qt::WA_DeleteOnClose);
    window->setFixedSize(398, 423);
    window->AddTab(new SpeedTab, SpeedTab::tr("Speed"), QStringLiteral("speed"));
    window->AddTab(new LayoutsTab, SpeedTab::tr("Input Locales"), QStringLiteral("locales"));
    window->show();
}

}

#include "Keyboard.moc"
