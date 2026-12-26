// SPDX-License-Identifier: BSD-2-Clause
// The libraries and the Games of Windows 7, which are places of Explorer
#include "SettingsPages.h"

#include "VistaViews.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreShell/Launcher.h>
#include <LibVitreShell/Places.h>
#include <LibVitreShell/Usage.h>

#include <QCoreApplication>
#include <QDir>
#include <QLabel>
#include <QMouseEvent>
#include <QAbstractButton>
#include <QPainter>
#include <QStandardPaths>

#include <algorithm>
#include <functional>

namespace Vitre {

namespace {

// A large icon with its name and what it is
class Tile final : public QAbstractButton {
public:
    Tile(QIcon const& icon, QString const& name, QString below, QWidget* parent)
        : QAbstractButton(parent)
        , m_below(std::move(below))
    {
        setText(name);
        setIcon(icon);
        setAccessibleName(name);
        setCheckable(true);
        setAutoExclusive(true);
        setAttribute(Qt::WA_Hover);
        resize(250, 58);
    }
    std::function<void()> open;

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        DrawVistaSelection(painter, rect(), isChecked(), underMouse(), window()->isActiveWindow());
        icon().paint(&painter, 5, 5, 48, 48);
        painter.setPen(palette().color(QPalette::WindowText));
        QRect const area(58, m_below.isEmpty() ? 20 : 13, width() - 62, 17);
        painter.drawText(area, Qt::AlignLeft | Qt::AlignVCenter, fontMetrics().elidedText(text(), Qt::ElideRight, area.width()));
        painter.setPen(QColor(109, 109, 109));
        painter.drawText(area.translated(0, 16), Qt::AlignLeft | Qt::AlignVCenter, fontMetrics().elidedText(m_below, Qt::ElideRight, area.width()));
    }
    void mouseDoubleClickEvent(QMouseEvent* event) override
    {
        if (event->button() == Qt::LeftButton && open)
            open();
    }
    void keyPressEvent(QKeyEvent* event) override
    {
        if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && open)
            open();
        else
            QAbstractButton::keyPressEvent(event);
    }

private:
    QString m_below;
};

class LibrariesPage final : public SettingsPage {
public:
    explicit LibrariesPage(QWidget* parent)
        : SettingsPage(parent)
    {
        auto* title = AddTitle(tr("Libraries"), 20, 8);
        auto palette = title->palette();
        palette.setColor(QPalette::Link, QColor(0, 110, 18));
        title->setPalette(palette);
        auto* text = AddText(tr("Open a library to see your files and arrange them by folder, date, and other properties."), 20, 30, 620);
        palette = text->palette();
        palette.setColor(QPalette::Link, QColor(95, 95, 95));
        text->setForegroundRole(QPalette::Link); // the other one is that of the theme
        text->setPalette(palette);
        int number = 0;
        for (auto const place : { QStandardPaths::DocumentsLocation, QStandardPaths::MusicLocation, QStandardPaths::PicturesLocation, QStandardPaths::MoviesLocation }) {
            auto const path = QStandardPaths::writableLocation(place);
            if (!QDir(path).exists() || path == QDir::homePath())
                continue;
            auto* tile = new Tile(IconOfLibrary(path), NameOfPlace(path), tr("Library"), this);
            tile->move(16 + number % 2 * 254, 61 + number / 2 * 56);
            tile->open = [this, path] { Q_EMIT Chosen(path); }; // in this window
            ++number;
        }
        m_count = number;
    }
    bool HasPane() const override { return false; }
    int ItemCount() const override { return m_count; }

private:
    void paintEvent(QPaintEvent* event) override
    {
        SettingsPage::paintEvent(event);
        if (!ThemeWatcher::Instance().Current().GetSkin())
            return;
        QLinearGradient line(0, 0, width() - 14, 0);
        line.setColorAt(0, QColor(213, 232, 247));
        line.setColorAt(0.8, QColor(213, 232, 247));
        line.setColorAt(1, QColor(213, 232, 247, 0));
        QPainter(this).fillRect(QRect(2, 55, width() - 16, 1), line);
    }

    int m_count { 0 };
};

