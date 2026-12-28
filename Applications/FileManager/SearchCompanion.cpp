// SPDX-License-Identifier: BSD-2-Clause
#include "SearchCompanion.h"

#include "Figure.h"
#include "ShellStyle.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreShell/Places.h>
#include <LibVitreTheme/StylePainter.h>

#include <QAbstractButton>
#include <QCheckBox>
#include <QComboBox>
#include <QDateEdit>
#include <QDesktopServices>
#include <QDir>
#include <QEvent>
#include <QFileDialog>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPainterPath>
#include <QProgressBar>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollBar>
#include <QSpinBox>
#include <QStandardPaths>
#include <QUrl>
#include <QUrlQuery>

namespace Vitre {

// Measured from the original
static constexpr int s_title = 24;
static constexpr int s_wide = 160;   // of the content
static constexpr int s_margin = 15;  // around it
static constexpr int s_foot = 85;    // below the balloon, with the dog

static ConfigFile Settings() { return ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}); }
static bool HasSkin() { return ThemeWatcher::Instance().Current().GetSkin(); }

// Of the balloon
static QColor Inside()
{
    if (!HasSkin())
        return ToQColor(ThemeWatcher::Instance().Current()[ColorRole::ButtonFace]);
    return qstrcmp(ShellStyle::Current().directory, "Blue") == 0 ? QColor(0xd6dff7) : QColor(0xf4f4ee);
}

namespace {

class CompanionLink final : public QAbstractButton {
public:
    CompanionLink(QIcon const& icon, QString const& text, QWidget* parent)
        : QAbstractButton(parent)
    {
        setIcon(icon);
        setText(text);
        setCursor(Qt::PointingHandCursor);
        setAttribute(Qt::WA_Hover);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        icon().paint(&painter, 0, 0, 16, 16);
        auto used = font();
        used.setUnderline(underMouse() || hasFocus());
        painter.setFont(used);
        painter.setPen(HasSkin() ? QColor(Qt::black) : palette().color(QPalette::WindowText));
        painter.drawText(rect().adjusted(20, 1, 0, 0), Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, text());
    }
};

class TitleClose final : public QAbstractButton {
public:
    explicit TitleClose(QWidget* parent)
        : QAbstractButton(parent)
    {
        setFixedSize(16, 15);
        setFocusPolicy(Qt::NoFocus);
        setAttribute(Qt::WA_Hover);
        setToolTip(QObject::tr("Close"));
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        QtCanvas canvas(painter);
        auto const& theme = ThemeWatcher::Instance().Current();
        if (underMouse()) {
            if (auto const* skin = theme.GetSkin(); !skin || !skin->Draw(canvas, FromQRect(rect()), "toolbar.button", isDown() ? 2 : 1))
                StylePainter::DrawFrame(canvas, FromQRect(rect()), theme, isDown() ? FrameStyle::SunkenPanel : FrameStyle::RaisedPanel);
        }
        painter.setPen(ToQColor(theme[ColorRole::ButtonText]));
        for (int i = 0; i < 7; ++i) {
            painter.drawLine(4 + i, 4 + i, 5 + i, 4 + i);
            painter.drawLine(10 - i, 4 + i, 11 - i, 4 + i);
        }
    }
};

}

// "When was it modified?", with what opens below it
class SearchCompanion::Section final : public QAbstractButton {
public:
    Section(QString const& text, bool isOpen, QWidget* parent)
        : QAbstractButton(parent)
        , m_isOpen(isOpen)
    {
        setText(text);
        setCursor(Qt::PointingHandCursor);
        setAttribute(Qt::WA_Hover);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        auto bold = font();
        bold.setBold(true);
        painter.setFont(bold);
        painter.setPen(HasSkin() ? QColor(Qt::black) : palette().color(QPalette::WindowText));
        painter.drawText(rect().adjusted(1, 0, -24, 0), Qt::AlignLeft | Qt::AlignVCenter | Qt::TextWordWrap, text());
        QRect const arrow(width() - 21, (height() - 23) / 2, 21, 23);
        QtCanvas canvas(painter);
        auto const* skin = ThemeWatcher::Instance().Current().GetSkin();
        if (skin && skin->Draw(canvas, FromQRect(arrow), m_isOpen ? "explorerbar.normalgroupcollapse" : "explorerbar.normalgroupexpand", underMouse() ? 1 : 0))
            return;
        painter.drawText(arrow, Qt::AlignCenter, m_isOpen ? QStringLiteral("\u2227") : QStringLiteral("\u2228"));
    }

private:
    bool m_isOpen;
};

