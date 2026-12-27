// SPDX-License-Identifier: BSD-2-Clause
// Display, Screen Resolution and Desktop Background of Windows 7
#include "SettingsPages.h"

#include "VistaViews.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreShell/Banner.h>
#include <LibVitreWayland/LayerShell.h>
#include <LibVitreWayland/MonitorClient.h>

#include <QButtonGroup>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QGuiApplication>
#include <QImageReader>
#include <QLabel>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QPushButton>
#include <QRadioButton>
#include <QScreen>
#include <QScrollArea>
#include <QStandardPaths>
#include <QTimer>

#include <algorithm>
#include <cmath>
#include <functional>

namespace Vitre {

namespace {

void SaveMonitors(ConfigFile& settings, MonitorLayout const& layout)
{
    settings.Set("Display", "Main", layout.main.toStdString());
    for (auto const& monitor : layout.monitors) {
        auto const section = "Monitor " + monitor.name.toStdString();
        settings.Set(section, "Mode", QStringLiteral("%1x%2@%3").arg(monitor.mode.size.width()).arg(monitor.mode.size.height()).arg(monitor.mode.refresh).toStdString());
        settings.Set(section, "Scale", QString::number(monitor.scale).toStdString());
        settings.Set(section, "Position", QStringLiteral("%1,%2").arg(monitor.position.x()).arg(monitor.position.y()).toStdString());
    }
}

// Applies it, and goes back by itself if nobody can read the question. Returns
// whether it stays.
bool TryMonitors(MonitorClient& client, MonitorLayout const& wanted, QWidget* parent)
{
    auto const before = client.Layout();
    if (!client.Apply(wanted)) {
        QMessageBox::warning(parent, SettingsPage::tr("Display"), SettingsPage::tr("The screens cannot be used like this. Nothing was changed."));
        return false;
    }
    QMessageBox box(QMessageBox::Question, SettingsPage::tr("Display Settings"), {}, QMessageBox::Yes | QMessageBox::No, parent);
    box.button(QMessageBox::Yes)->setText(SettingsPage::tr("&Keep changes"));
    box.button(QMessageBox::No)->setText(SettingsPage::tr("&Revert"));
    int seconds = 15;
    auto const update = [&] { box.setText(SettingsPage::tr("Do you want to keep these display settings?\n\nReverting to previous display settings in %1 seconds.").arg(seconds)); };
    update();
    QTimer timer;
    QObject::connect(&timer, &QTimer::timeout, &box, [&] {
        if (--seconds <= 0)
            box.reject();
        else
            update();
    });
    timer.start(1000);
    if (box.exec() == QMessageBox::Yes)
        return true;
    client.Apply(before);
    return false;
}

class DisplayPage final : public SettingsPage {
public:
    explicit DisplayPage(QWidget* parent)
        : SettingsPage(parent)
        , m_preview(new QLabel(this))
    {
        AddTitle(tr("Make it easier to read what's on your screen"), 23, 20);
        AddText(tr("You can change the size of text and other items on your screen by choosing one of these options."), 23, 46, 520);
        double const now = MainScale(m_client.Layout());
        static constexpr struct {
            double scale;
            char const* name;
            int size; // of the letters
            char const* picture;
        } choices[] = {
            { 1, QT_TRANSLATE_NOOP("Vitre::SettingsPage", "&Smaller - 100% (default)"), 12, "DisplaySmaller" },
            { 1.25, QT_TRANSLATE_NOOP("Vitre::SettingsPage", "&Medium - 125%"), 15, "DisplayMedium" },
            { 1.5, QT_TRANSLATE_NOOP("Vitre::SettingsPage", "&Larger - 150%"), 18, "DisplayLarger" },
        };
        int y = 110;
        for (auto const& choice : choices) {
            auto* button = new QRadioButton(tr(choice.name), this);
            auto used = font();
            used.setPixelSize(choice.size);
            button->setFont(used);
            button->move(41, y);
            button->adjustSize();
            button->setChecked(std::abs(now - choice.scale) < 0.05);
            y += 50;
            connect(button, &QRadioButton::toggled, this, [this, &choice](bool isOn) {
                if (!isOn)
                    return;
                m_wanted = choice.scale;
                ShowPreview(choice.picture);
                m_applyNow->setEnabled(std::abs(m_wanted - MainScale(m_client.Layout())) >= 0.05);
            });
            if (button->isChecked())
                ShowPreview(choice.picture);
        }
        m_wanted = now;
        AddHeading(tr("Preview"), 300, 106, 230);
        m_preview->move(340, 134);
        auto* rule = AddHeading({}, 23, 258, 507);
        rule->show();
        m_applyNow = new QPushButton(tr("&Apply"), this);
        m_applyNow->setGeometry(457, 272, 73, 23);
        m_applyNow->setEnabled(false);
        connect(m_applyNow, &QPushButton::clicked, this, [this] { Use(); });
    }

private:
    static double MainScale(MonitorLayout const& layout)
    {
        for (auto const& monitor : layout.monitors) {
            if (monitor.name == layout.main)
                return monitor.scale;
        }
        return 1;
    }
    void ShowPreview(char const* picture)
    {
        m_preview->setPixmap(ImportedBitmap(picture));
        m_preview->adjustSize();
    }
    // The screens stay beside each other.
    void Use()
    {
        auto layout = m_client.Layout();
        std::ranges::sort(layout.monitors, [](auto const& a, auto const& b) { return a.position.x() < b.position.x(); });
        int x = 0;
        bool const isRow = std::ranges::all_of(layout.monitors, [&](auto const& monitor) { return monitor.position.y() == layout.monitors.first().position.y() || layout.monitors.size() == 1; });
        for (auto& monitor : layout.monitors) {
            double const before = monitor.scale;
            monitor.scale = m_wanted;
            if (isRow) {
                monitor.position.setX(x);
                x += monitor.LogicalSize().width();
            } else {
                monitor.position = monitor.position * (before / m_wanted);
            }
        }
        if (!TryMonitors(m_client, layout, this))
            return;
        auto settings = Settings();
        SaveMonitors(settings, m_client.Layout());
        Save(settings);
        m_applyNow->setEnabled(false);
    }