class GamesPage final : public SettingsPage {
public:
    explicit GamesPage(QWidget* parent)
        : SettingsPage(parent)
        , m_picture(new QLabel(this))
        , m_name(new QLabel(this))
        , m_text(new QLabel(this))
    {
        for (auto const& entry : m_launcher.Entries()) {
            if (entry.hidden || !entry.HasCategory("Game"))
                continue;
            auto const comment = QString::fromStdString(entry.comment);
            auto* tile = new Tile(Launcher::IconFor(&entry), QString::fromStdString(entry.name), entry.id.starts_with("org.vitre32.") ? tr("Microsoft Corporation") : comment, this);
            tile->open = [this, id = QString::fromStdString(entry.id)] {
                if (auto const* found = m_launcher.Find(id))
                    m_launcher.Launch(*found);
            };
            connect(tile, &QAbstractButton::clicked, this, [this, tile, comment] {
                m_picture->setPixmap(tile->icon().pixmap(128, 128));
                m_name->setText(tile->text());
                m_text->setText(comment);
                resizeEvent(nullptr);
            });
            m_tiles << tile;
        }
        std::ranges::sort(m_tiles, [](auto const* a, auto const* b) { return a->text().localeAwareCompare(b->text()) < 0; });
        m_heading = new QLabel(tr("Games (%1)").arg(m_tiles.size()), this);
        auto palette = m_heading->palette();
        palette.setColor(QPalette::Link, QColor(30, 57, 145));
        m_heading->setForegroundRole(QPalette::Link);
        m_heading->setPalette(palette);
        if (ThemeWatcher::Instance().Current().GetSkin()) {
            // Larger, and behind a small triangle
            auto used = font();
            used.setPixelSize(15);
            m_heading->setFont(used);
        }
        m_heading->move(21, 9);
        m_heading->adjustSize();
        m_picture->setPixmap(QIcon::fromTheme(QStringLiteral("games-explorer"), QIcon::fromTheme(QStringLiteral("applications-games"))).pixmap(128, 128));
        m_picture->setAlignment(Qt::AlignCenter);
        m_name->setAlignment(Qt::AlignCenter);
        auto large = font();
        large.setPixelSize(16);
        m_name->setFont(large);
        m_name->setWordWrap(true);
        m_text->setWordWrap(true);
        m_text->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
        m_text->setTextFormat(Qt::PlainText);
        m_name->setTextFormat(Qt::PlainText);
        if (m_tiles.isEmpty())
            m_text->setText(tr("No games were found on this computer."));
    }
    bool HasPane() const override { return false; }
    int ItemCount() const override { return int(m_tiles.size()); }
    int ContentHeight(int width) const override { return 40 + (int(m_tiles.size()) + Columns(width) - 1) / Columns(width) * 60 + 10; }

private:
    static constexpr int s_side = 200; // where the picture is
    static int Columns(int width) { return std::max(1, (width - s_side - 30) / 254); }

    void resizeEvent(QResizeEvent* event) override
    {
        if (event)
            SettingsPage::resizeEvent(event);
        int const columns = Columns(width());
        for (int i = 0; i < m_tiles.size(); ++i)
            m_tiles[i]->move(18 + i % columns * 254, 34 + i / columns * 60);
        int const left = width() - s_side;
        m_picture->setGeometry(left + 10, 24, s_side - 20, 132);
        m_name->setGeometry(left + 10, 162, s_side - 20, 44);
        m_text->setGeometry(left + 14, 214, s_side - 28, 120);
        update();
    }
    void paintEvent(QPaintEvent* event) override
    {
        SettingsPage::paintEvent(event);
        if (!ThemeWatcher::Instance().Current().GetSkin())
            return;
        QPainter painter(this);
        QRect const side(width() - s_side, 0, s_side, height());
        painter.fillRect(side, QColor(241, 245, 251));
        painter.fillRect(side.x(), 0, 1, height(), QColor(214, 229, 245));
        for (int row = 0; row < 6; ++row)
            painter.fillRect(8 + 5 - row, m_heading->geometry().center().y() - 3 + row, row + 1, 1, QColor(60, 60, 60));
        int const from = m_heading->geometry().right() + 8;
        painter.fillRect(from, m_heading->geometry().center().y(), std::max(0, side.x() - 14 - from), 1, QColor(210, 224, 239));
    }

    Launcher m_launcher;
    QList<Tile*> m_tiles;
    QLabel* m_heading;
    QLabel* m_picture;
    QLabel* m_name;
    QLabel* m_text;
};

}

SettingsPage* MakePlacePage(QString const& page, QWidget* parent)
{
    if (page == QLatin1String("Libraries"))
        return new LibrariesPage(parent);
    if (page == QLatin1String("Games"))
        return new GamesPage(parent);
    return nullptr;
}

}
