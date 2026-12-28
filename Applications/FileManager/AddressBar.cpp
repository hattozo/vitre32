// SPDX-License-Identifier: BSD-2-Clause
#include "AddressBar.h"

#include "BandLines.h"
#include "BarButton.h"
#include "FolderTree.h"

#include <LibVitreShell/Banner.h>
#include <LibVitreShell/Launcher.h>

#include <QComboBox>
#include <QCompleter>
#include <QDir>
#include <QFileSystemModel>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QStandardPaths>
#include <QToolButton>
#include <QBitmap>
#include <QUrl>

namespace Vitre {

AddressBar::AddressBar(QWidget* parent)
    : QWidget(parent)
    , m_box(new QComboBox)
{
    auto* layout = new QHBoxLayout(this);
    setFixedHeight(BandLines::Height + BandLines::Below);
    layout->setContentsMargins(BandLines::Left, 0, 6, BandLines::Below);
    layout->setSpacing(0);
    auto* label = new QLabel(tr("A&ddress"));
    if (BarButton::IsLarge()) {
        if (ThemeWatcher::Instance().Current().GetSkin()) {
            label->setText(tr("Address"));
            label->setEnabled(false); // it only looks like that
        }
        setFixedHeight(22);
        layout->setContentsMargins(5, 0, 6, 0);
    }
    label->setBuddy(m_box);
    label->setContentsMargins(0, 1, 0, 0);
    layout->addWidget(label);
    layout->addSpacing(4);
    m_box->setEditable(true);
    m_box->setInsertPolicy(QComboBox::NoInsert);
    m_box->setIconSize({ 16, 16 });
    m_box->setFixedHeight(22);
    m_box->setMaxVisibleItems(20);
    m_box->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    layout->addWidget(m_box, 1, Qt::AlignBottom);
    auto* completer = new QCompleter(this);
    auto* model = new QFileSystemModel(completer);
    model->setFilter(QDir::AllDirs | QDir::NoDotAndDotDot | QDir::Hidden);
    model->setRootPath(QStringLiteral("/"));
    completer->setModel(model);
    m_box->setCompleter(completer);
    layout->addSpacing(2);
    auto* go = new BarButton(true);
    go->setFixedWidth(BarButton::IsLarge() ? 47 : 43);
    if (BarButton::IsLarge())
        go->setIconSize({ 18, 18 });
    layout->addWidget(go, 0, Qt::AlignBottom);
    go->setText(tr("Go"));
    auto green = ImportedBitmap("WelcomeGo");
    green.setMask(green.createMaskFromColor(QColor(255, 0, 255)));
    go->setIcon(BarButton::IsLarge() && !green.isNull() ? QIcon(green.scaled(18, 18, Qt::KeepAspectRatio, Qt::SmoothTransformation)) : Launcher::ToolbarIcon("go", "go-next"));
    go->setFocusPolicy(Qt::NoFocus);
    // Qt passes the Enter key on to the box, which sends it here once more.
    auto const later = [this] {
        if (!std::exchange(m_going, true))
            QMetaObject::invokeMethod(this, [this] { m_going = false; Go(); }, Qt::QueuedConnection);
    };
    connect(go, &QAbstractButton::clicked, this, later);
    connect(m_box->lineEdit(), &QLineEdit::returnPressed, this, later);
    connect(m_box, &QComboBox::activated, this, [this](int index) {
        // Pressing Enter in the text also ends up here.
        if (auto const path = m_box->itemData(index).toString(); !path.isEmpty() && path != m_path)
            Q_EMIT Chosen(path);
    });
}

// The special places have names, and everything else its path.
QString AddressBar::TextFor(QString const& path)
{
    bool const isSpecial = path == ComputerPlace || path == ControlPlace || path == TrashPlace || path == QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    return isSpecial && path != QDir::homePath() ? NameOfPlace(path) : path;
}

void AddressBar::FillList()
{
    m_box->clear();
    QStringList paths { m_path };
    for (auto const place : { QStandardPaths::DesktopLocation, QStandardPaths::DocumentsLocation, QStandardPaths::HomeLocation })
        paths << QStandardPaths::writableLocation(place);
    paths << ComputerPlace;
    for (auto const& volume : Volumes())
        paths << volume.path;
    paths << ControlPlace << TrashPlace;
    paths.removeDuplicates();
    for (auto const& path : paths)
        m_box->addItem(IconOfPlace(path.startsWith(ControlPlace) ? ControlPlace : path), path == m_path && !m_name.isEmpty() ? m_name : TextFor(path), path);
    m_box->setCurrentIndex(0);
}

void AddressBar::SetPath(QString const& path, QString const& name)
{
    m_path = path;
    m_name = name;
    FillList();
    m_box->lineEdit()->setCursorPosition(0);
}

void AddressBar::Edit()
{
    m_box->setFocus();
    m_box->lineEdit()->selectAll();
}

void AddressBar::Go()
{
    auto text = m_box->currentText().trimmed();
    if (text.isEmpty() || text == (m_name.isEmpty() ? TextFor(m_path) : m_name)) {
        SetPath(m_path, m_name);
        return;
    }
    for (int i = 0; i < m_box->count(); ++i) {
        if (m_box->itemText(i).compare(text, Qt::CaseInsensitive) == 0) {
            Q_EMIT Chosen(m_box->itemData(i).toString());
            return;
        }
    }
    if (text == QLatin1Char('~') || text.startsWith(QLatin1String("~/")))
        text.replace(0, 1, QDir::homePath());
    else if (text.startsWith(QLatin1String("file:")))
        text = QUrl(text).toLocalFile();
    auto const base = m_path.startsWith(QLatin1Char('/')) ? m_path : QDir::homePath();
    Q_EMIT Chosen(QDir::cleanPath(QDir(base).absoluteFilePath(text)));
}

}