    MonitorClient m_client;
    double m_wanted { 1 };
    QLabel* m_preview;
    QPushButton* m_applyNow { nullptr };
};

// All screens as they stand beside each other, to be moved with the mouse
class ScreenMap final : public QWidget {
public:
    explicit ScreenMap(QWidget* parent)
        : QWidget(parent)
    {
        setAccessibleName(SettingsPage::tr("Screens"));
    }
    void Set(MonitorLayout* layout, int selected)
    {
        m_layout = layout;
        m_selected = selected;
        update();
    }
    std::function<void(int)> chosen;
    std::function<void()> moved;

protected:
    QRectF AreaOf(int number) const
    {
        QRect all;
        for (auto const& monitor : m_layout->monitors)
            all |= monitor.Area();
        if (all.isEmpty())
            return {};
        // None is larger than that of the original, and all fit beside the buttons.
        double const space = width() - s_buttons;
        QSize largest;
        for (auto const& monitor : m_layout->monitors)
            largest = largest.expandedTo(monitor.Area().size());
        double const scale = std::min({ (space - 24.0) / all.width(), (height() - 24.0) / all.height(), 102.0 / largest.width(), 76.0 / largest.height() });
        QPointF const corner((space - all.width() * scale) / 2, (height() - all.height() * scale) / 2);
        auto const area = m_layout->monitors[number].Area();
        return { corner + QPointF(area.topLeft() - all.topLeft()) * scale + (number == m_dragged ? QPointF(m_way) : QPointF()), QSizeF(area.size()) * scale };
    }
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.fillRect(rect(), ThemeWatcher::Instance().Current().GetSkin() ? QColor(Qt::white) : palette().color(QPalette::Base));
        painter.setPen(QColor(130, 135, 144));
        painter.drawRect(rect().adjusted(0, 0, -1, -1));
        if (!m_layout)
            return;
        for (int i = 0; i < m_layout->monitors.size(); ++i)
            PaintMonitor(painter, AreaOf(i).toRect(), i, i == m_selected, m_layout->monitors[i].name == m_layout->main || m_layout->monitors.size() == 1);
    }
    // From the pieces of the original, and with its measures
    void PaintMonitor(QPainter& painter, QRect const& area, int number, bool isSelected, bool isMain) const
    {
        static constexpr int frame = 5;
        static constexpr int corner = 12;
        auto const piece = [](int id) { return ImportedBitmap(("Monitors/" + std::to_string(id)).c_str()); };
        auto const inner = area.adjusted(frame, frame, -frame, -frame);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        if (auto const picture = piece(116); !picture.isNull()) {
            painter.drawPixmap(inner, picture);
        } else {
            QLinearGradient light(inner.topLeft(), inner.bottomRight());
            light.setColorAt(0, QColor(124, 143, 196));
            light.setColorAt(1, QColor(52, 74, 146));
            painter.fillRect(inner, light);
        }
        if (isMain) {
            // The start menu and a window
            painter.save();
            painter.setClipRect(inner);
            auto const bar = piece(119);
            auto const window = piece(121);
            painter.drawPixmap(inner.x(), inner.bottom() + 1 - bar.height(), bar);
            painter.drawPixmap(inner.right() + 1 - window.width(), inner.y() - 1, window);
            painter.restore();
        }
        int const chosen = isSelected ? 1 : 0;
        auto const top = piece(102 + chosen);
        if (!top.isNull()) {
            painter.drawPixmap(area.topLeft(), piece(100 + chosen));
            painter.drawPixmap(area.right() + 1 - corner, area.y(), piece(104 + chosen));
            painter.drawPixmap(area.x(), area.bottom() + 1 - corner, piece(110 + chosen));
            painter.drawPixmap(area.right() + 1 - corner, area.bottom() + 1 - corner, piece(114 + chosen));
            painter.drawPixmap(QRect(area.x() + corner, area.y(), area.width() - 2 * corner, frame), top);
            painter.drawPixmap(QRect(area.x() + corner, area.bottom() + 1 - frame, area.width() - 2 * corner, frame), piece(112 + chosen));
            painter.drawPixmap(QRect(area.x(), area.y() + corner, frame, area.height() - 2 * corner), piece(106 + chosen));
            painter.drawPixmap(QRect(area.right() + 1 - frame, area.y() + corner, frame, area.height() - 2 * corner), piece(108 + chosen));
        } else {
            painter.setPen(QPen(isSelected ? QColor(80, 180, 230) : QColor(150, 155, 165), 3));
            painter.drawRect(area.adjusted(1, 1, -2, -2));
        }
        // The number in a ring
        double const size = std::min(inner.width(), inner.height()) * 54.5 / 66;
        double const width = size * 4.6 / 54.5;
        QRectF const ring(inner.x() + inner.width() / 2.0 - size / 2, inner.y() + inner.height() / 2.0 - size / 2, size, size);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(0, 0, 128, 120));
        painter.drawEllipse(ring.adjusted(width - 0.5, width - 0.5, 0.5 - width, 0.5 - width));
        painter.setPen(QPen(QColor(255, 255, 255, 200), width));
        painter.setBrush(Qt::NoBrush);
        painter.drawEllipse(ring.adjusted(width / 2, width / 2, -width / 2, -width / 2));
        auto large = font();
        large.setBold(true);
        large.setPixelSize(std::max(9, qRound(size * 38 / 54.5)));
        large.setFamily(QStringLiteral("Arial")); // not the font of the rest
        large.setStyleStrategy(QFont::PreferAntialias);
        painter.setFont(large);
        painter.setPen(Qt::white);
        QFontMetricsF const metrics(large);
        auto const text = QString::number(number + 1);
        auto const shape = metrics.tightBoundingRect(text);
        painter.drawText(QPointF(std::round(ring.center().x() - shape.center().x()), std::round(ring.center().y() - shape.center().y())), text);
        painter.setRenderHint(QPainter::Antialiasing, false);
    }
    void mousePressEvent(QMouseEvent* event) override
    {
        for (int i = 0; m_layout && i < m_layout->monitors.size(); ++i) {
            if (!AreaOf(i).contains(event->position()))
                continue;
            m_dragged = i;
            m_from = event->position().toPoint();
            m_way = {};
            if (chosen)
                chosen(i);
        }
    }
    void mouseMoveEvent(QMouseEvent* event) override
    {
        if (m_dragged < 0 || m_layout->monitors.size() < 2)
            return;
        m_way = event->position().toPoint() - m_from;
        update();
    }
    void mouseReleaseEvent(QMouseEvent*) override
    {
        int const dragged = m_dragged;
        if (dragged < 0 || m_way.manhattanLength() < 6) {
            m_dragged = -1;
            m_way = {};
            update();
            return;
        }
        // Beside the nearest other one, on the side where it was let go
        auto const middle = AreaOf(dragged).center();
        m_dragged = -1;
        m_way = {};
        int best = -1;
        double distance = 1e9;
        for (int i = 0; i < m_layout->monitors.size(); ++i) {
            auto const away = AreaOf(i).center() - middle;
            if (double const now = std::hypot(away.x(), away.y()); i != dragged && now < distance) {
                distance = now;
                best = i;
            }
        }
        auto& monitor = m_layout->monitors[dragged];
        auto const beside = m_layout->monitors[best].Area();
        auto const area = AreaOf(best);
        auto const way = middle - area.center();
        auto const size = monitor.LogicalSize();
        if (std::abs(way.x()) / area.width() >= std::abs(way.y()) / area.height())
            monitor.position = { way.x() > 0 ? beside.x() + beside.width() : beside.x() - size.width(), beside.y() };
        else
            monitor.position = { beside.x(), way.y() > 0 ? beside.y() + beside.height() : beside.y() - size.height() };
        if (moved)
            moved();
        update();
    }

private:
    static constexpr int s_buttons = 96; // the space at the right for them
    MonitorLayout* m_layout { nullptr };
    int m_selected { 0 };
    int m_dragged { -1 };
    QPoint m_from;
    QPoint m_way;
};