SearchCompanion::SearchCompanion(QWidget* parent)
    : QWidget(parent)
    , m_figure(new Figure(this))
    , m_area(new QScrollArea(this))
{
    setMinimumWidth(204);
    auto* close = new TitleClose(this);
    close->setObjectName(QStringLiteral("close"));
    connect(close, &QAbstractButton::clicked, this, &SearchCompanion::Closed);
    m_area->setFrameStyle(QFrame::NoFrame);
    m_area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_foot = new QWidget(this);
    connect(m_figure, &Figure::Clicked, this, [this] {
        if (m_page == Page::Rang || m_page == Page::Running)
            return;
        m_before = m_page;
        m_figure->Play(m_figure->Has(QStringLiteral("ClickedOn")) ? QStringLiteral("ClickedOn") : QStringLiteral("Acknowledge"));
        Show(Page::Rang);
    });
    LoadFigure();
    connect(&ThemeWatcher::Instance(), &ThemeWatcher::Changed, this, &SearchCompanion::Build);
    Build();
}

void SearchCompanion::LoadFigure()
{
    auto const settings = Settings();
    auto const wanted = QString::fromStdString(settings.Get("Search", "Character").value_or("Rover"));
    bool const isWanted = settings.GetBool("Search", "ShowCharacter").value_or(true);
    if (!isWanted || !(m_figure->Load(wanted) || m_figure->Load(Figure::Names().value(0)))) {
        m_figure->hide();
        return;
    }
    m_figure->show();
    m_figure->Play(QStringLiteral("Show"));
}

void SearchCompanion::Begin(QString const& directory)
{
    m_directory = directory;
    m_form = {};
    m_form.place = directory;
    Show(Page::Home);
    if (!m_figure->isHidden())
        m_figure->Play(QStringLiteral("Show"));
}

void SearchCompanion::Show(Page page)
{
    m_page = page;
    if (page == Page::Media || page == Page::Documents || page == Page::Everything)
        m_formPage = page;
    Build();
}

int SearchCompanion::BubbleBottom() const { return height() - (m_figure->isHidden() ? 8 : std::max(s_foot, m_figure->height() + 5)); }

void SearchCompanion::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    auto const& theme = ThemeWatcher::Instance().Current();
    painter.fillRect(0, 0, width(), s_title, palette().color(QPalette::Window));
    painter.setPen(palette().color(QPalette::WindowText));
    painter.drawText(QRect(6, 0, width() - 30, s_title - 1), Qt::AlignLeft | Qt::AlignVCenter, tr("Search Companion"));
    QRect const all(0, s_title, width(), height() - s_title);
    if (HasSkin()) {
        auto const& style = ShellStyle::Current();
        QLinearGradient sky(all.topLeft(), all.bottomLeft());
        bool const isBlue = qstrcmp(style.directory, "Blue") == 0;
        sky.setColorAt(0, isBlue ? QColor(0x8ba9e5) : style.paneTop);
        sky.setColorAt(1, isBlue ? QColor(0x6487dc) : style.paneBottom);
        painter.fillRect(all, sky);
    } else {
        painter.fillRect(all, ToQColor(theme[ColorRole::Window]));
    }
    auto const inside = Inside();
    auto const edge = HasSkin() ? QColor(Qt::white) : ToQColor(theme[ColorRole::ButtonShadow]);
    painter.setRenderHint(QPainter::Antialiasing);
    QPainterPath bubble;
    bubble.addRoundedRect(QRectF(m_bubble).adjusted(0.5, 0.5, -0.5, -0.5), 8, 8);
    painter.setPen(edge);
    painter.setBrush(inside);
    painter.drawPath(bubble);
    if (!m_figure->isHidden()) {
        // The tail, to whoever says all of that
        double const y = m_bubble.bottom() + 0.5;
        QPainterPath tail;
        tail.moveTo(m_bubble.x() + 13.5, y);
        tail.lineTo(m_bubble.x() + 29.5, y + 18);
        tail.lineTo(m_bubble.x() + 24.5, y);
        painter.drawPath(tail);
        painter.fillRect(QRectF(m_bubble.x() + 14.5, y - 1, 9.5, 1.6), inside);
    }
}

void SearchCompanion::changeEvent(QEvent* event)
{
    if (event->type() == QEvent::FontChange)
        Build();
    QWidget::changeEvent(event);
}

void SearchCompanion::resizeEvent(QResizeEvent*) { Arrange(); }

void SearchCompanion::Arrange()
{
    if (auto* close = findChild<QAbstractButton*>(QStringLiteral("close")))
        close->move(width() - 21, 4);
    m_figure->move(38, height() - m_figure->height());
    int const bottom = BubbleBottom();
    int const wanted = 14 + m_y + m_footHeight + 8;
    int const top = std::max(s_title + 5, bottom - wanted);
    m_bubble = QRect(5, top, 189, bottom - top);
    int const foot = m_footHeight;
    m_area->setGeometry(m_bubble.x() + s_margin - 1, top + 12, 189 - s_margin - 3, std::max(20, m_bubble.height() - 14 - foot - 4));
    m_foot->setGeometry(m_bubble.x() + 4, bottom - foot - 4, 181, foot);
    if (m_inside) {
        bool const scrolls = m_y > m_area->height();
        m_inside->resize(m_area->width() - (scrolls ? 18 : 0), m_y);
        // Fields end where the bar begins.
        for (auto* child : m_inside->findChildren<QWidget*>(Qt::FindDirectChildrenOnly)) {
            if (child->property("vitreWide").toBool())
                child->setFixedWidth((scrolls ? s_wide - 18 : s_wide) - child->x());
        }
    }
    update();
}

