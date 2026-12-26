// SPDX-License-Identifier: BSD-2-Clause
// "Game Controllers", with a page that shows what the chosen one does. It reads Linux'
// own devices for joysticks, which everybody may.
#include "Widgets.h"

#include <LibVitreWayland/ShellClient.h>

#include <QCoreApplication>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QGroupBox>
#include <QHeaderView>
#include <QPainter>
#include <QSocketNotifier>
#include <QTimer>
#include <QTreeWidget>

#include <array>
#include <cerrno>
#include <cstdint>
#include <fcntl.h>
#include <unistd.h>

namespace Vitre {

namespace {

QString Tr(char const* text) { return QCoreApplication::translate("Vitre::GameControllers", text); }

struct Controller {
    QString path;
    QString name;
};

QList<Controller> Find()
{
    QList<Controller> found;
    for (auto const& name : QDir(QStringLiteral("/dev/input")).entryList({ QStringLiteral("js*") }, QDir::System, QDir::Name)) {
        QFile file(QStringLiteral("/sys/class/input/%1/device/name").arg(name));
        found << Controller { QStringLiteral("/dev/input/") + name, file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()).trimmed() : name };
    }
    return found;
}

// The first two axes as a cross, the others as bars, and the buttons as lamps
class TestView final : public QWidget {
public:
    TestView(QString const& path, QWidget* parent)
        : QWidget(parent)
        , m_fd(::open(QFile::encodeName(path).constData(), O_RDONLY | O_NONBLOCK | O_CLOEXEC))
    {
        if (m_fd < 0)
            return;
        auto* notifier = new QSocketNotifier(m_fd, QSocketNotifier::Read, this);
        connect(notifier, &QSocketNotifier::activated, this, [this, notifier] {
            // As in <linux/joystick.h>
            struct {
                std::uint32_t time;
                std::int16_t value;
                std::uint8_t type;
                std::uint8_t number;
            } event;
            static_assert(sizeof event == 8);
            for (;;) {
                auto const size = ::read(m_fd, &event, sizeof event);
                if (size != sizeof event) {
                    if (size == 0 || (size < 0 && errno != EAGAIN && errno != EINTR))
                        notifier->setEnabled(false); // it was taken out
                    break;
                }
                int const type = event.type & 0x7f;
                if (type == 1 && event.number < m_buttons.size()) {
                    m_buttons[event.number] = event.value != 0;
                    m_buttonCount = std::max(m_buttonCount, event.number + 1);
                } else if (type == 2 && event.number < m_axes.size()) {
                    m_axes[event.number] = event.value / 32767.0;
                    m_axisCount = std::max(m_axisCount, event.number + 1);
                }
            }
            update();
        });
    }
    ~TestView() override
    {
        if (m_fd >= 0)
            ::close(m_fd);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        auto const text = palette().color(QPalette::WindowText);
        if (m_fd < 0) {
            painter.setPen(text);
            painter.drawText(rect(), Qt::AlignCenter, Tr("The controller could not be opened."));
            return;
        }
        painter.setPen(text);
        painter.drawText(QRect(12, 6, 200, 16), Qt::AlignLeft | Qt::AlignVCenter, Tr("X Axis / Y Axis"));
        QRect const field(12, 26, 100, 100);
        painter.setPen(palette().color(QPalette::Mid));
        painter.setBrush(palette().base());
        painter.drawRect(field);
        int const x = field.center().x() + qRound(m_axes[0] * 46);
        int const y = field.center().y() + qRound(m_axes[1] * 46);
        painter.setPen(text);
        painter.drawLine(x - 5, y, x + 5, y);
        painter.drawLine(x, y - 5, x, y + 5);
        for (int i = 2; i < std::min(m_axisCount, 8); ++i) {
            QRect const bar(180, 28 + (i - 2) * 18, 130, 11);
            painter.setPen(text);
            painter.drawText(QRect(126, bar.y() - 3, 52, 16), Qt::AlignLeft | Qt::AlignVCenter, Tr("Axis %1").arg(i + 1));
            painter.setPen(palette().color(QPalette::Mid));
            painter.setBrush(palette().base());
            painter.drawRect(bar);
            painter.fillRect(bar.x() + 1, bar.y() + 1, qRound((m_axes[i] + 1) / 2 * (bar.width() - 1)), bar.height() - 1, QColor(200, 30, 30));
        }
        painter.setPen(text);
        painter.drawText(QRect(12, 142, 200, 16), Qt::AlignLeft | Qt::AlignVCenter, Tr("Buttons"));
        painter.setRenderHint(QPainter::Antialiasing);
        for (int i = 0; i < std::min(m_buttonCount, 24); ++i) {
            QRect const lamp(12 + i % 12 * 26, 164 + i / 12 * 28, 21, 21);
            QRadialGradient light(lamp.center() - QPoint(3, 3), 14);
            light.setColorAt(0, m_buttons[i] ? QColor(255, 120, 110) : QColor(130, 30, 30));
            light.setColorAt(1, m_buttons[i] ? QColor(230, 10, 10) : QColor(70, 5, 5));
            painter.setPen(QColor(60, 60, 60));
            painter.setBrush(light);
            painter.drawEllipse(lamp);
            painter.setPen(Qt::white);
            painter.drawText(lamp, Qt::AlignCenter, QString::number(i + 1));
        }
    }

private:
    int m_fd;
    std::array<double, 16> m_axes {};
    std::array<bool, 64> m_buttons {};
    int m_axisCount { 0 };
    int m_buttonCount { 0 };
};

class ControllersWindow final : public QDialog {
public:
    ControllersWindow()
    {
        setAttribute(Qt::WA_DeleteOnClose);
        setWindowTitle(Tr("Game Controllers"));
        setWindowIcon(QIcon::fromTheme(QStringLiteral("game-controllers"), QIcon::fromTheme(QStringLiteral("input-gaming"))));
        setFixedSize(379, 293);
        MarkAsDialog(*this);
        auto* picture = new QLabel(this);
        picture->setPixmap(windowIcon().pixmap(32, 32));
        picture->setGeometry(12, 11, 32, 32);
        Text(this, Tr("These settings help you configure the game controllers installed on your computer."), 48, 11, 318, 32);
        (new QGroupBox(Tr("I&nstalled game controllers"), this))->setGeometry(12, 54, 356, 192);
        m_list = new QTreeWidget(this);
        m_list->setGeometry(22, 73, 336, 129);
        m_list->setRootIsDecorated(false);
        m_list->setHeaderLabels({ Tr("Controller"), Tr("Status") });
        m_list->header()->setStretchLastSection(true);
        m_list->setColumnWidth(0, 225);
        m_properties = Button(this, Tr("&Properties"), 262, 214, 96);
        auto* ok = Button(this, Tr("OK"), 295, 259, 73);
        ok->setDefault(true);
        connect(ok, &QPushButton::clicked, this, &QDialog::accept);
        connect(m_properties, &QPushButton::clicked, this, &ControllersWindow::Test);
        connect(m_list, &QTreeWidget::itemActivated, this, &ControllersWindow::Test);
        connect(m_list, &QTreeWidget::currentItemChanged, this, [this] { m_properties->setEnabled(m_list->currentItem()); });
        connect(&m_timer, &QTimer::timeout, this, &ControllersWindow::Look);
        m_timer.start(1000);
        Look();
    }

private:
    void Look()
    {
        auto const found = Find();
        QStringList paths;
        for (auto const& controller : found)
            paths << controller.path;
        if (m_isKnown && paths == m_paths)
            return;
        m_isKnown = true;
        m_paths = paths;
        m_list->clear();
        for (auto const& controller : found)
            (new QTreeWidgetItem(m_list, { controller.name, Tr("OK") }))->setData(0, Qt::UserRole, controller.path);
        m_list->setCurrentItem(m_list->topLevelItem(0));
        m_properties->setEnabled(m_list->currentItem());
    }
    void Test()
    {
        auto const* item = m_list->currentItem();
        if (!item)
            return;
        QDialog dialog(this);
        dialog.setWindowTitle(Tr("%1 properties").arg(item->text(0)));
        dialog.setFixedSize(350, 290);
        auto* view = new TestView(item->data(0, Qt::UserRole).toString(), &dialog);
        view->setGeometry(8, 8, 334, 232);
        auto* ok = Button(&dialog, Tr("OK"), 266, 256);
        ok->setDefault(true);
        connect(ok, &QPushButton::clicked, &dialog, &QDialog::accept);
        dialog.exec();
    }

    QTreeWidget* m_list;
    QPushButton* m_properties;
    QTimer m_timer;
    QStringList m_paths;
    bool m_isKnown { false };
};

}

void ShowGameControllers() { (new ControllersWindow)->show(); }

}