// The number of each screen, on it for a moment
class ScreenNumber final : public QWidget {
public:
    explicit ScreenNumber(int number)
        : m_text(QString::number(number))
    {
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_ShowWithoutActivating);
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_DeleteOnClose);
        resize(260, 330);
        QTimer::singleShot(3000, this, &QWidget::close);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        auto large = font();
        large.setPixelSize(280);
        QPainterPath path;
        path.addText(40, 270, large, m_text);
        painter.setPen(QPen(Qt::black, 5));
        painter.drawPath(path);
        painter.fillPath(path, Qt::white);
    }

private:
    QString m_text;
};

static void ShowNumbers(MonitorLayout const& layout)
{
    for (int i = 0; i < layout.monitors.size(); ++i) {
        for (auto* screen : QGuiApplication::screens()) {
            if (screen->name() != layout.monitors[i].name)
                continue;
            auto* number = new ScreenNumber(i + 1);
            LayerOptions options;
            options.screen = screen;
            options.layer = LayerOptions::Layer::Overlay;
            options.anchors = Qt::LeftEdge | Qt::BottomEdge;
            options.name = QStringLiteral("screen-number");
            options.closed = [number = QPointer<QWidget>(number)] {
                if (number)
                    number->close();
            };
            if (MakeLayerSurface(*number, options))
                number->show();
            else
                delete number;
        }
    }
}