// ---- What pages are made of

void SearchCompanion::Put(QWidget* widget, int height, int gap, int indent)
{
    widget->setParent(m_inside);
    widget->setGeometry(1 + indent, m_y, s_wide - indent, height);
    widget->setProperty("vitreWide", true);
    widget->show();
    m_y += height + gap;
}

QLabel* SearchCompanion::AddText(QString const& text, bool isBold, int gap)
{
    auto* label = new QLabel(text, m_inside);
    label->setWordWrap(true);
    label->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    if (isBold) {
        auto bold = label->font();
        bold.setBold(true);
        label->setFont(bold);
    }
    if (HasSkin()) {
        auto colors = label->palette();
        colors.setColor(QPalette::WindowText, Qt::black);
        label->setPalette(colors);
    }
    Put(label, QFontMetrics(label->font()).boundingRect(QRect(0, 0, s_wide, 1000), Qt::TextWordWrap, text).height(), gap);
    return label;
}

void SearchCompanion::AddLink(char const* icon, QString const& text, std::function<void()> action, char const* fallback)
{
    auto* link = new CompanionLink(QIcon::fromTheme(QLatin1String(icon), QIcon::fromTheme(QLatin1String(fallback))), text, m_inside);
    connect(link, &QAbstractButton::clicked, this, action);
    Put(link, std::max(16, link->fontMetrics().boundingRect(QRect(0, 0, s_wide - 20, 1000), Qt::TextWordWrap, text).height() + 1), 5);
}

QLineEdit* SearchCompanion::AddField(QString const& label, QString const& text)
{
    auto* title = AddText(label, false, 1);
    auto* field = new QLineEdit(text);
    title->setBuddy(field);
    field->setAccessibleName(QString(label).remove(QLatin1Char('&')));
    Put(field, 20, 7);
    connect(field, &QLineEdit::returnPressed, this, [this] { Search(); });
    return field;
}

QRadioButton* SearchCompanion::AddChoice(QString const& text, QWidget* group)
{
    auto* choice = new QRadioButton(text);
    // Buttons of one question belong to one parent.
    choice->setParent(group);
    choice->setGeometry(0, group->property("vitreY").toInt(), s_wide - 4, 16);
    group->setProperty("vitreY", group->property("vitreY").toInt() + 16);
    if (HasSkin()) {
        auto colors = choice->palette();
        colors.setColor(QPalette::WindowText, Qt::black);
        choice->setPalette(colors);
    }
    // As there, the chosen one is bold.
    connect(choice, &QRadioButton::toggled, choice, [choice](bool is) {
        auto used = choice->font();
        used.setBold(is);
        choice->setFont(used);
    });
    return choice;
}

QCheckBox* SearchCompanion::AddCheck(QString const& text, bool isOn)
{
    auto* box = new QCheckBox(text);
    box->setChecked(isOn);
    Put(box, 16, 1);
    return box;
}

QComboBox* SearchCompanion::AddPlaces()
{
    auto* title = AddText(tr("&Look in:"), false, 1);
    auto* list = new QComboBox;
    title->setBuddy(list);
    QStringList places { m_form.place, QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation), QStandardPaths::writableLocation(QStandardPaths::DesktopLocation), ComputerPlace, QDir::homePath() };
    for (auto const& volume : Volumes())
        places << volume.path;
    places.removeDuplicates();
    places.removeAll(QString());
    for (auto const& place : places)
        list->addItem(IconOfPlace(place), NameOfPlace(place), place);
    list->addItem(tr("Browse..."));
    list->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    Put(list, 22, 8);
    connect(list, &QComboBox::activated, this, [this, list](int index) {
        if (index == list->count() - 1) {
            auto const chosen = QFileDialog::getExistingDirectory(this, tr("Browse For Folder"), QDir::homePath());
            if (!chosen.isEmpty())
                list->insertItem(0, IconOfPlace(chosen), NameOfPlace(chosen), chosen);
            list->setCurrentIndex(0);
        }
        m_form.place = list->currentData().toString();
    });
    return list;
}

