// SPDX-License-Identifier: BSD-2-Clause
#include "OpenWithDialog.h"

#include "Launcher.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreWayland/ShellClient.h>

#include <QCheckBox>
#include <QFileDialog>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QStyledItemDelegate>
#include <QTimer>

#include <algorithm>
#include <functional>

namespace Vitre {

static constexpr int s_idRole = Qt::UserRole;
static constexpr int s_kindRole = Qt::UserRole + 1;    // what stands below the name
static constexpr int s_headingRole = Qt::UserRole + 2; // the name of a group, or empty for some space

namespace {

// As in Windows Vista and 7: tiles in two columns, below the names of groups
class ProgramTiles final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    static constexpr int Column = 236;
    static constexpr int Row = 43;
    std::function<bool()> isFolded;

    QSize sizeHint(QStyleOptionViewItem const&, QModelIndex const& index) const override
    {
        auto const heading = index.data(s_headingRole);
        if (!heading.isValid())
            return { Column, Row };
        auto const* list = static_cast<QListWidget const*>(parent());
        return { list->viewport()->width() - 2, heading.toString().isEmpty() ? 4 : 24 };
    }
    void paint(QPainter* painter, QStyleOptionViewItem const& option, QModelIndex const& index) const override
    {
        auto const area = option.rect;
        bool const isClassic = !ThemeWatcher::Instance().Current().GetSkin();
        auto const normal = option.palette.color(QPalette::Text);
        painter->save();
        if (auto const heading = index.data(s_headingRole); heading.isValid()) {
            if (auto const text = heading.toString(); !text.isEmpty()) {
                auto font = option.font;
                font.setPixelSize(12);
                painter->setFont(font);
                painter->setPen(isClassic ? normal : QColor(0, 51, 153));
                painter->drawText(area.adjusted(14, 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter, text);
                bool const folds = index.row() > 0;
                int const from = area.x() + 14 + painter->fontMetrics().horizontalAdvance(text) + 4;
                int const to = area.x() + (folds ? 515 : 529);
                painter->fillRect(from, area.y() + 11, to - from, 1, folds ? QColor(178, 193, 224) : QColor(216, 224, 239));
                for (int i = 0; folds && i < 4; ++i) {
                    int const y = area.y() + 10 + (isFolded() ? i : 3 - i);
                    painter->fillRect(area.x() + 524 + i, y, 2, 1, painter->pen().color());
                    painter->fillRect(area.x() + 529 - i, y, 2, 1, painter->pen().color());
                }
            }
            painter->restore();
            return;
        }
        QRect const tile(area.x() + 3, area.y(), 231, 41);
        bool const isSelected = option.state & QStyle::State_Selected;
        bool const isHot = option.state & QStyle::State_MouseOver;
        if (isClassic && isSelected) {
            painter->fillRect(tile, option.palette.highlight());
        } else if (isSelected || isHot) {
            QLinearGradient shine(tile.topLeft(), tile.bottomLeft());
            shine.setColorAt(0, isSelected ? QColor(242, 248, 255) : QColor(250, 252, 255));
            shine.setColorAt(1, isSelected ? QColor(208, 229, 255) : QColor(235, 243, 253));
            painter->setRenderHint(QPainter::Antialiasing);
            painter->setPen(isSelected ? QColor(132, 172, 221) : QColor(184, 214, 251));
            painter->setBrush(shine);
            painter->drawRoundedRect(QRectF(tile).adjusted(0.5, 0.5, -0.5, -0.5), 2, 2);
            painter->setRenderHint(QPainter::Antialiasing, false);
        }
        index.data(Qt::DecorationRole).value<QIcon>().paint(painter, tile.x() + 2, tile.y() + 4, 32, 32);
        auto const text = isClassic && isSelected ? option.palette.color(QPalette::HighlightedText) : normal;
        painter->setFont(option.font);
        int const width = tile.right() - tile.x() - 40;
        painter->setPen(text);
        painter->drawText(QRect(tile.x() + 37, tile.y() + 5, width, 16), Qt::AlignLeft | Qt::AlignVCenter, option.fontMetrics.elidedText(index.data().toString(), Qt::ElideRight, width));
        painter->setPen(isClassic ? text : QColor(128, 128, 128));
        painter->drawText(QRect(tile.x() + 37, tile.y() + 18, width, 16), Qt::AlignLeft | Qt::AlignVCenter, option.fontMetrics.elidedText(index.data(s_kindRole).toString(), Qt::ElideRight, width));
        painter->restore();
    }
};

}

// The measures are those of Windows 2000, which also asks for a description of
// the type here. Unix knows that already.
OpenWithDialog::OpenWithDialog(QString const& subject, std::vector<DesktopEntry> suitable, std::vector<DesktopEntry> all, QWidget* parent)
    : QDialog(parent)
    , m_suitable(std::move(suitable))
    , m_all(std::move(all))
    , m_isVista(XdgPaths::IsSince("Vista"))
    , m_list(new QListWidget(this))
    , m_default(new QCheckBox(this))
    , m_open(new QPushButton(tr("OK"), this))
{
    setWindowTitle(tr("Open With"));
    setWindowIcon(QIcon::fromTheme(QStringLiteral("system-run")));
    std::erase_if(m_all, [](auto const& entry) { return entry.hidden; });

    auto* cancel = new QPushButton(tr("Cancel"), this);
    auto* other = new QPushButton(m_isVista ? tr("&Browse...") : tr("O&ther..."), this);
    m_isVista ? LayOutLikeVista(subject, *cancel, *other) : LayOut(subject, *cancel, *other);
    cancel->setAutoDefault(false);
    other->setAutoDefault(false);
    m_open->setDefault(true);

    connect(m_open, &QPushButton::clicked, this, &QDialog::accept);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(other, &QPushButton::clicked, this, &OpenWithDialog::Browse);
    connect(m_list, &QListWidget::itemActivated, this, [this] {
        if (!Chosen().isEmpty())
            accept();
    });
    connect(m_list, &QListWidget::currentItemChanged, this, [this] { m_open->setEnabled(!Chosen().isEmpty()); });
    Fill();
    m_list->setFocus();
}

void OpenWithDialog::LayOut(QString const& subject, QPushButton& cancel, QPushButton& other)
{
    setFixedSize(322, 341);
    auto* icon = new QLabel(this);
    icon->setPixmap(QIcon::fromTheme(QStringLiteral("system-search"), windowIcon()).pixmap(32, 32));
    icon->setGeometry(12, 12, 32, 32);
    auto* text = new QLabel(this);
    text->setTextFormat(Qt::PlainText); // names can contain anything
    text->setWordWrap(true);
    text->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    auto const name = text->fontMetrics().elidedText(subject, Qt::ElideMiddle, 220);
    text->setText(subject.isEmpty() ? tr("Click the program you want to use.\nIf the program is not listed, click Other.")
                                    : tr("Click the program you want to use to open '%1'.\nIf the program is not listed, click Other.").arg(name));
    text->setGeometry(54, 13, 257, 42);
    auto* label = new QLabel(tr("&Choose the program you want to use:"), this);
    label->setBuddy(m_list);
    label->setGeometry(54, 63, 257, 16);
    m_list->setGeometry(54, 82, 257, 180);
    m_list->setIconSize({ 16, 16 });
    m_list->setUniformItemSizes(true);
    m_default->setGeometry(54, 270, 257, 17);
    m_default->hide();

    int x = 75;
    for (auto* button : { m_open, &cancel, &other }) {
        button->setGeometry(x, 307, 75, 23);
        x += 81;
    }
}

// Measured in Windows 7
void OpenWithDialog::LayOutLikeVista(QString const& subject, QPushButton& cancel, QPushButton& other)
{
    if (XdgPaths::IsSince("7"))
        setWindowTitle(tr("Open with"));
    setFixedSize(563, 440);
    MarkAsDialog(*this);
    auto* icon = new QLabel(this);
    icon->setPixmap(QIcon::fromTheme(QStringLiteral("system-search-files"), QIcon::fromTheme(QStringLiteral("system-search"), windowIcon())).pixmap(32, 32));
    icon->setGeometry(12, 11, 32, 32);
    auto* text = new QLabel(subject.isEmpty() ? tr("Choose the program you want to use:") : tr("Choose the program you want to use to open this file:"), this);
    text->setGeometry(53, 10, 497, 16);
    if (!subject.isEmpty()) {
        (new QLabel(tr("File:"), this))->setGeometry(53, 36, 34, 16);
        auto* name = new QLabel(this);
        name->setTextFormat(Qt::PlainText);
        name->setText(name->fontMetrics().elidedText(subject, Qt::ElideMiddle, 460));
        name->setGeometry(89, 36, 461, 16);
    }
    m_list->setGeometry(9, 59, 542, 276);
    m_list->setFlow(QListView::LeftToRight);
    m_list->setWrapping(true);
    m_list->setResizeMode(QListView::Adjust);
    m_list->setSpacing(0);
    m_list->setIconSize({ 32, 32 });
    m_list->setMouseTracking(true);
    m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_list->setAccessibleName(tr("Programs"));
    auto* tiles = new ProgramTiles(m_list);
    tiles->isFolded = [this] { return m_isFolded; };
    m_list->setItemDelegate(tiles);
    connect(m_list, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        if (m_list->row(item) > 0 && item->data(s_headingRole).isValid()) {
            m_isFolded = !m_isFolded;
            QTimer::singleShot(0, this, &OpenWithDialog::Fill); // not while it tells of the click
        }
    });
    m_default->setGeometry(9, 342, 460, 18);
    m_default->hide();
    other.setGeometry(478, 344, 73, 21);
    m_open->setGeometry(397, 409, 73, 21);
    cancel.setGeometry(478, 409, 73, 21);
}