class ResolutionPage final : public SettingsPage {
public:
    explicit ResolutionPage(QWidget* parent)
        : SettingsPage(parent)
        , m_map(new ScreenMap(this))
        , m_screens(new QComboBox(this))
        , m_sizes(new QComboBox(this))
        , m_rates(new QComboBox(this))
        , m_main(new QCheckBox(tr("&Make this my main display"), this))
    {
        AddTitle(tr("Change the appearance of your display"), 115, 20);
        m_map->setGeometry(115, 50, 566, 113);
        auto* detect = new QPushButton(tr("Dete&ct"), m_map);
        detect->setGeometry(480, 11, 75, 23);
        auto* identify = new QPushButton(tr("&Identify"), m_map);
        identify->setGeometry(480, 42, 75, 23);
        connect(detect, &QPushButton::clicked, this, [this] {
            m_layout = m_client.Layout();
            m_isChanged = false;
            ShowScreens();
        });
        connect(identify, &QPushButton::clicked, this, [this] { ShowNumbers(m_layout); });
        int y = 178;
        for (auto const& [name, box] : { std::pair { tr("Display:"), m_screens }, { tr("Resolution:"), m_sizes }, { tr("Refresh rate:"), m_rates } }) {
            AddText(name, 115, y + 3, 96);
            box->setGeometry(218, y, 230, 23);
            box->setAccessibleName(name);
            y += 34;
        }
        m_main->move(115, y + 4);
        m_main->adjustSize();
        auto* larger = AddLink(tr("Make text and other items larger or smaller"), 115, y + 42);
        connect(larger, &QAbstractButton::clicked, this, [this] { Q_EMIT Chosen(QStringLiteral("Display")); });
        AddFoot(tr("OK"), true);
        m_layout = m_client.Layout();
        m_map->chosen = [this](int number) {
            m_screens->setCurrentIndex(number);
            ShowScreen();
        };
        m_map->moved = [this] { Changed(); };
        connect(m_screens, &QComboBox::activated, this, &ResolutionPage::ShowScreen);
        connect(m_sizes, &QComboBox::activated, this, [this] {
            auto* monitor = Selected();
            if (!monitor)
                return;
            MonitorMode best { m_sizes->currentData().toSize(), 0 };
            for (auto const& mode : monitor->modes) {
                if (mode.size == best.size && mode.refresh > best.refresh)
                    best = mode;
            }
            // Those at its right and below move along.
            auto const before = monitor->Area();
            monitor->mode = best;
            auto const after = monitor->Area();
            for (auto& other : m_layout.monitors) {
                if (other.position.x() >= before.x() + before.width())
                    other.position.rx() += after.width() - before.width();
                else if (other.position.y() >= before.y() + before.height())
                    other.position.ry() += after.height() - before.height();
            }
            ShowScreen();
            Changed();
        });
        connect(m_rates, &QComboBox::activated, this, [this] {
            if (auto* monitor = Selected())
                monitor->mode.refresh = m_rates->currentData().toInt();
            Changed();
        });
        connect(m_main, &QCheckBox::clicked, this, [this] {
            if (auto const* monitor = Selected())
                m_layout.main = monitor->name;
            ShowScreen();
            Changed();
        });
        connect(&m_client, &MonitorClient::Changed, this, [this] {
            if (m_isChanged && m_layout.monitors.size() == m_client.Layout().monitors.size())
                return;
            m_layout = m_client.Layout();
            m_isChanged = false;
            ShowScreens();
        });
        ShowScreens();
    }
    bool HasPane() const override { return false; }
    bool IsCentered() const override { return true; }
    int ContentHeight(int) const override { return 440; }

private:
    Monitor* Selected()
    {
        int const index = m_screens->currentIndex();
        return index >= 0 && index < m_layout.monitors.size() ? &m_layout.monitors[index] : nullptr;
    }
    void ShowScreens()
    {
        int const before = m_screens->currentIndex();
        m_screens->clear();
        int main = 0;
        for (int i = 0; i < m_layout.monitors.size(); ++i) {
            auto const& monitor = m_layout.monitors[i];
            m_screens->addItem(tr("%1. %2").arg(i + 1).arg(monitor.description.isEmpty() ? monitor.name : monitor.description));
            if (monitor.name == m_layout.main)
                main = i;
        }
        m_screens->setCurrentIndex(before >= 0 && before < m_layout.monitors.size() ? before : main);
        ShowScreen();
    }
    void ShowScreen()
    {
        auto const* monitor = Selected();
        m_map->Set(&m_layout, m_screens->currentIndex());
        if (!monitor)
            return;
        QList<QSize> sizes { monitor->mode.size };
        QList<int> rates { monitor->mode.refresh };
        for (auto const& mode : monitor->modes) {
            if (!sizes.contains(mode.size))
                sizes << mode.size;
            if (mode.size == monitor->mode.size && !rates.contains(mode.refresh))
                rates << mode.refresh;
        }
        std::ranges::sort(sizes, [](QSize a, QSize b) { return std::pair(a.width(), a.height()) > std::pair(b.width(), b.height()); });
        std::ranges::sort(rates, std::greater {});
        QSize best;
        for (auto const& mode : monitor->modes) {
            if (mode.size.width() * mode.size.height() > best.width() * best.height())
                best = mode.size;
        }
        m_sizes->clear();
        for (auto const& size : std::as_const(sizes)) {
            auto const text = QStringLiteral("%1 \u00d7 %2").arg(size.width()).arg(size.height());
            m_sizes->addItem(size == best ? tr("%1 (recommended)").arg(text) : text, size);
        }
        m_sizes->setCurrentIndex(m_sizes->findData(monitor->mode.size));
        m_rates->clear();
        for (int const rate : std::as_const(rates))
            m_rates->addItem(rate ? tr("%1 Hertz").arg(std::round(rate / 10.0) / 100) : tr("Default"), rate);
        m_rates->setCurrentIndex(m_rates->findData(monitor->mode.refresh));
        bool const isMain = monitor->name == m_layout.main;
        m_main->setChecked(isMain);
        m_main->setEnabled(!isMain);
        m_main->setVisible(m_layout.monitors.size() > 1);
    }
    void Changed()
    {
        m_isChanged = true;
        m_apply->setEnabled(true);
        m_map->update();
    }
    bool Use()
    {
        if (!m_isChanged)
            return true;
        if (!TryMonitors(m_client, m_layout, this)) {
            m_layout = m_client.Layout();
            m_isChanged = false;
            m_apply->setEnabled(false);
            ShowScreens();
            return false;
        }
        auto saved = m_client.Layout();
        saved.main = m_layout.main;
        auto settings = Settings();
        SaveMonitors(settings, saved);
        Save(settings);
        m_isChanged = false;
        m_apply->setEnabled(false);
        return true;
    }
    void Apply() override { Use(); }
    void Accept() override
    {
        if (Use())
            SettingsPage::Accept();
    }