void SearchCompanion::AddWhen(QWidget* group)
{
    int number = 0;
    for (auto const& text : { tr("Don't remember"), tr("Within the last week"), tr("Past month"), tr("Within the past year"), tr("Specify dates") }) {
        // The page for documents hasn't the last one.
        if (number == 4 && m_page != Page::Everything)
            break;
        auto* choice = AddChoice(text, group);
        choice->setChecked(m_form.when == number);
        connect(choice, &QRadioButton::toggled, this, [this, number, group](bool is) {
            if (!is)
                return;
            m_form.when = number;
            for (auto* field : group->findChildren<QWidget*>(QStringLiteral("date")))
                field->setEnabled(number == 4);
        });
        ++number;
    }
    if (m_page != Page::Everything)
        return;
    int y = group->property("vitreY").toInt() + 2;
    auto* which = new QComboBox(group);
    which->setObjectName(QStringLiteral("date"));
    which->addItems({ tr("Modified Date"), tr("Created Date"), tr("Accessed Date") });
    which->setCurrentIndex(m_form.date);
    which->setGeometry(16, y, 113, 21);
    connect(which, &QComboBox::activated, this, [this](int index) { m_form.date = index; });
    if (!m_form.from.isValid())
        m_form.from = m_form.to = QDate::currentDate();
    for (bool const isFrom : { true, false }) {
        y += 24;
        auto* label = new QLabel(isFrom ? tr("from") : tr("to"), group);
        label->setGeometry(16, y, 32, 20);
        auto* date = new QDateEdit(isFrom ? m_form.from : m_form.to, group);
        date->setObjectName(QStringLiteral("date"));
        date->setCalendarPopup(true);
        date->setDisplayFormat(QLocale().dateFormat(QLocale::ShortFormat));
        date->setGeometry(49, y, 90, 20);
        date->setAccessibleName(label->text());
        connect(date, &QDateEdit::dateChanged, this, [this, isFrom](QDate const& day) { (isFrom ? m_form.from : m_form.to) = day; });
    }
    group->setProperty("vitreY", y + 24);
    for (auto* field : group->findChildren<QWidget*>(QStringLiteral("date")))
        field->setEnabled(m_form.when == 4);
}

void SearchCompanion::AddHowLarge(QWidget* group)
{
    int number = 0;
    for (auto const& text : { tr("Don't remember"), tr("Small (less than 100 KB)"), tr("Medium (less than 1 MB)"), tr("Large (more than 1 MB)"), tr("Specify size (in KB)") }) {
        auto* choice = AddChoice(text, group);
        choice->setChecked(m_form.size == number);
        connect(choice, &QRadioButton::toggled, this, [this, number, group](bool is) {
            if (!is)
                return;
            m_form.size = number;
            for (auto* field : group->findChildren<QWidget*>(QStringLiteral("size")))
                field->setEnabled(number == 4);
        });
        ++number;
    }
    int const y = group->property("vitreY").toInt() + 2;
    auto* how = new QComboBox(group);
    how->setObjectName(QStringLiteral("size"));
    how->addItems({ tr("at least"), tr("at most") });
    how->setCurrentIndex(m_form.comparison);
    how->setGeometry(16, y, 65, 21);
    connect(how, &QComboBox::activated, this, [this](int index) { m_form.comparison = index; });
    auto* size = new QSpinBox(group);
    size->setObjectName(QStringLiteral("size"));
    size->setRange(0, 2000000000);
    size->setValue(m_form.kilobytes);
    size->setGeometry(84, y, 57, 21);
    size->setAccessibleName(tr("Size in KB"));
    connect(size, &QSpinBox::valueChanged, this, [this](int value) { m_form.kilobytes = value; });
    group->setProperty("vitreY", y + 24);
    for (auto* field : { static_cast<QWidget*>(how), static_cast<QWidget*>(size) })
        field->setEnabled(m_form.size == 4);
}

void SearchCompanion::AddMore()
{
    auto* title = AddText(tr("&Type of file:"), false, 1);
    auto* type = new QComboBox;
    title->setBuddy(type);
    for (auto const& [text, endings] : { std::pair { tr("(All Files and Folders)"), "" }, { tr("Text Document"), ".txt" }, { tr("Rich Text Document"), ".rtf .doc .docx .odt" }, { tr("PDF Document"), ".pdf" }, { tr("HTML Document"), ".html .htm" }, { tr("Compressed Folder"), ".zip .tar .gz .7z .rar .xz .zst" }, { tr("Application"), ".exe .msi .appimage" }, { tr("Script"), ".sh .py .bat .pl" } })
        type->addItem(text, QLatin1String(endings));
    type->setCurrentIndex(std::max(0, type->findData(m_form.type)));
    Put(type, 21, 5);
    connect(type, &QComboBox::activated, this, [this, type] { m_form.type = type->currentData().toString(); });
    for (auto const& [text, value] : { std::pair { tr("Search s&ystem folders"), &m_form.system }, { tr("Search hidden files and folders"), &m_form.hidden }, { tr("Search s&ubfolders"), &m_form.below }, { tr("&Case sensitive"), &m_form.isCaseSensitive } })
        connect(AddCheck(text, *value), &QCheckBox::toggled, this, [value](bool is) { *value = is; });
}