void OpenWithDialog::Fill()
{
    auto const chosen = Chosen();
    m_list->clear();
    auto const isKnown = [this](QString const& id) {
        for (int i = 0; i < m_list->count(); ++i) {
            if (m_list->item(i)->data(s_idRole) == id)
                return true;
        }
        return false;
    };
    auto const addHeading = [this](QString const& text) {
        auto* item = new QListWidgetItem(m_list);
        item->setData(s_headingRole, text);
        item->setFlags(text.isEmpty() ? Qt::NoItemFlags : Qt::ItemIsEnabled);
    };
    bool const hasGroups = m_isVista && !(m_added.empty() && m_suitable.empty());
    if (m_isVista)
        addHeading(hasGroups ? tr("Recommended Programs") : QString());
    for (auto const* programs : { &m_added, &m_suitable, &m_all }) {
        if (hasGroups && programs == &m_all) {
            addHeading(tr("Other Programs"));
            if (m_isFolded)
                break;
        }
        for (auto const& entry : *programs) {
            auto const id = QString::fromStdString(entry.id);
            if (isKnown(id))
                continue;
            auto* item = new QListWidgetItem(Launcher::IconFor(&entry), QString::fromStdString(entry.name), m_list);
            item->setData(s_idRole, id);
            item->setData(s_kindRole, QString::fromStdString(entry.comment));
            item->setToolTip(QString::fromStdString(entry.comment).toHtmlEscaped());
        }
    }
    // Any other is only there for the user to pick it.
    m_list->setCurrentRow(m_suitable.empty() && m_added.empty() ? -1 : m_isVista ? 1 : 0);
    m_open->setEnabled(!Chosen().isEmpty());
    Select(chosen);
}