    MonitorClient m_client;
    MonitorLayout m_layout;
    bool m_isChanged { false };
    ScreenMap* m_map;
    QComboBox* m_screens;
    QComboBox* m_sizes;
    QComboBox* m_rates;
    QCheckBox* m_main;
};

// A picture that may be one of several, or a color
class Choice final : public QAbstractButton {
public:
    Choice(QString path, QColor const& color, QWidget* parent)
        : QAbstractButton(parent)
        , m_path(std::move(path))
        , m_color(color)
    {
        setText(m_path.isEmpty() ? color.name() : QFileInfo(m_path).completeBaseName());
        setAccessibleName(text());
        setCheckable(true);
        setCursor(Qt::PointingHandCursor);
        setAttribute(Qt::WA_Hover);
        setToolTip(text());
        resize(116, 82);
    }
    QString const& Path() const { return m_path; }
    QColor const& Color() const { return m_color; }
    void Load()
    {
        if (m_path.isEmpty() || !m_picture.isNull())
            return;
        QImageReader reader(m_path);
        reader.setAutoTransform(true);
        QSize const size(100, 63);
        if (auto const full = reader.size(); full.isValid())
            reader.setScaledSize(full.scaled(size, Qt::KeepAspectRatioByExpanding));
        auto const image = reader.read();
        m_picture = image.isNull() ? QPixmap(size) : QPixmap::fromImage(image).copy(QRect(QPoint(std::max(0, (image.width() - size.width()) / 2), std::max(0, (image.height() - size.height()) / 2)), size));
        update();
    }
    std::function<void(bool only)> chosen;

protected:
    QRect Box() const { return { 4, 4, 15, 15 }; }
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        DrawVistaSelection(painter, rect().adjusted(0, 0, -1, -1), isChecked(), underMouse(), true);
        QRect const place(8, 9, 100, 63);
        if (m_path.isEmpty())
            painter.fillRect(place, m_color);
        else
            painter.drawPixmap(place.topLeft(), m_picture);
        painter.setPen(QColor(0, 0, 0, 60));
        painter.drawRect(place.adjusted(0, 0, -1, -1));
        if (m_path.isEmpty() || (!isChecked() && !underMouse()))
            return;
        QStyleOptionButton option;
        option.initFrom(this);
        option.rect = Box();
        option.state |= isChecked() ? QStyle::State_On : QStyle::State_Off;
        style()->drawPrimitive(QStyle::PE_IndicatorCheckBox, &option, &painter, this);
    }
    void mouseReleaseEvent(QMouseEvent* event) override
    {
        if (event->button() == Qt::LeftButton && rect().contains(event->position().toPoint()) && chosen)
            chosen(!Box().contains(event->position().toPoint()) && !(event->modifiers() & Qt::ControlModifier));
        setDown(false);
    }
    void keyPressEvent(QKeyEvent* event) override
    {
        if ((event->key() == Qt::Key_Space || event->key() == Qt::Key_Return) && chosen)
            chosen(event->key() == Qt::Key_Return);
        else
            QAbstractButton::keyPressEvent(event);
    }

private:
    QString m_path;
    QColor m_color;
    QPixmap m_picture;
};

