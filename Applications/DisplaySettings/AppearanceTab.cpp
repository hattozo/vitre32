// SPDX-License-Identifier: BSD-2-Clause
#include "AppearancePreview.h"
#include "Tabs.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreFont/FontSettings.h>
#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/QtTheme.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreQtTheme/WindowPainter.h>

#include <QBoxLayout>
#include <QColorDialog>
#include <QComboBox>
#include <QDir>
#include <QFontComboBox>
#include <QGridLayout>
#include <QInputDialog>
#include <QLabel>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QSpinBox>
#include <QToolButton>

#include <map>
#include <optional>

namespace Vitre {

// The name of a scheme, which is only shown in the language of the user
static constexpr int s_nameRole = Qt::UserRole + 7;

namespace {

// What can be changed one by one.
struct Item {
    char const* name;
    std::optional<ColorRole> color {};
    std::optional<ColorRole> secondColor {};
    std::optional<ColorRole> textColor {};
    std::optional<MetricRole> size {};
    std::optional<FontRole> font {};
};

using C = ColorRole;
using M = MetricRole;
using F = FontRole;
Item const s_items[] = {
    { QT_TRANSLATE_NOOP("Vitre::AppearanceTab", "3D Objects"), C::ButtonFace, {}, C::ButtonText, {}, {} },
    { QT_TRANSLATE_NOOP("Vitre::AppearanceTab", "Active Title Bar"), C::ActiveTitle, C::GradientActiveTitle, C::TitleText, M::CaptionHeight, F::Caption },
    { QT_TRANSLATE_NOOP("Vitre::AppearanceTab", "Active Window Border"), C::ActiveBorder, {}, {}, M::BorderWidth, {} },
    { QT_TRANSLATE_NOOP("Vitre::AppearanceTab", "Application Background"), C::AppWorkSpace, {}, {}, {}, {} },
    { QT_TRANSLATE_NOOP("Vitre::AppearanceTab", "Desktop"), C::Background, {}, {}, {}, {} },
    { QT_TRANSLATE_NOOP("Vitre::AppearanceTab", "Icon"), {}, {}, {}, {}, F::Icon },
    { QT_TRANSLATE_NOOP("Vitre::AppearanceTab", "Inactive Title Bar"), C::InactiveTitle, C::GradientInactiveTitle, C::InactiveTitleText, M::CaptionHeight, F::Caption },
    { QT_TRANSLATE_NOOP("Vitre::AppearanceTab", "Inactive Window Border"), C::InactiveBorder, {}, {}, M::BorderWidth, {} },
    { QT_TRANSLATE_NOOP("Vitre::AppearanceTab", "Menu"), C::Menu, {}, C::MenuText, M::MenuHeight, F::Menu },
    { QT_TRANSLATE_NOOP("Vitre::AppearanceTab", "Message Box"), {}, {}, C::WindowText, {}, F::Message },
    { QT_TRANSLATE_NOOP("Vitre::AppearanceTab", "Scrollbar"), {}, {}, {}, M::ScrollWidth, {} },
    { QT_TRANSLATE_NOOP("Vitre::AppearanceTab", "Selected Items"), C::Hilight, {}, C::HilightText, {}, {} },
    { QT_TRANSLATE_NOOP("Vitre::AppearanceTab", "ToolTip"), C::InfoWindow, {}, C::InfoText, {}, {} },
    { QT_TRANSLATE_NOOP("Vitre::AppearanceTab", "Window"), C::Window, {}, C::WindowText, {}, {} },
};

}

QFont ToQFont(ThemeFont const& wanted)
{
    QFont font(QString::fromStdString(wanted.family));
    font.setPixelSize(wanted.pixels);
    font.setBold(wanted.bold);
    font.setItalic(wanted.italic);
    font.setKerning(LoadFont(FontKind::System).kerning());
    auto const usual = LoadFont(FontKind::System);
    font.setHintingPreference(usual.hintingPreference());
    font.setStyleStrategy(usual.styleStrategy());
    return font;
}

// The preview

AppearancePreview::AppearancePreview()
{
    setFixedSize(364, 195);
    setFrameStyle(int(QFrame::StyledPanel) | int(QFrame::Sunken));
}

void AppearancePreview::Show(Theme const& theme)
{
    m_theme = theme;
    update();
}

void AppearancePreview::ShowOn(QPixmap const& wallpaper)
{
    m_isTheme = true;
    m_wallpaper = wallpaper.isNull() ? QPixmap() : wallpaper.scaled(size(), Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
    update();
}

void AppearancePreview::Add(QRect const& area, char const* item) { m_parts.append({ area, QLatin1String(item) }); }

void AppearancePreview::mousePressEvent(QMouseEvent* event)
{
    for (auto it = m_parts.crbegin(); it != m_parts.crend(); ++it) {
        if (it->first.contains(event->position().toPoint())) {
            Q_EMIT PartClicked(it->second);
            return;
        }
    }
}

void AppearancePreview::paintEvent(QPaintEvent* event)
{
    m_parts.clear();
    {
        QPainter painter(this);
        QtCanvas canvas(painter);
        auto const inner = contentsRect();
        painter.setClipRect(inner);
        auto const& theme = m_theme;
        auto const color = [&](ColorRole role) { return ToQColor(theme[role]); };
        painter.fillRect(inner, color(C::Background));
        if (!m_wallpaper.isNull())
            painter.drawPixmap(inner.topLeft(), m_wallpaper);
        Add(inner, "Desktop");
        auto const title = ToQFont(theme[F::Caption]);
        int const caption = theme[M::CaptionHeight];
        // The places are those of Windows 2000, as far as the sizes allow.
        auto const window = [&](QPoint corner, QSize outside, WindowState state, QString const& text, int buttons, bool resizable) {
            int const border = StylePainter::FrameWidth(theme, resizable);
            QSize const size(outside.width() - 2 * border, outside.height() - 2 * border - caption - 1);
            auto const content = DrawWindow(painter, corner, size, theme, state, text, QIcon(), title, buttons, resizable);
            bool const active = state == WindowState::Active;
            Add(QRect(corner, content.bottomRight() + QPoint(border, border)), active ? "Active Window Border" : "Inactive Window Border");
            Add(QRect(content.left(), content.top() - caption - 1, content.width(), caption), active ? "Active Title Bar" : "Inactive Title Bar");
            return content;
        };
        if (!m_isTheme)
            window(inner.topLeft() + QPoint(6, 8), QSize(316, 151), WindowState::Inactive, tr("Inactive Window"), 3, true);
        auto const active = window(inner.topLeft() + (m_isTheme ? QPoint(31, 32) : QPoint(10, 13 + caption)), m_isTheme ? QSize(217, 127) : QSize(335, 151 - caption), WindowState::Active, tr("Active Window"), 3, true);
        // The menu
        painter.setFont(ToQFont(theme[F::Menu]));
        QRect const menu(active.x(), active.y(), active.width(), theme.GetSkin() ? 0 : theme[M::MenuHeight]);
        painter.fillRect(menu, color(C::Menu));
        Add(menu, "Menu");
        int x = menu.x();
        int number = 0;
        for (auto const& text : { tr("Normal"), tr("Disabled"), tr("Selected") }) {
            if (theme.GetSkin()) // whose pictures show less
                break;
            QRect const cell(x, menu.y(), painter.fontMetrics().horizontalAdvance(text) + 12, menu.height() - 1);
            bool const selected = number == 2;
            if (selected) {
                StylePainter::DrawFrame(canvas, FromQRect(cell), theme, FrameStyle::SunkenPanel);
                Add(cell, "Selected Items");
            }
            if (number == 1) {
                painter.setPen(color(C::ButtonHilight));
                painter.drawText(cell.translated(1, 1), Qt::AlignCenter, text);
            }
            painter.setPen(color(number == 1 ? C::GrayText : C::MenuText));
            painter.drawText(cell.translated(selected, selected), Qt::AlignCenter, text);
            x += cell.width();
            ++number;
        }
        // Its content and the scrollbar
        QRect const text(active.x(), menu.bottom() + 1, active.width(), active.bottom() - menu.bottom());
        painter.fillRect(text, color(C::Window));
        StylePainter::DrawFrame(canvas, FromQRect(text), theme, FrameStyle::SunkenContainer);
        Add(text, "Window");
        painter.setPen(color(C::WindowText));
        painter.setFont(theme.GetSkin() ? ToQFont(theme[F::Message]) : title);
        painter.drawText(text.adjusted(4, 4, 0, 0), Qt::AlignLeft | Qt::AlignTop, tr("Window Text"));
        int const bar = theme[M::ScrollWidth];
        QRect const scroll(text.right() - 1 - bar, text.y() + 2, bar, text.height() - 4);
        StylePainter::DrawScrollTrack(canvas, FromQRect(scroll), theme, false);
        for (auto const& [y, arrow] : { std::pair { scroll.y(), Arrow::Up }, { scroll.bottom() + 1 - bar, Arrow::Down } }) {
            Rect const button { scroll.x(), y, bar, bar };
            if (!theme.GetSkin())
                StylePainter::DrawButton(canvas, button, theme, ButtonStyle::Scroll, {});
            StylePainter::DrawArrow(canvas, button, theme, arrow, StylePainter::ScrollArrowRows(bar), ButtonState {});
        }
        Add(scroll, "Scrollbar");
        if (m_isTheme) {
            QIcon::fromTheme(QStringLiteral("user-trash-full")).paint(&painter, QRect(inner.right() - 56, inner.bottom() - 46, 32, 32));
            painter.end();
            QFrame::paintEvent(event);
            return;
        }
        // The message box
        bool const isXp = theme.GetSkin();
        auto const box = window(isXp ? inner.topLeft() + QPoint(101, 62) : QPoint(inner.x() + 18, text.y() + 44), isXp ? QSize(149, 97) : QSize(213, 51 + caption), WindowState::Active, tr("Message Box"), 1, false);
        Add(box, "Message Box");
        painter.setPen(color(C::ButtonText));
        painter.setFont(ToQFont(theme[F::Message]));
        if (!isXp)
            painter.drawText(box.adjusted(3, 3, 0, 0), Qt::AlignLeft | Qt::AlignTop, tr("Message Text"));
        QRect const button(isXp ? QRect(box.x() + 32, box.y() + 19, 78, 28) : QRect(box.x() + 67, box.y() + 17, 72, 24));
        StylePainter::DrawButton(canvas, FromQRect(button), theme, ButtonStyle::Push, {});
        painter.drawText(button, Qt::AlignCenter, tr("OK"));
        Add(button, "3D Objects");
    }
    QFrame::paintEvent(event);
}

// The tab

static std::map<QString, QString> SchemeFiles()
{
    std::map<QString, QString> files; // name to path; the user's own come first
    for (auto const& resources : XdgPaths::ResourceDirs()) {
        for (auto const& file : QDir(QString::fromStdString((resources / "Schemes").string())).entryInfoList({ QStringLiteral("*.ini") }, QDir::Files)) {
            if (Theme::IsFor(XdgPaths::Edition(), file.absoluteFilePath().toStdString()))
                files.emplace(file.completeBaseName(), file.absoluteFilePath());
        }
    }
    return files;
}

static QString OwnSchemeFile(QString const& name) { return QString::fromStdString((XdgPaths::DataHome() / "Vitre32/Schemes" / (name.toStdString() + ".ini")).string()); }

AppearanceTab::AppearanceTab(BackgroundTab const& background)
    : m_background(background)
    , m_preview(new AppearancePreview)
    , m_schemes(new QComboBox)
    , m_delete(new QPushButton(tr("&Delete")))
    , m_items(new QComboBox)
    , m_size(new QSpinBox)
    , m_color(new QToolButton)
    , m_secondColor(new QToolButton)
    , m_font(new QFontComboBox)
    , m_fontSize(new QSpinBox)
    , m_textColor(new QToolButton)
    , m_bold(new QToolButton)
    , m_italic(new QToolButton)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(11, 11, 11, 11);
    layout->addWidget(m_preview, 0, Qt::AlignHCenter);
    layout->addSpacing(6);
    auto* grid = new QGridLayout;
    grid->setHorizontalSpacing(6);
    grid->setVerticalSpacing(3);
    grid->setColumnStretch(0, 1);
    auto const label = [grid](QString const& text, QWidget* buddy, int row, int column) {
        auto* result = new QLabel(text);
        result->setBuddy(buddy);
        grid->addWidget(result, row, column);
    };
    label(tr("&Scheme:"), m_schemes, 0, 0);
    m_schemes->setAccessibleName(tr("Scheme"));
    auto* saveAs = new QPushButton(tr("Sa&ve As..."));
    for (auto* button : { saveAs, m_delete })
        button->setFixedHeight(23);
    auto* first = new QHBoxLayout;
    first->addWidget(m_schemes, 1);
    first->addWidget(saveAs);
    first->addWidget(m_delete);
    grid->addLayout(first, 1, 0, 1, 6);
    grid->setRowMinimumHeight(2, 6);
    label(tr("&Item:"), m_items, 3, 0);
    label(tr("Si&ze:"), m_size, 3, 1);
    label(tr("Co&lor:"), m_color, 3, 2);
    label(tr("Color &2:"), m_secondColor, 3, 3);
    grid->addWidget(m_items, 4, 0);
    grid->addWidget(m_size, 4, 1);
    grid->addWidget(m_color, 4, 2);
    grid->addWidget(m_secondColor, 4, 3);
    label(tr("&Font:"), m_font, 5, 0);
    label(tr("Siz&e:"), m_fontSize, 5, 1);
    label(tr("Colo&r:"), m_textColor, 5, 2);
    grid->addWidget(m_font, 6, 0);
    grid->addWidget(m_fontSize, 6, 1);
    grid->addWidget(m_textColor, 6, 2);
    auto* style = new QHBoxLayout;
    style->setSpacing(2);
    style->addWidget(m_bold);
    style->addWidget(m_italic);
    grid->addLayout(style, 6, 3);
    layout->addLayout(grid);
    layout->addStretch(1);

    for (auto* button : { m_color, m_secondColor, m_textColor }) {
        button->setFixedSize(41, 21);
        button->setIconSize({ 27, 11 });
    }
    m_bold->setText(QStringLiteral("B"));
    m_italic->setText(QStringLiteral("I"));
    auto bold = m_bold->font();
    bold.setBold(true);
    m_bold->setFont(bold);
    auto italic = m_italic->font();
    italic.setItalic(true);
    m_italic->setFont(italic);
    for (auto* button : { m_bold, m_italic }) {
        button->setCheckable(true);
        button->setFixedSize(20, 21);
    }
    m_size->setFixedWidth(42);
    m_fontSize->setFixedWidth(42);
    m_fontSize->setRange(5, 72);
    for (auto const& item : s_items)
        m_items->addItem(tr(item.name), QLatin1String(item.name));
    m_items->setCurrentIndex(m_items->findData(QStringLiteral("Desktop")));

    connect(m_schemes, &QComboBox::activated, this, [this] {
        if (auto const theme = Theme::Load(m_schemes->currentData().toString().toStdString())) {
            m_theme = *theme;
            m_edited = false;
            m_chosen = true;
            ShowTheme();
            Q_EMIT Modified();
        }
    });
    connect(m_items, &QComboBox::currentIndexChanged, this, &AppearanceTab::ShowItem);
    connect(m_preview, &AppearancePreview::PartClicked, this, [this](QString const& item) { m_items->setCurrentIndex(m_items->findData(item)); });
    auto const current = [this]() -> Item const& { return s_items[m_items->currentIndex()]; };
    auto const chooseColor = [this, current](std::optional<ColorRole> Item::* which) {
        auto const role = current().*which;
        if (!role)
            return;
        auto const color = QColorDialog::getColor(ToQColor(m_theme[*role]), this, tr("Color"));
        if (!color.isValid())
            return;
        Color const value { std::uint8_t(color.red()), std::uint8_t(color.green()), std::uint8_t(color.blue()), 255 };
        m_theme.Set(*role, value);
        if (*role == C::ButtonFace) {
            // Windows works out the edges from this one color.
            m_theme.Set(C::ButtonLight, value);
            m_theme.Set(C::ButtonHilight, value.MixedWith(Color::FromRgb(0xffffff), 0.8f));
            m_theme.Set(C::ButtonShadow, value.Darkened(0.6f));
            m_theme.Set(C::ButtonDkShadow, value.Darkened(0.3f));
            m_theme.Set(C::Scrollbar, value);
        }
        Edited();
    };
    connect(m_color, &QAbstractButton::clicked, this, [chooseColor] { chooseColor(&Item::color); });
    connect(m_secondColor, &QAbstractButton::clicked, this, [chooseColor] { chooseColor(&Item::secondColor); });
    connect(m_textColor, &QAbstractButton::clicked, this, [chooseColor] { chooseColor(&Item::textColor); });
    connect(m_size, &QSpinBox::valueChanged, this, [this, current](int size) {
        auto const role = current().size;
        if (!role || m_showing) // showing an item changes the numbers too
            return;
        m_theme.Set(*role, size);
        // Buttons and scrollbars stay square.
        if (*role == M::CaptionHeight)
            m_theme.Set(M::CaptionWidth, size);
        if (*role == M::ScrollWidth)
            m_theme.Set(M::ScrollHeight, size);
        Edited();
    });
    auto const changeFont = [this, current](auto const& change) {
        if (auto const role = current().font; role && !m_showing) {
            auto font = m_theme[*role];
            change(font);
            m_theme.Set(*role, font);
            Edited();
        }
    };
    connect(m_font, &QFontComboBox::currentFontChanged, this, [changeFont](QFont const& font) { changeFont([&](ThemeFont& f) { f.family = font.family().toStdString(); }); });
    connect(m_fontSize, &QSpinBox::valueChanged, this, [changeFont](int points) { changeFont([&](ThemeFont& f) { f.pixels = qRound(points * 96 / 72.0); }); });
    connect(m_bold, &QAbstractButton::clicked, this, [changeFont](bool on) { changeFont([&](ThemeFont& f) { f.bold = on; }); });
    connect(m_italic, &QAbstractButton::clicked, this, [changeFont](bool on) { changeFont([&](ThemeFont& f) { f.italic = on; }); });
    connect(saveAs, &QPushButton::clicked, this, &AppearanceTab::SaveAs);
    connect(m_delete, &QPushButton::clicked, this, &AppearanceTab::Delete);
}

void AppearanceTab::ListSchemes(QString const& current)
{
    m_schemes->clear();
    for (auto const& [name, path] : SchemeFiles()) {
        m_schemes->addItem(tr(name.toUtf8().constData()), path);
        m_schemes->setItemData(m_schemes->count() - 1, name, s_nameRole);
    }
    m_schemes->setCurrentIndex(m_schemes->findData(current, s_nameRole));
    m_delete->setEnabled(QFileInfo::exists(OwnSchemeFile(current)));
}

void AppearanceTab::Edited()
{
    if (m_showing)
        return;
    m_edited = true;
    m_schemes->setCurrentIndex(-1); // it is none of them any more
    m_delete->setEnabled(false);
    ShowTheme();
    Q_EMIT Modified();
}

void AppearanceTab::ShowTheme()
{
    m_preview->Show(m_theme);
    if (m_schemes->currentIndex() >= 0)
        m_delete->setEnabled(QFileInfo::exists(OwnSchemeFile(m_schemes->currentData(s_nameRole).toString())));
    ShowItem();
}

void AppearanceTab::ShowItem()
{
    m_showing = true;
    auto const& item = s_items[std::max(0, m_items->currentIndex())];
    auto const swatch = [this](QToolButton* button, std::optional<ColorRole> role) {
        button->setEnabled(role.has_value());
        QPixmap picture(27, 11);
        picture.fill(role ? ToQColor(m_theme[*role]) : palette().color(QPalette::Button));
        if (role) {
            QPainter painter(&picture);
            painter.drawRect(0, 0, 26, 10);
        }
        button->setIcon(picture);
    };
    swatch(m_color, item.color);
    swatch(m_secondColor, item.secondColor);
    swatch(m_textColor, item.textColor);
    m_size->setEnabled(item.size.has_value());
    if (item.size) {
        m_size->setRange(*item.size == M::BorderWidth ? 1 : 8, *item.size == M::BorderWidth ? 50 : 100);
        m_size->setValue(m_theme[*item.size]);
    } else {
        m_size->setMinimum(0);
        m_size->setSpecialValueText(QStringLiteral(" "));
        m_size->setValue(0);
    }
    for (auto* widget : { static_cast<QWidget*>(m_font), static_cast<QWidget*>(m_fontSize), static_cast<QWidget*>(m_bold), static_cast<QWidget*>(m_italic) })
        widget->setEnabled(item.font.has_value());
    if (item.font) {
        auto const& font = m_theme[*item.font];
        m_font->setEditText(QString::fromStdString(font.family));
        m_fontSize->setValue(qRound(font.pixels * 72 / 96.0));
        m_bold->setChecked(font.bold);
        m_italic->setChecked(font.italic);
    }
    m_showing = false;
}

void AppearanceTab::SaveAs()
{
    auto const name = QInputDialog::getText(this, tr("Save Scheme"), tr("Save this color scheme as:"), QLineEdit::Normal, m_schemes->currentData(s_nameRole).toString()).trimmed();
    if (name.isEmpty())
        return;
    if (name.contains(QLatin1Char('/')) || name.startsWith(QLatin1Char('.')) || !Write(name)) {
        QMessageBox::warning(this, tr("Save Scheme"), tr("The scheme could not be saved as \"%1\".").arg(name));
        return;
    }
    m_edited = false;
    m_chosen = true;
    ListSchemes(name);
    Q_EMIT Modified();
}

bool AppearanceTab::Write(QString const& name)
{
    m_theme.SetName(name.toStdString());
    ConfigFile file;
    m_theme.WriteTo(file);
    return file.Save(OwnSchemeFile(name).toStdString());
}

void AppearanceTab::Delete()
{
    auto const name = m_schemes->currentData(s_nameRole).toString();
    if (QMessageBox::question(this, tr("Delete Scheme"), tr("Do you want to delete the scheme \"%1\"?").arg(name)) != QMessageBox::Yes)
        return;
    QFile::remove(OwnSchemeFile(name));
    ListSchemes(QStringLiteral("Windows Standard"));
    Q_EMIT m_schemes->activated(m_schemes->currentIndex());
}

void AppearanceTab::Load(ConfigFile const&)
{
    // Not from ThemeWatcher, which may not have noticed the last change yet.
    m_theme = Theme::Load(Theme::ActivePath()).value_or(ThemeWatcher::Instance().Current());
    m_edited = false;
    m_chosen = false;
    ListSchemes(QString::fromStdString(Theme::ActivePath().stem().string()));
    ShowTheme();
}

void AppearanceTab::Save(ConfigFile& settings)
{
    if (m_edited) {
        // Changes without a name need a file, too.
        auto const name = tr("Current Settings");
        if (!Write(name))
            return;
        settings.Set("Theme", "Scheme", name.toStdString());
    } else if (m_chosen && !m_schemes->currentData(s_nameRole).toString().isEmpty()) {
        settings.Set("Theme", "Scheme", m_schemes->currentData(s_nameRole).toString().toStdString());
    } else {
        return;
    }
    // A scheme brings its own color, unless one was chosen with it.
    if (!m_background.HasNewColor())
        settings.Remove("Desktop", "Color");
}

}
