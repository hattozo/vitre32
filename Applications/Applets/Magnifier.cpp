// SPDX-License-Identifier: BSD-2-Clause
// "Magnifier": the compositor enlarges all screens around the pointer, for as long as this
// runs. The window has the measures of Windows 7.
#include "Widgets.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreWayland/ShellClient.h>

#include <QAbstractButton>
#include <QCoreApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QTimer>
#include <QToolButton>

#include <algorithm>
#include <cstdint>
#include <utility>

namespace Vitre {

namespace {

QString Tr(char const* text) { return QCoreApplication::translate("Vitre::Magnifier", text); }

constexpr char s_section[] = "Magnifier";
constexpr int s_most = 1600;

// A blue disc with a plus or a minus
class RoundButton final : public QAbstractButton {
public:
    RoundButton(bool isPlus, QString const& name)
        : m_isPlus(isPlus)
    {
        setAccessibleName(name);
        setToolTip(name);
        setFixedSize(26, 26);
        setAttribute(Qt::WA_Hover);
        setAutoRepeat(true);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        // Those of Windows 7
        if (auto const icon = QIcon::fromTheme(m_isPlus ? QStringLiteral("magnifier-in") : QStringLiteral("magnifier-out")); !icon.isNull()) {
            icon.paint(&painter, rect().adjusted(1, 1, -1, -1).translated(isDown(), isDown()), Qt::AlignCenter, isEnabled() ? underMouse() ? QIcon::Active : QIcon::Normal : QIcon::Disabled);
            return;
        }
        painter.setRenderHint(QPainter::Antialiasing);
        QRectF const disc = QRectF(rect()).adjusted(2.5, 2.5, -2.5, -2.5);
        QLinearGradient fill(0, 0, 0, height());
        bool const isLit = isEnabled() && underMouse();
        fill.setColorAt(0, isEnabled() ? QColor(isDown() ? 40 : isLit ? 120 : 92, isDown() ? 100 : isLit ? 180 : 150, 220) : QColor(200, 205, 210));
        fill.setColorAt(1, isEnabled() ? QColor(24, 78, isLit ? 190 : 160) : QColor(170, 175, 180));
        painter.setBrush(fill);
        painter.setPen(isEnabled() ? QColor(16, 56, 120) : QColor(150, 155, 160));
        painter.drawEllipse(disc);
        painter.setRenderHint(QPainter::Antialiasing, false);
        QPoint const middle = rect().center();
        painter.fillRect(middle.x() - 4, middle.y(), 10, 2, Qt::white);
        if (m_isPlus)
            painter.fillRect(middle.x(), middle.y() - 4, 2, 10, Qt::white);
        if (hasFocus()) {
            painter.setBrush(Qt::NoBrush);
            painter.setPen(QPen(palette().color(QPalette::WindowText), 1, Qt::DotLine));
            painter.drawRect(rect().adjusted(0, 0, -1, -1));
        }
    }

private:
    bool m_isPlus;
};

class MagnifierWindow final : public QWidget {
public:
    MagnifierWindow()
        : m_shell(this)
        , m_less(new RoundButton(false, Tr("Zoom out")))
        , m_more(new RoundButton(true, Tr("Zoom in")))
        , m_label(new QLabel)
    {
        setAttribute(Qt::WA_DeleteOnClose);
        setWindowTitle(Tr("Magnifier"));
        setWindowIcon(QIcon::fromTheme(QStringLiteral("magnifier"), QIcon::fromTheme(QStringLiteral("zoom-in"))));
        setWindowFlag(Qt::WindowMaximizeButtonHint, false);
        auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
        m_zoom = std::clamp(settings.GetInt(s_section, "Zoom").value_or(200), 100, s_most);
        m_step = std::clamp(settings.GetInt(s_section, "Increment").value_or(100), 25, 400);
        auto* row = new QHBoxLayout(this);
        row->setContentsMargins(8, 4, 8, 4);
        row->setSpacing(4);
        row->addWidget(m_less);
        row->addWidget(m_more);
        m_label->setMinimumWidth(m_label->fontMetrics().horizontalAdvance(QStringLiteral("1600%")) + 6);
        m_label->setAlignment(Qt::AlignCenter);
        row->addWidget(m_label);
        auto* options = new QToolButton;
        options->setText(Tr("Options"));
        options->setAutoRaise(true);
        options->setPopupMode(QToolButton::InstantPopup);
        auto* menu = new QMenu(options);
        auto* steps = menu->addMenu(Tr("Zoom &increment"));
        for (int const step : { 25, 50, 100, 200 }) {
            auto* action = steps->addAction(QStringLiteral("%1%").arg(step), this, [this, step] {
                m_step = step;
                Save();
            });
            action->setCheckable(true);
            connect(steps, &QMenu::aboutToShow, action, [this, action, step] { action->setChecked(m_step == step); });
        }
        menu->addAction(Tr("&Normal size"), this, [this] { SetZoom(100); });
        menu->addSeparator();
        menu->addAction(Tr("&Keyboard"), this, [this] { QMessageBox::information(this, Tr("Magnifier"), Tr("Windows key and +\tZoom in\nWindows key and -\tZoom out\nWindows key and Esc\tExit Magnifier")); });
        options->setMenu(menu);
        row->addWidget(options);
        connect(m_less, &QAbstractButton::clicked, this, [this] { SetZoom(m_zoom - m_step); });
        connect(m_more, &QAbstractButton::clicked, this, [this] { SetZoom(m_zoom + m_step); });
        layout()->setSizeConstraint(QLayout::SetFixedSize);
        // Those of the original, for as long as this runs
        static constexpr std::uint32_t super = 8;
        static constexpr std::uint32_t shift = 1;
        int id = 0;
        for (auto const& [modifiers, key] : { std::pair { super, 0x3du }, { super | shift, 0x2bu }, { super, 0xffabu }, { super, 0x2du }, { super, 0xffadu }, { super, 0xff1bu } })
            m_shell.GrabKey(id++, modifiers, key);
        connect(&m_shell, &ShellClient::KeyChanged, this, [this](int id, bool isPressed) {
            if (!isPressed)
                return;
            // The first three enlarge, and the last one ends it.
            id == 5 ? void(close()) : SetZoom(m_zoom + (id < 3 ? m_step : -m_step));
        });
        // The list of what the compositor can do comes first.
        QTimer::singleShot(0, this, [this] { SetZoom(m_zoom); });
        Show();
    }

private:
    void SetZoom(int percent)
    {
        m_zoom = std::clamp(percent, 100, s_most);
        if (!m_shell.SetMagnification(m_zoom))
            m_label->setToolTip(Tr("This desktop can't enlarge the screen."));
        Show();
        Save();
    }
    void Show()
    {
        m_label->setText(QStringLiteral("%1%").arg(m_zoom));
        m_less->setEnabled(m_zoom > 100);
        m_more->setEnabled(m_zoom < s_most);
    }
    void Save()
    {
        auto settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
        if (m_zoom > 100) // or it would do nothing the next time
            settings.Set(s_section, "Zoom", std::to_string(m_zoom));
        settings.Set(s_section, "Increment", std::to_string(m_step));
        settings.Save(XdgPaths::SettingsFile());
    }

    ShellClient m_shell;
    RoundButton* m_less;
    RoundButton* m_more;
    QLabel* m_label;
    int m_zoom { 200 };
    int m_step { 100 };
};

}

void ShowMagnifier() { (new MagnifierWindow)->show(); }

}
