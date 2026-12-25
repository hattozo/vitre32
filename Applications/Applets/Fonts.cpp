// SPDX-License-Identifier: BSD-2-Clause
#include "Widgets.h"

#include <LibVitreShell/FileDialog.h>
#include <LibVitreShell/HelpMenu.h>
#include <LibVitreShell/IconView.h>

#include <QApplication>
#include <QBoxLayout>
#include <QDir>
#include <QFileInfo>
#include <QFontDatabase>
#include <QMainWindow>
#include <QMenuBar>
#include <QMessageBox>
#include <QPainter>
#include <QProcess>
#include <QScrollArea>
#include <QStandardItemModel>
#include <QStandardPaths>
#include <QStatusBar>

namespace Vitre {

namespace {

QString OwnFonts() { return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/fonts"); }

// Why it failed, or nothing.
QString Install(QString const& file)
{
    QDir().mkpath(OwnFonts());
    auto const target = OwnFonts() + QLatin1Char('/') + QFileInfo(file).fileName();
    if (QFileInfo::exists(target))
        return QMainWindow::tr("The font is already installed.");
    if (int const id = QFontDatabase::addApplicationFont(file); id < 0)
        return QMainWindow::tr("It is not a valid font file.");
    else
        QFontDatabase::removeApplicationFont(id);
    if (!QFile::copy(file, target))
        return QMainWindow::tr("It could not be copied.");
    QProcess::startDetached(QStringLiteral("fc-cache"), { OwnFonts() });
    return {};
}

// The page of samples, as the font viewer of Windows has it.
class Sample final : public QWidget {
public:
    Sample(QString family, QString details)
        : m_family(std::move(family))
        , m_details(std::move(details))
    {
        auto palette = this->palette();
        palette.setColor(QPalette::Window, Qt::white);
        setPalette(palette);
        setAutoFillBackground(true);
        QPixmap probe(1, 1);
        QPainter painter(&probe);
        setFixedSize(Draw(painter));
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        Draw(painter);
    }

private:
    QSize Draw(QPainter& painter) const
    {
        painter.setPen(Qt::black);
        int y = 8;
        int width = 560;
        auto const line = [&](QString const& text, QFont const& font, int space) {
            QFontMetrics const metrics(font);
            painter.setFont(font);
            painter.drawText(8, y + metrics.ascent(), text);
            y += metrics.height() + space;
            width = std::max(width, metrics.horizontalAdvance(text) + 16);
        };
        auto title = font();
        title.setPixelSize(20);
        line(m_family, title, 2);
        line(m_details, font(), 6);
        painter.drawLine(8, y, 552, y);
        y += 8;
        QFont sample(m_family);
        sample.setPixelSize(20);
        line(QStringLiteral("abcdefghijklmnopqrstuvwxyz ABCDEFGHIJKLMNOPQRSTUVWXYZ"), sample, 2);
        line(QStringLiteral("1234567890.:,;(:*!?')"), sample, 6);
        painter.setPen(Qt::black);
        painter.drawLine(8, y, 552, y);
        y += 8;
        for (int const size : { 12, 18, 24, 36, 48, 60, 72 }) {
            auto small = font();
            painter.setFont(small);
            painter.drawText(8, y + QFontMetrics(small).ascent(), QString::number(size));
            QFont large(m_family);
            large.setPixelSize(size * 4 / 3);
            QFontMetrics const metrics(large);
            painter.setFont(large);
            auto const text = QStringLiteral("The quick brown fox jumps over the lazy dog. 1234567890");
            painter.drawText(36, y + metrics.ascent(), text);
            y += metrics.height() + 4;
            width = std::max(width, 36 + metrics.horizontalAdvance(text) + 8);
        }
        return { width, y + 8 };
    }
    QString m_family;
    QString m_details;
};

void ShowSample(QString const& family, QString const& details, QString const& file)
{
    auto* window = new QWidget;
    window->setAttribute(Qt::WA_DeleteOnClose);
    window->setWindowTitle(QMainWindow::tr("%1 (Font)").arg(family));
    window->setWindowIcon(QIcon::fromTheme(QStringLiteral("font-x-generic")));
    window->resize(600, 480);
    auto* layout = new QVBoxLayout(window);
    layout->setContentsMargins(6, 6, 6, 6);
    auto* row = new QHBoxLayout;
    auto* done = new QPushButton(QMainWindow::tr("&Done"));
    QObject::connect(done, &QPushButton::clicked, window, &QWidget::close);
    row->addWidget(done);
    if (!file.isEmpty()) {
        auto* install = new QPushButton(QMainWindow::tr("&Install"));
        row->addWidget(install);
        QObject::connect(install, &QPushButton::clicked, window, [window, install, file] {
            if (auto const error = Install(file); !error.isEmpty())
                QMessageBox::warning(window, QMainWindow::tr("Install Font"), error);
            else
                install->setText(QMainWindow::tr("Installed"));
            install->setEnabled(false);
        });
    }
    row->addStretch(1);
    layout->addLayout(row);
    auto* scroll = new QScrollArea;
    scroll->setWidget(new Sample(family, details));
    scroll->viewport()->setPalette(scroll->widget()->palette());
    layout->addWidget(scroll, 1);
    window->show();
}

class FontsWindow final : public QMainWindow {
    Q_OBJECT
public:
    FontsWindow()
        : m_view(new IconView(false))
        , m_model(new QStandardItemModel(this))
    {
        setAttribute(Qt::WA_DeleteOnClose);
        setWindowTitle(tr("Fonts"));
        setWindowIcon(QIcon::fromTheme(QStringLiteral("folder-fonts")));
        resize(640, 440);
        m_view->setModel(m_model);
        m_view->setEditTriggers(QAbstractItemView::NoEditTriggers);
        m_view->setAccessibleName(tr("Fonts"));
        setCentralWidget(m_view);
        connect(m_view, &QAbstractItemView::activated, this, [](QModelIndex const& index) { Open(index); });
        auto* file = menuBar()->addMenu(tr("&File"));
        auto* open = file->addAction(tr("&Open"), this, [this] { Open(m_view->currentIndex()); });
        file->addSeparator();
        file->addAction(tr("&Install New Font..."), this, [this] {
            FileDialog dialog(FileDialog::Mode::OpenSeveral, this);
            dialog.setWindowTitle(tr("Add Fonts"));
            dialog.SetFilters({ { tr("Fonts"), { "*.ttf", "*.otf", "*.ttc", "*.pfb" } } });
            if (dialog.exec() != QDialog::Accepted)
                return;
            for (auto const& path : dialog.Files()) {
                if (auto const error = Install(path); !error.isEmpty())
                    QMessageBox::warning(this, tr("Install Font"), QStringLiteral("%1: %2").arg(QFileInfo(path).fileName(), error));
                else
                    QFontDatabase::addApplicationFont(path);
            }
            Fill();
        });
        file->addAction(tr("Open &Your Fonts Folder"), this, [] {
            QDir().mkpath(OwnFonts());
            QProcess::startDetached(QCoreApplication::applicationDirPath() + QStringLiteral("/FileManager"), { OwnFonts() });
        });
        file->addSeparator();
        file->addAction(tr("&Close"), this, &QWidget::close);
        connect(file, &QMenu::aboutToShow, this, [this, open] { open->setEnabled(m_view->currentIndex().isValid()); });
        AddHelpMenu(*this, tr("Fonts"));
        Fill();
    }

private:
    static void Open(QModelIndex const& index)
    {
        if (!index.isValid())
            return;
        auto const family = index.data().toString();
        ShowSample(family, tr("Styles: %1").arg(QFontDatabase::styles(family).join(QStringLiteral(", "))), {});
    }
    void Fill()
    {
        m_model->clear();
        auto const icon = QIcon::fromTheme(QStringLiteral("font-x-generic"));
        for (auto const& family : QFontDatabase::families()) {
            if (QFontDatabase::isPrivateFamily(family))
                continue;
            m_model->appendRow(new QStandardItem(icon, family));
        }
        statusBar()->showMessage(tr("%1 font(s)").arg(m_model->rowCount()));
    }
    IconView* m_view;
    QStandardItemModel* m_model;
};

}

void ShowFonts(QString const& file)
{
    if (file.isEmpty()) {
        (new FontsWindow)->show();
        return;
    }
    int const id = QFontDatabase::addApplicationFont(file);
    auto const families = QFontDatabase::applicationFontFamilies(id);
    if (families.isEmpty()) {
        QMessageBox::warning(nullptr, FontsWindow::tr("Fonts"), FontsWindow::tr("\"%1\" is not a valid font file.").arg(QFileInfo(file).fileName()));
        QMetaObject::invokeMethod(qApp, &QCoreApplication::quit, Qt::QueuedConnection);
        return;
    }
    ShowSample(families.first(), FontsWindow::tr("File size: %1 KB").arg(QFileInfo(file).size() / 1024), file);
}

}

#include "Fonts.moc"