void SearchCompanion::AddButtons(std::initializer_list<std::pair<QString, std::function<void()>>> buttons)
{
    m_footHeight = 34;
    int x = 181 - 9;
    // From the right, and the last one is the usual one.
    for (auto it = std::rbegin(buttons); it != std::rend(buttons); ++it) {
        auto* button = new QPushButton(it->first, m_foot);
        button->setGeometry(x - 73, 5, 73, 22);
        button->setDefault(it == std::rbegin(buttons));
        button->show();
        connect(button, &QPushButton::clicked, this, it->second);
        x -= 80;
    }
}

// ---- The pages

void SearchCompanion::Build()
{
    // One of the buttons may have asked for it.
    if (m_inside)
        m_inside->deleteLater();
    for (auto* old : m_foot->findChildren<QPushButton*>()) {
        old->hide();
        old->deleteLater();
    }
    m_title = m_where = nullptr;
    m_area->takeWidget();
    m_inside = new QWidget;
    auto colors = palette();
    colors.setColor(QPalette::Window, Inside());
    m_inside->setPalette(colors);
    m_area->setPalette(colors);
    m_foot->setPalette(colors);
    m_y = 0;
    m_footHeight = 0;
    auto const go = [this](Page page) { return [this, page] { Show(page); }; };
    static constexpr char const* arrow = "task-arrow";
    static constexpr char const* forward = "go-next";
    auto const back = [this](Page page) { return std::pair { tr("&Back"), std::function<void()>([this, page] { Show(page); }) }; };
    auto const search = std::pair { tr("Sea&rch"), std::function<void()>([this] { Search(); }) };
    auto const group = [this] {
        auto* widget = new QWidget;
        widget->setProperty("vitreY", 0);
        return widget;
    };
    auto const close = [this](QWidget* widget) { Put(widget, widget->property("vitreY").toInt(), 6); };
    auto const name = [this](QString const& label) { connect(AddField(label, m_form.name), &QLineEdit::textChanged, this, [this](QString const& text) { m_form.name = text; }); };

    switch (m_page) {
    case Page::Home:
        AddText(tr("What do you want to search for?"), true, 8);
        AddLink(arrow, tr("Pictures, music, or video"), go(Page::Media), forward);
        AddLink(arrow, tr("Documents (word processing, spreadsheet, etc.)"), go(Page::Documents), forward);
        AddLink(arrow, tr("All files and folders"), go(Page::Everything), forward);
        m_y += 4;
        AddText(tr("You may also want to..."), false, 7);
        AddLink("search-internet", tr("Search the Internet"), go(Page::Internet), "internet-web-browser");
        AddLink("search-advanced", tr("Change preferences"), go(Page::Preferences), "document-properties");
        if (!Figure::Names().isEmpty()) {
            bool const isThere = !m_figure->isHidden();
            AddLink("search-character", isThere ? tr("Turn off animated character") : tr("Turn on animated character"), [this, isThere] {
                auto settings = Settings();
                settings.Set("Search", "ShowCharacter", isThere ? "false" : "true");
                settings.Save(XdgPaths::SettingsFile());
                auto const change = [this] {
                    LoadFigure();
                    Build();
                };
                isThere ? m_figure->Play(m_figure->Has(QStringLiteral("HideQuick")) ? QStringLiteral("HideQuick") : QStringLiteral("Hide"), false, change) : change();
            }, "computer");
        }
        break;
    case Page::Media:
        AddText(tr("Search for all files of a certain type, or search by type and name."), true, 4);
        for (auto const& [text, value] : { std::pair { tr("&Pictures and Photos"), &m_form.pictures }, { tr("M&usic"), &m_form.music }, { tr("Vide&o"), &m_form.videos } })
            connect(AddCheck(text, *value), &QCheckBox::toggled, this, [value](bool is) { *value = is; });
        m_y += 4;
        name(tr("All or part of the f&ile name:"));
        AddText(tr("You may also want to..."), false, 7);
        AddLink("search-advanced", tr("Use advanced search options"), go(Page::Everything), "document-properties");
        AddButtons({ back(Page::Home), search });
        break;
    case Page::Documents: {
        AddText(tr("Search by any or all of the criteria below."), true, 3);
        AddText(tr("Last time it was modified:"), false, 2);
        auto* when = group();
        AddWhen(when);
        close(when);
        name(tr("All or part of the d&ocument name:"));
        AddText(tr("You may also want to..."), false, 7);
        AddLink("search-advanced", tr("Use advanced search options"), go(Page::Everything), "document-properties");
        AddButtons({ back(Page::Home), search });
        break;
    }
    case Page::Everything: {
        AddText(tr("Search by any or all of the criteria below."), true, 8);
        name(tr("All or part &of the file name:"));
        connect(AddField(tr("A &word or phrase in the file:"), m_form.text), &QLineEdit::textChanged, this, [this](QString const& text) { m_form.text = text; });
        AddPlaces();
        for (auto const& [text, isOpen, add] : { std::tuple { tr("When was it modified?"), &m_form.opensWhen, 0 }, { tr("What size is it?"), &m_form.opensSize, 1 }, { tr("More advanced options"), &m_form.opensMore, 2 } }) {
            auto* section = new Section(text, *isOpen, m_inside);
            auto bold = section->font();
            bold.setBold(true);
            Put(section, std::max(24, QFontMetrics(bold).boundingRect(QRect(0, 0, s_wide - 26, 100), Qt::TextWordWrap, text).height()), 2);
            connect(section, &QAbstractButton::clicked, this, [this, isOpen] {
                *isOpen = !*isOpen;
                int const before = m_area->verticalScrollBar()->value();
                Build();
                m_area->verticalScrollBar()->setValue(before);
            });
            if (!*isOpen)
                continue;
            if (add == 2) {
                AddMore();
                continue;
            }
            auto* choices = group();
            add == 0 ? AddWhen(choices) : AddHowLarge(choices);
            close(choices);
        }
        AddButtons({ back(Page::Home), search });
        break;
    }
    case Page::Internet: {
        AddText(tr("What are you looking for?"), true, 6);
        auto* field = AddField(tr("Type your question below. For best results, use complete sentences."));
        disconnect(field, &QLineEdit::returnPressed, nullptr, nullptr);
        auto const ask = [field] {
            if (field->text().trimmed().isEmpty())
                return;
            QUrl url(QStringLiteral("https://www.google.com/search"));
            QUrlQuery query;
            query.addQueryItem(QStringLiteral("q"), QString::fromLatin1(QUrl::toPercentEncoding(field->text().trimmed())));
            url.setQuery(query);
            QDesktopServices::openUrl(url);
        };
        connect(field, &QLineEdit::returnPressed, this, ask);
        AddText(tr("The answer opens in your browser."), false, 6);
        AddButtons({ back(Page::Home), { tr("Sea&rch"), ask } });
        break;
    }
    case Page::Preferences: {
        AddText(tr("How do you want to use Search Companion?"), true, 8);
        if (!Figure::Names().isEmpty()) {
            if (!m_figure->isHidden())
                AddLink(arrow, tr("With a different character"), go(Page::Characters), forward);
            AddLink(arrow, m_figure->isHidden() ? tr("With an animated screen character") : tr("Without an animated screen character"), [this] {
                auto settings = Settings();
                settings.Set("Search", "ShowCharacter", m_figure->isHidden() ? "true" : "false");
                settings.Save(XdgPaths::SettingsFile());
                LoadFigure();
                Build();
            }, forward);
        }
        bool const usesIndex = Settings().GetBool("Search", "Index").value_or(true);
        AddLink(arrow, usesIndex ? tr("Without Indexing Service") : tr("With Indexing Service (for faster local searches)"), [this, usesIndex] {
            auto settings = Settings();
            settings.Set("Search", "Index", usesIndex ? "false" : "true");
            settings.Save(XdgPaths::SettingsFile());
            Build();
        }, forward);
        AddButtons({ back(Page::Home) });
        break;
    }
    case Page::Rang:
        AddText(tr("You rang?"), true, 7);
        AddText(tr("What would you like to do?"), false, 6);
        if (Figure::Names().size() > 1)
            AddLink(arrow, tr("Choose a different animated character"), go(Page::Characters), forward);
        AddLink(arrow, tr("Turn off the animated character"), [this] {
            auto settings = Settings();
            settings.Set("Search", "ShowCharacter", "false");
            settings.Save(XdgPaths::SettingsFile());
            m_figure->Play(m_figure->Has(QStringLiteral("HideQuick")) ? QStringLiteral("HideQuick") : QStringLiteral("Hide"), false, [this] {
                LoadFigure();
                Show(m_before == Page::Rang ? Page::Home : m_before);
            });
        }, forward);
        AddLink(arrow, tr("Do a trick"), [this] { m_figure->DoTrick(); }, forward);
        AddButtons({ back(m_before == Page::Rang ? Page::Home : m_before) });
        break;
    case Page::Characters: {
        AddText(tr("Which character would you like to use?"), true, 6);
        auto const names = Figure::Names();
        auto* stage = new QFrame;
        stage->setFrameStyle(int(QFrame::Box) | int(QFrame::Plain));
        auto colors = stage->palette();
        colors.setColor(QPalette::Window, palette().color(QPalette::Base));
        colors.setColor(QPalette::WindowText, QColor(0x7f9db9));
        stage->setPalette(colors);
        stage->setAutoFillBackground(true);
        Put(stage, 250, 4);
        auto* title = new QLabel(stage);
        title->setAlignment(Qt::AlignCenter);
        title->setGeometry(10, 10, 140, 26);
        QFont large(QStringLiteral("Verdana"));
        large.setPixelSize(17);
        large.setBold(true);
        title->setFont(large);
        auto band = title->palette();
        band.setColor(QPalette::Window, palette().color(QPalette::Highlight));
        band.setColor(QPalette::WindowText, palette().color(QPalette::HighlightedText));
        title->setPalette(band);
        title->setAutoFillBackground(true);
        auto* shown = new Figure(stage);
        auto* text = new QLabel(stage);
        text->setWordWrap(true);
        text->setAlignment(Qt::AlignLeft | Qt::AlignTop);
        text->setGeometry(10, 200, 140, 48);
        auto const choose = [names, shown, title, text](int by) {
            int const now = std::max(0, int(names.indexOf(shown->Name())));
            shown->Load(names[(now + by + names.size()) % names.size()]);
            shown->move((160 - shown->width()) / 2, 46 + (120 - shown->height()) / 2);
            shown->Play(QStringLiteral("Greet"));
            title->setText(shown->Name());
            text->setText(Figure::Description(shown->Name()));
        };
        shown->Load(m_figure->isHidden() ? names.value(0) : m_figure->Name());
        for (int const by : { -1, 1 }) {
            auto* button = new QPushButton(by < 0 ? tr("Bac&k") : tr("&Next"), stage);
            button->setGeometry(by < 0 ? 12 : 82, 171, 66, 22);
            connect(button, &QPushButton::clicked, stage, [choose, by] { choose(by); });
        }
        if (!names.isEmpty())
            choose(0);
        AddButtons({ { tr("OK"), [this, shown] {
                         auto settings = Settings();
                         settings.Set("Search", "Character", shown->Name().toStdString());
                         settings.Set("Search", "ShowCharacter", "true");
                         settings.Save(XdgPaths::SettingsFile());
                         LoadFigure();
                         Show(Page::Home);
                     } },
            { tr("Cancel"), go(Page::Home) } });
        break;
    }
    case Page::Running:
        BuildRunning();
        AddButtons({ { tr("S&top"), [this] { Q_EMIT StopWanted(); } } });
        break;
    case Page::Done:
        AddText(m_found == 1 ? tr("There was one file found. Is it what you wanted?") : m_found > 0 ? tr("There were %1 files found. Did you find what you wanted?").arg(m_found) : tr("There were no files found. Do you want to quit searching?"), true, 7);
        AddLink(arrow, m_found > 0 ? tr("Yes, finished searching") : tr("Yes, quit searching"), [this] { Q_EMIT Closed(); }, forward);
        m_y += 3;
        AddText(tr("No, refine this search and..."), false, 6);
        AddLink(arrow, tr("Change file name or keywords"), go(m_formPage), forward);
        if (m_form.place != ComputerPlace)
            AddLink(arrow, tr("Look in more locations"), [this] {
                m_form.place = ComputerPlace;
                Search();
            }, forward);
        if (!m_form.hidden)
            AddLink(arrow, tr("Include hidden and system files"), [this] {
                m_form.hidden = m_form.system = true;
                Search();
            }, forward);
        m_y += 3;
        AddText(tr("You may also want to..."), false, 6);
        AddLink("search", tr("Start a new search"), [this] {
            auto const place = m_form.place;
            m_form = {};
            m_form.place = place;
            Show(Page::Home);
        }, "system-search");
        AddButtons({ back(m_formPage) });
        break;
    }
    m_area->setWidget(m_inside);
    m_inside->show();
    if (auto* field = m_inside->findChild<QLineEdit*>(); field && isVisible() && m_page != Page::Characters)
        field->setFocus();
    Arrange();
}