class BackgroundPage final : public SettingsPage {
public:
    explicit BackgroundPage(QWidget* parent)
        : SettingsPage(parent)
        , m_before(Settings())
        , m_place(new QComboBox(this))
        , m_browse(new QPushButton(tr("&Browse..."), this))
        , m_all(new QPushButton(tr("Select &all"), this))
        , m_none(new QPushButton(tr("&Clear all"), this))
        , m_area(new QScrollArea(this))
        , m_mode(new QComboBox(this))
        , m_interval(new QComboBox(this))
        , m_shuffle(new QCheckBox(tr("&Shuffle"), this))
    {
        AddTitle(tr("Choose your desktop background"), 23, 16);
        AddText(tr("Click a picture to make it your desktop background, or select more than one picture to create a slide show."), 23, 42, 640);
        AddText(tr("Picture location:"), 23, 73, 96)->setObjectName(QStringLiteral("location"));
        m_place->addItem(tr("Windows Desktop Backgrounds"), QString());
        m_place->addItem(tr("Pictures Library"), QStandardPaths::writableLocation(QStandardPaths::PicturesLocation));
        m_place->addItem(tr("Solid Colors"), QStringLiteral("#"));
        m_place->setGeometry(122, 70, 220, 23);
        m_browse->setGeometry(350, 70, 80, 23);
        m_area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_area->setAccessibleName(tr("Pictures"));
        m_position = AddText(tr("Picture position:"), 23, 0, 140);
        for (auto const& [name, id] : { std::pair { tr("Fill"), "Fill" }, { tr("Stretch"), "Stretched" }, { tr("Tile"), "Tiled" }, { tr("Center"), "Centered" } })
            m_mode->addItem(name, QString::fromLatin1(id));
        m_mode->setCurrentIndex(std::max(0, m_mode->findData(QString::fromStdString(m_before.Get("Desktop", "WallpaperMode").value_or("Fill")))));
        m_every = AddText(tr("Change picture every:"), 180, 0, 160);
        for (int const seconds : { 10, 30, 60, 180, 300, 600, 900, 1200, 1800, 3600, 10800, 21600, 43200, 86400 })
            m_interval->addItem(seconds < 60 ? tr("%1 seconds").arg(seconds) : seconds == 60 ? tr("1 minute") : seconds < 3600 ? tr("%1 minutes").arg(seconds / 60) : seconds == 3600 ? tr("1 hour") : seconds < 86400 ? tr("%1 hours").arg(seconds / 3600) : tr("1 day"), seconds);
        m_interval->setCurrentIndex(std::max(0, m_interval->findData(m_before.GetInt("Desktop", "SlideInterval").value_or(1800))));
        m_shuffle->setChecked(m_before.GetBool("Desktop", "Shuffle").value_or(false));
        AddFoot(tr("Save changes"));

        for (auto const& path : QString::fromStdString(m_before.Get("Desktop", "Slides").value_or("")).split(QLatin1Char(','), Qt::SkipEmptyParts))
            m_chosen << QString(path).replace(QLatin1String("%2C"), QLatin1String(",")).replace(QLatin1String("%25"), QLatin1String("%"));
        auto const wallpaper = QString::fromStdString(XdgPaths::Wallpaper());
        if (m_chosen.isEmpty() && !wallpaper.isEmpty())
            m_chosen << wallpaper;
        bool const isElsewhere = !m_chosen.isEmpty() && !m_chosen.first().contains(QLatin1String("/Wallpapers/"));
        if (wallpaper.isEmpty())
            m_place->setCurrentIndex(2);
        else if (isElsewhere)
            AddPlace(QFileInfo(m_chosen.first()).path());
        connect(m_place, &QComboBox::activated, this, [this] { ShowPlace(); });
        connect(m_browse, &QPushButton::clicked, this, [this] {
            if (auto const path = QFileDialog::getExistingDirectory(this, tr("Browse For Folder"), QStandardPaths::writableLocation(QStandardPaths::PicturesLocation)); !path.isEmpty()) {
                AddPlace(path);
                ShowPlace();
            }
        });
        connect(m_all, &QPushButton::clicked, this, [this] { SelectAll(true); });
        connect(m_none, &QPushButton::clicked, this, [this] { SelectAll(false); });
        connect(m_mode, &QComboBox::activated, this, [this] { Try(); });
        connect(m_interval, &QComboBox::activated, this, [this] { Try(); });
        connect(m_shuffle, &QCheckBox::clicked, this, [this] { Try(); });
        connect(&m_loads, &QTimer::timeout, this, [this] {
            if (m_toLoad.isEmpty())
                m_loads.stop();
            else if (auto const choice = m_toLoad.takeFirst())
                choice->Load();
        });
        ShowPlace();
    }
    ~BackgroundPage() override
    {
        if (!m_isDone)
            Restore();
    }
    bool HasPane() const override { return false; }

private:
    void AddPlace(QString const& path)
    {
        int index = m_place->findData(path);
        if (index < 0) {
            m_place->addItem(path, path);
            index = m_place->count() - 1;
        }
        m_place->setCurrentIndex(index);
    }

