// SPDX-License-Identifier: BSD-2-Clause
#include "Toolbars.h"

#include "Dialogs.h"
#include "Look.h"

#include <LibVitreQtTheme/SoftText.h>

#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QMenu>
#include <QMouseEvent>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>

namespace Vitre {

static QString const s_address = QStringLiteral("Address");
static QString const s_links = QStringLiteral("Links");
static QString const s_desktop = QStringLiteral("Desktop");
static constexpr int s_most = 200; // files in a menu

static void OpenPlace(QString const& path) { Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/FileManager"), path }); }

static QString Escaped(QString text) { return text.replace(QLatin1Char('&'), QLatin1String("&&")); }

// Folders fill themselves when they are about to open.
static void FillWith(QMenu& menu, Launcher& launcher, QString const& path)
{
    menu.clear();
    auto const files = QDir(path).entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot, QDir::Name | QDir::DirsFirst | QDir::IgnoreCase);
    for (auto const& file : files.first(std::min<qsizetype>(files.size(), s_most))) {
        if (file.isDir()) {
            auto* below = menu.addMenu(QIcon::fromTheme(QStringLiteral("folder")), Escaped(file.fileName()));
            QObject::connect(below, &QMenu::aboutToShow, below, [below, &launcher, path = file.filePath()] { FillWith(*below, launcher, path); });
            continue;
        }
        auto const* entry = file.suffix() == QLatin1String("desktop") ? launcher.Find(file.fileName()) : nullptr;
        auto name = entry ? QString::fromStdString(entry->name) : file.fileName();
        menu.addAction(Launcher::IconForFile(file), Escaped(name), &menu, [&launcher, file] { launcher.OpenFile(file); });
    }
    if (menu.isEmpty())
        menu.addAction(QCoreApplication::translate("Vitre::Toolbars", "(Empty)"))->setEnabled(false);
}

namespace {

// A name, and an arrow that opens what is in it
class FolderBand final : public QWidget {
public:
    FolderBand(QString name, std::function<void(QMenu&)> fill, QWidget* parent)
        : QWidget(parent)
        , m_name(std::move(name))
        , m_fill(std::move(fill))
    {
        setAccessibleName(m_name);
        setAttribute(Qt::WA_Hover);
        setFixedWidth(fontMetrics().horizontalAdvance(m_name) + 31);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        QtCanvas canvas(painter);
        QRect const arrow = Arrow();
        if (underMouse() && arrow.adjusted(0, 0, 0, height()).contains(mapFromGlobal(QCursor::pos())))
            ThemeWatcher::Instance().Current().GetSkin()->Draw(canvas, FromQRect(QRect(arrow.x(), 2, arrow.width(), height() - 4)), "traynotify::toolbar.button", 1);
        painter.setPen(Qt::white);
        DrawTextOnGlass(painter, QRect(9, 0, width(), height()), Qt::AlignLeft | Qt::AlignVCenter, m_name);
        for (int part = 0; part < 2; ++part) {
            for (int row = 0; row < 5; ++row)
                painter.fillRect(arrow.x() + 4 + 4 * part + (row < 3 ? row : 4 - row), std::max(2, height() / 2 - 12) + row, 2, 1, Qt::white);
        }
    }
    void mousePressEvent(QMouseEvent* event) override
    {
        if (event->button() != Qt::LeftButton) {
            event->ignore(); // the menu of the taskbar
            return;
        }
        auto* menu = new QMenu(this);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        m_fill(*menu);
        menu->popup(BesideTaskbar(*this, mapToGlobal(QPoint(Arrow().x(), 0)), menu->sizeHint()));
    }

private:
    QRect Arrow() const { return { width() - 19, 0, 17, height() }; }

    QString m_name;
    std::function<void(QMenu&)> m_fill;
};

class AddressBand final : public QWidget {
public:
    explicit AddressBand(Launcher& launcher, QWidget* parent)
        : QWidget(parent)
        , m_launcher(launcher)
        , m_text(new QLineEdit(this))
    {
        m_label = QCoreApplication::translate("Vitre::Toolbars", "Address");
        m_left = 9 + fontMetrics().horizontalAdvance(m_label) + 5;
        setFixedWidth(m_left + s_field + s_go + 3);
        m_text->setFrame(false);
        m_text->setAccessibleName(m_label);
        connect(m_text, &QLineEdit::returnPressed, this, [this] { Go(); });
    }

protected:
    void resizeEvent(QResizeEvent*) override
    {
        auto const field = Field();
        m_text->setGeometry(field.adjusted(2, 1, -s_go - 1, -1));
    }
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setPen(Qt::white);
        DrawTextOnGlass(painter, QRect(9, 0, m_left, height()), Qt::AlignLeft | Qt::AlignVCenter, m_label);
        auto const field = Field();
        painter.fillRect(field.adjusted(-1, -1, 1, 1), QColor(255, 255, 255, 110));
        painter.fillRect(field, QColor(65, 78, 92));
        painter.fillRect(field.adjusted(1, 1, -1, -1), Qt::white);
        painter.fillRect(field.right() - s_go, field.y(), 1, field.height(), QColor(65, 78, 92));
        QIcon::fromTheme(QStringLiteral("vitre32-refresh"), QIcon::fromTheme(QStringLiteral("go-jump"))).paint(&painter, field.right() - s_go + 4, field.center().y() - 7, 16, 16);
    }
    void mousePressEvent(QMouseEvent* event) override
    {
        if (event->button() == Qt::LeftButton && Field().contains(event->position().toPoint()))
            Go();
        else
            event->ignore();
    }

private:
    static constexpr int s_field = 208;
    static constexpr int s_go = 25;
    QRect Field() const { return { m_left, (height() - 22) / 2, s_field + s_go, 22 }; }
    void Go()
    {
        auto const text = m_text->text().trimmed();
        if (text.isEmpty())
            return;
        m_text->clear();
        RunText(m_launcher, text);
    }