void OpenWithDialog::Browse()
{
    auto const path = QFileDialog::getOpenFileName(this, tr("Open With"), QStringLiteral("/usr/bin"), tr("Programs (*)"));
    if (path.isEmpty())
        return;
    auto const entry = Launcher::AddProgram(QFileInfo(path));
    if (!entry) {
        QMessageBox::warning(this, windowTitle(), tr("\"%1\" is not a program.").arg(QFileInfo(path).fileName()));
        return;
    }
    m_added.insert(m_added.begin(), *entry);
    Fill();
    Select(QString::fromStdString(entry->id));
    m_list->setFocus();
}

void OpenWithDialog::OfferDefault(QString const& typeName, bool checked)
{
    m_default->setText(m_isVista ? tr("&Always use the selected program to open this kind of file") : tr("&Always use this program to open these files"));
    m_default->setToolTip(tr("Files of the type \"%1\"").arg(typeName).toHtmlEscaped());
    m_default->setChecked(checked);
    m_default->show();
}

void OpenWithDialog::SetSuitable(std::vector<DesktopEntry> programs)
{
    m_suitable = std::move(programs);
    Fill();
}

void OpenWithDialog::Select(QString const& id)
{
    for (int i = 0; i < m_list->count(); ++i) {
        if (m_list->item(i)->data(s_idRole) == id)
            m_list->setCurrentRow(i);
    }
}

QString OpenWithDialog::Chosen() const { return m_list->currentItem() ? m_list->currentItem()->data(s_idRole).toString() : QString(); }

bool OpenWithDialog::IsDefault() const { return m_default->isChecked(); }

}