    void ShowPlace()
    {
        m_loads.stop();
        m_toLoad.clear();
        m_choices.clear();
        m_headings.clear();
        auto* list = new QWidget;
        list->setBackgroundRole(QPalette::Base);
        list->setAutoFillBackground(true);
        auto const place = m_place->currentData().toString();
        auto const add = [&](QString const& path, QColor const& color = {}) {
            auto* choice = new Choice(path, color, list);
            choice->chosen = [this, choice](bool only) { Choose(*choice, only); };
            choice->setChecked(path.isEmpty() ? m_chosen.isEmpty() && color == Color() : m_chosen.contains(path));
            m_choices.last().append(choice);
            if (!path.isEmpty())
                m_toLoad << choice;
        };
        auto const heading = [&](QString const& name) {
            auto* label = new QLabel(name, list);
            auto palette = label->palette();
            palette.setColor(QPalette::WindowText, QColor(30, 57, 145));
            label->setPalette(palette);
            m_headings << label;
            m_choices << QList<Choice*> {};
        };
        if (place == QLatin1String("#")) {
            heading(tr("Solid Colors"));
            for (auto const* color : { "#000000", "#3a6ea5", "#004e98", "#1d5f7a", "#5c93b1", "#0a59f7", "#008080", "#2e8b57", "#4a7c3f", "#808000", "#a37b2c", "#c86a1c", "#a52a2a", "#7a1f3d", "#6b4a8f", "#4b3b6e", "#5a5a5a", "#808080", "#c0c0c0", "#ffffff" })
                add({}, QColor(QLatin1String(color)));
        } else if (place.isEmpty()) {
            // By the folders that the original has
            static constexpr struct {
                char const* name;
                int first;
                int last;
            } groups[] = { { QT_TRANSLATE_NOOP("Vitre::SettingsPage", "Windows"), 0, 0 }, { QT_TRANSLATE_NOOP("Vitre::SettingsPage", "Architecture"), 13, 18 }, { QT_TRANSLATE_NOOP("Vitre::SettingsPage", "Characters"), 19, 24 }, { QT_TRANSLATE_NOOP("Vitre::SettingsPage", "Landscapes"), 7, 12 }, { QT_TRANSLATE_NOOP("Vitre::SettingsPage", "Nature"), 1, 6 }, { QT_TRANSLATE_NOOP("Vitre::SettingsPage", "Scenes"), 25, 30 } };
            for (auto const& group : groups) {
                QStringList paths;
                for (int i = group.first; i <= group.last; ++i) {
                    if (auto const path = XdgPaths::FindResource("Wallpapers/img" + std::to_string(i) + ".jpg"))
                        paths << QString::fromStdString(path->string());
                }
                if (paths.isEmpty())
                    continue;
                heading(tr("%1 (%2)").arg(tr(group.name)).arg(paths.size()));
                for (auto const& path : std::as_const(paths))
                    add(path);
            }
        } else {
            QStringList paths;
            for (auto const& file : QDir(place).entryInfoList({ QStringLiteral("*.png"), QStringLiteral("*.jpg"), QStringLiteral("*.jpeg"), QStringLiteral("*.bmp"), QStringLiteral("*.webp") }, QDir::Files | QDir::Readable, QDir::Name | QDir::IgnoreCase))
                paths << file.absoluteFilePath();
            heading(tr("%1 (%2)").arg(QDir(place).dirName()).arg(paths.size()));
            for (auto const& path : paths.mid(0, 500))
                add(path);
        }
        m_area->setWidget(list);
        Arrange();
        list->show();
        m_loads.start(0);
        Update();
    }

    QColor Color() const { return QColor(QString::fromStdString(Settings().Get("Desktop", "Color").value_or("#3a6ea5"))); }

    void Choose(Choice& choice, bool only)
    {
        if (choice.Path().isEmpty()) {
            m_chosen.clear();
            m_color = choice.Color();
        } else if (only) {
            m_chosen = { choice.Path() };
        } else if (m_chosen.contains(choice.Path())) {
            if (m_chosen.size() > 1)
                m_chosen.removeAll(choice.Path());
        } else {
            m_chosen << choice.Path();
        }
        Update();
        Try();
    }

    void SelectAll(bool isOn)
    {
        auto const first = m_chosen.isEmpty() ? QString() : m_chosen.first();
        m_chosen.clear();
        for (auto const& group : std::as_const(m_choices)) {
            for (auto const* choice : group) {
                if (!choice->Path().isEmpty() && (isOn || m_chosen.isEmpty()))
                    m_chosen << (isOn || first.isEmpty() ? choice->Path() : first);
            }
        }
        Update();
        Try();
    }

    void Update()
    {
        bool const isColor = m_place->currentData().toString() == QLatin1String("#");
        for (auto const& group : std::as_const(m_choices)) {
            for (auto* choice : group)
                choice->setChecked(choice->Path().isEmpty() ? m_chosen.isEmpty() && choice->Color() == (m_color.isValid() ? m_color : Color()) : m_chosen.contains(choice->Path()));
        }
        bool const isShow = m_chosen.size() > 1;
        for (QWidget* widget : { static_cast<QWidget*>(m_interval), static_cast<QWidget*>(m_shuffle), static_cast<QWidget*>(m_every) })
            widget->setEnabled(isShow);
        for (QWidget* widget : { static_cast<QWidget*>(m_mode), static_cast<QWidget*>(m_all), static_cast<QWidget*>(m_none) })
            widget->setEnabled(!isColor);
    }