    Launcher& m_launcher;
    QLineEdit* m_text;
    QString m_label;
    int m_left;
};

}

Toolbars::Toolbars(Launcher& launcher, QWidget* parent)
    : QWidget(parent)
    , m_launcher(launcher)
{
    auto* row = new QHBoxLayout(this);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(0);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Preferred);
    hide();
}

QStringList Toolbars::Shown()
{
    QStringList shown;
    for (auto const& name : QString::fromStdString(ReadSettings().Get("Taskbar", "Toolbars").value_or("")).split(QLatin1Char(','), Qt::SkipEmptyParts))
        shown << QUrl::fromPercentEncoding(name.toUtf8());
    return shown;
}

void Toolbars::Save(QStringList const& shown)
{
    QStringList names;
    for (auto const& name : shown)
        names << QString::fromLatin1(QUrl::toPercentEncoding(name, "/"));
    auto settings = ReadSettings();
    settings.Set("Taskbar", "Toolbars", names.join(QLatin1Char(',')).toStdString());
    settings.Save(XdgPaths::SettingsFile());
}

void Toolbars::Load()
{
    // At the side of the screen, there is no room for them.
    auto const shown = HasSevenLook() && !IsVerticalBar() ? Shown() : QStringList();
    if (shown == m_shown)
        return;
    m_shown = shown;
    qDeleteAll(findChildren<QWidget*>(Qt::FindDirectChildrenOnly));
    for (auto const& name : shown) {
        QWidget* band = nullptr;
        if (name == s_address)
            band = new AddressBand(m_launcher, this);
        else if (name == s_links)
            band = new FolderBand(tr("Links"), [](QMenu& menu) {
                auto const settings = ReadSettings();
                for (int i = 1; auto const place = settings.Get("Favorites", "Place" + std::to_string(i)); ++i) {
                    auto const path = QString::fromStdString(*place);
                    menu.addAction(QIcon::fromTheme(QStringLiteral("folder")), Escaped(QFileInfo(path).fileName()), &menu, [path] { OpenPlace(path); });
                }
                if (menu.isEmpty())
                    menu.addAction(tr("(Empty)"))->setEnabled(false);
            }, this);
        else if (name == s_desktop)
            band = new FolderBand(tr("Desktop"), [this](QMenu& menu) {
                FillWith(menu, m_launcher, QStandardPaths::writableLocation(QStandardPaths::DesktopLocation));
                auto* first = menu.actions().value(0);
                for (auto const& [icon, text, place] : { std::tuple { "user-home", tr("Documents"), QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) }, { "computer", tr("Computer"), QStringLiteral("computer:/") }, { "user-trash", tr("Recycle Bin"), QStringLiteral("trash:/") } }) {
                    auto* action = new QAction(QIcon::fromTheme(QLatin1String(icon)), text, &menu);
                    connect(action, &QAction::triggered, &menu, [place = place] { OpenPlace(place); });
                    menu.insertAction(first, action);
                }
                menu.insertSeparator(first);
            }, this);
        else if (QFileInfo(name).isDir())
            band = new FolderBand(QFileInfo(name).fileName(), [this, name](QMenu& menu) { FillWith(menu, m_launcher, name); }, this);
        if (band)
            layout()->addWidget(band);
    }
    setVisible(!shown.isEmpty());
}

void Toolbars::FillMenu(QMenu& menu)
{
    auto const shown = Shown();
    auto const add = [&](QString const& text, QString const& name) {
        auto* action = menu.addAction(text, this, [name] {
            auto now = Shown();
            if (!now.removeOne(name))
                now << name;
            Save(now);
        });
        action->setCheckable(true);
        action->setChecked(shown.contains(name));
    };
    add(tr("&Address"), s_address);
    add(tr("&Links"), s_links);
    add(tr("&Desktop"), s_desktop);
    for (auto const& name : shown) {
        if (name.startsWith(QLatin1Char('/')))
            add(Escaped(QFileInfo(name).fileName()), name);
    }
    menu.addSeparator();
    menu.addAction(tr("&New toolbar..."), this, &Toolbars::ChooseFolder, Qt::QueuedConnection);
}

void Toolbars::ChooseFolder()
{
    auto* dialog = new QFileDialog(nullptr, tr("New Toolbar - Choose a folder"), QDir::homePath());
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setFileMode(QFileDialog::Directory);
    connect(dialog, &QFileDialog::fileSelected, this, [](QString const& path) {
        auto now = Shown();
        if (!now.contains(path))
            Save(now << path);
    });
    dialog->open();
}

}