static QString NamesOf(QStringList const& directories)
{
    return directories.contains(QStringLiteral("/")) ? NameOfPlace(ComputerPlace) : NameOfPlace(directories.value(0));
}

void SearchCompanion::BuildRunning()
{
    m_title = AddText(m_found > 0 ? tr("Searching for files...  Found %1 so far.").arg(m_found) : tr("Searching for files..."), true, 0);
    // It may get a second line.
    m_title->setFixedHeight(2 * m_title->fontMetrics().height());
    m_y = m_title->geometry().top() + m_title->height() + 6;
    auto const add = [this](QString const& text) {
        auto* label = AddText(text, false, 3);
        label->move(11, label->y());
        label->setFixedWidth(s_wide - 11);
        int const height = label->fontMetrics().boundingRect(QRect(0, 0, s_wide - 11, 1000), Qt::TextWordWrap, text).height();
        label->setFixedHeight(height);
        m_y = label->y() + height + 3;
        return label;
    };
    if (!m_last.text.isEmpty())
        add(tr("- Limited to files containing the words \"%1\".").arg(m_last.text));
    add(tr("- Looking in %1%2.").arg(NamesOf(m_last.directories), m_last.withFoldersBelow ? tr(" and in subfolders") : QString()));
    if (m_form.when > 0 && m_form.when < 4)
        add(m_form.when == 1 ? tr("- Only displaying those modified within the last week.") : m_form.when == 2 ? tr("- Only displaying those modified within the past month.") : tr("- Only displaying those modified within the past year."));
    add(m_last.withHidden ? tr("- Looking in hidden files and folders.") : tr("- Not looking in hidden files and folders."));
    m_where = add(tr("- %1").arg(tr("Searching %1").arg(m_lookingIn)));
    m_where->setFixedHeight(3 * m_where->fontMetrics().height());
    m_y = m_where->y() + m_where->height() + 7;
    auto* bar = new QProgressBar;
    bar->setRange(0, 0);
    bar->setTextVisible(false);
    Put(bar, 13, 6, 10);
}