    // All of the screen shows it at once.
    void Try()
    {
        auto settings = Settings();
        settings.Set("Desktop", "Wallpaper", m_chosen.isEmpty() ? "" : m_chosen.first().toStdString());
        settings.Set("Desktop", "WallpaperMode", m_mode->currentData().toString().toStdString());
        if (m_color.isValid())
            settings.Set("Desktop", "Color", m_color.name().toStdString());
        if (m_chosen.size() > 1) {
            QStringList slides;
            for (auto const& path : std::as_const(m_chosen))
                slides << QString(path).replace(QLatin1Char('%'), QLatin1String("%25")).replace(QLatin1Char(','), QLatin1String("%2C"));
            settings.Set("Desktop", "Slides", slides.join(QLatin1Char(',')).toStdString());
            settings.Set("Desktop", "SlideInterval", std::to_string(m_interval->currentData().toInt()));
            settings.Set("Desktop", "Shuffle", m_shuffle->isChecked() ? "true" : "false");
        } else {
            settings.Remove("Desktop", "Slides");
        }
        Save(settings);
        m_isChanged = true;
    }

    void Restore()
    {
        if (!std::exchange(m_isChanged, false))
            return;
        auto settings = Settings();
        for (auto const* key : { "Wallpaper", "WallpaperMode", "Color", "Slides", "SlideInterval", "Shuffle" }) {
            if (auto const value = m_before.Get("Desktop", key))
                settings.Set("Desktop", key, *value);
            else
                settings.Remove("Desktop", key);
        }
        Save(settings);
    }

    void Arrange()
    {
        auto* list = m_area->widget();
        if (!list)
            return;
        int const wide = m_area->width() - 20;
        int const columns = std::max(1, (wide - 16) / 120);
        int y = 8;
        for (int group = 0; group < m_choices.size(); ++group) {
            m_headings[group]->move(12, y);
            m_headings[group]->adjustSize();
            y += 24;
            for (int i = 0; i < m_choices[group].size(); ++i)
                m_choices[group][i]->move(10 + i % columns * 120, y + i / columns * 86);
            y += (int(m_choices[group].size()) + columns - 1) / columns * 86 + 6;
        }
        list->resize(wide, y);
    }

    void resizeEvent(QResizeEvent* event) override
    {
        SettingsPage::resizeEvent(event);
        int const foot = height() - 52;
        // At most that wide, and then in the middle
        int const wide = std::min(826, width() - 46);
        int const left = std::max(23, (width() - wide) / 2);
        for (auto* child : findChildren<QWidget*>(Qt::FindDirectChildrenOnly)) {
            if (!child->property("vitreX").isValid())
                child->setProperty("vitreX", child->x());
            if (child != m_accept && child != m_cancel && child != m_apply)
                child->move(child->property("vitreX").toInt() + left - 23, child->y());
        }
        if (width() > 872) {
            int const back = left + wide - m_cancel->geometry().right() - 1;
            m_cancel->move(m_cancel->x() + back, m_cancel->y());
            m_accept->move(m_accept->x() + back, m_accept->y());
        }
        m_none->setGeometry(left + wide - 80, 70, 80, 23);
        m_all->setGeometry(left + wide - 168, 70, 80, 23);
        m_area->setGeometry(left, 102, wide, std::max(100, foot - 58 - 102));
        m_position->move(left, foot - 50);
        m_mode->setGeometry(left, foot - 31, 130, 23);
        m_every->move(left + 157, foot - 50);
        m_interval->setGeometry(left + 157, foot - 31, 130, 23);
        m_shuffle->adjustSize();
        m_shuffle->move(left + 301, foot - 28);
        Arrange();
    }

    void Accept() override
    {
        m_isDone = true;
        SettingsPage::Accept();
    }
    void Cancel() override
    {
        Restore();
        m_isDone = true;
        SettingsPage::Cancel();
    }

    ConfigFile m_before;
    QStringList m_chosen;
    QColor m_color;
    QComboBox* m_place;
    QPushButton* m_browse;
    QPushButton* m_all;
    QPushButton* m_none;
    QScrollArea* m_area;
    QList<QLabel*> m_headings;
    QList<QList<Choice*>> m_choices;
    QList<QPointer<Choice>> m_toLoad;
    QTimer m_loads;
    QLabel* m_position;
    QComboBox* m_mode;
    QLabel* m_every;
    QComboBox* m_interval;
    QCheckBox* m_shuffle;
    bool m_isChanged { false };
    bool m_isDone { false };
};

}

SettingsPage* MakeDisplayPage(QString const& page, QWidget* parent)
{
    if (page == QLatin1String("Display"))
        return new DisplayPage(parent);
    if (page == QLatin1String("ScreenResolution"))
        return new ResolutionPage(parent);
    if (page == QLatin1String("DesktopBackground"))
        return new BackgroundPage(parent);
    return nullptr;
}

}