void SearchCompanion::SetLookingIn(QString const& directory)
{
    m_lookingIn = directory;
    if (m_where)
        m_where->setText(tr("- %1").arg(tr("Searching %1").arg(QString(directory).replace(QLatin1Char('/'), QStringLiteral("/\u200b")))));
}

void SearchCompanion::SetProgress(int found, bool isRunning)
{
    m_found = found;
    if (m_page != Page::Running)
        return;
    if (isRunning) {
        if (m_title && found > 0)
            m_title->setText(tr("Searching for files...  Found %1 so far.").arg(found));
        return;
    }
    if (!m_figure->isHidden())
        m_figure->Play(found > 0 ? QStringLiteral("CharacterSucceeds") : QStringLiteral("Embarrassed"));
    Show(Page::Done);
}

void SearchCompanion::Search()
{
    SearchCriteria wanted;
    wanted.name = m_form.name.trimmed();
    auto const place = m_form.place.startsWith(QLatin1Char('/')) ? m_form.place : m_form.place == ComputerPlace ? QStringLiteral("/") : QDir::homePath();
    wanted.directories << place;
    auto const add = [&](char const* endings) { wanted.endings << QString::fromLatin1(endings).split(QLatin1Char(' ')); };
    auto const now = QDateTime::currentDateTime();
    auto const setWhen = [&] {
        if (m_form.when == 1)
            wanted.from = now.addDays(-7);
        else if (m_form.when == 2)
            wanted.from = now.addMonths(-1);
        else if (m_form.when == 3)
            wanted.from = now.addYears(-1);
    };
    if (m_formPage == Page::Media) {
        bool const isAny = m_form.pictures || m_form.music || m_form.videos;
        if (m_form.pictures || !isAny)
            add(".jpg .jpeg .png .gif .bmp .webp .tif .tiff .svg .ico .heic .avif .xcf .psd .ppm .tga");
        if (m_form.music || !isAny)
            add(".mp3 .flac .ogg .oga .opus .wav .wma .m4a .aac .mid .midi .aif .aiff .m3u .mod .xm");
        if (m_form.videos || !isAny)
            add(".mp4 .mkv .webm .avi .mov .wmv .mpg .mpeg .m4v .ogv .flv .3gp");
    } else if (m_formPage == Page::Documents) {
        add(".txt .rtf .doc .docx .odt .pdf .xls .xlsx .ods .csv .ppt .pptx .odp .html .htm .md .tex .epub .wps .abw");
        setWhen();
    } else {
        wanted.text = m_form.text;
        if (!m_form.type.isEmpty())
            wanted.endings = m_form.type.split(QLatin1Char(' '));
        setWhen();
        if (m_form.when == 4) {
            wanted.from = m_form.from.startOfDay();
            wanted.to = m_form.to.endOfDay();
            wanted.date = m_form.date == 1 ? SearchCriteria::Date::Created : m_form.date == 2 ? SearchCriteria::Date::Accessed : SearchCriteria::Date::Modified;
        }
        if (m_form.size == 1)
            wanted.atMost = 100 * 1024;
        else if (m_form.size == 2)
            wanted.atMost = 1024 * 1024;
        else if (m_form.size == 3)
            wanted.atLeast = 1024 * 1024;
        else if (m_form.size == 4)
            (m_form.comparison == 0 ? wanted.atLeast : wanted.atMost) = qint64(m_form.kilobytes) * 1024;
        wanted.isCaseSensitive = m_form.isCaseSensitive;
        wanted.withFoldersBelow = m_form.below;
    }
    wanted.withHidden = m_form.hidden;
    m_last = wanted;
    m_found = 0;
    m_lookingIn = NamesOf(wanted.directories);
    Show(Page::Running);
    if (!m_figure->isHidden())
        m_figure->Play(QStringLiteral("Searching"), true);
    Q_EMIT Wanted(wanted);
}

}
