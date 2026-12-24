// SPDX-License-Identifier: BSD-2-Clause
#include "PropertiesDialog.h"

#include <LibVitre32Shell/Launcher.h>

#include <QApplication>
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QDirIterator>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QLabel>
#include <QLocale>
#include <QMessageBox>
#include <QMimeDatabase>
#include <QPointer>
#include <QThread>

#include <array>
#include <atomic>
#include <memory>
#include <unistd.h>

namespace Vitre32 {

PropertiesDialog::PropertiesDialog(QFileInfo const& file, QWidget* parent)
    : QDialog(parent)
{
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowTitle(tr("%1 - Properties").arg(file.fileName()));
    auto* layout = new QVBoxLayout(this);
    auto* form = new QFormLayout;
    layout->addLayout(form);
    auto const add = [&](QString const& name, QString const& value) {
        auto* label = new QLabel;
        label->setTextFormat(Qt::PlainText);
        label->setText(value);
        label->setTextInteractionFlags(Qt::TextSelectableByMouse);
        form->addRow(name, label);
        return label;
    };
    QLocale const locale;
    auto* icon = new QLabel;
    icon->setPixmap(Launcher::IconForFile(file).pixmap(32, 32));
    form->addRow(icon, new QLabel(file.fileName().toHtmlEscaped()));
    add(tr("Type:"), QMimeDatabase().mimeTypeForFile(file).comment());
    add(tr("Location:"), file.absolutePath());
    if (file.isSymLink())
        add(tr("Link to:"), file.symLinkTarget());
    auto const describe = [locale](qint64 bytes) {
        return tr("%1 (%2 bytes)").arg(locale.formattedDataSize(bytes, 1), locale.toString(bytes));
    };
    auto* size = add(tr("Size:"), file.isDir() ? tr("Calculating...") : describe(file.size()));
    add(tr("Modified:"), locale.toString(file.lastModified(), QLocale::ShortFormat));
    add(tr("Owner:"), tr("%1, group %2").arg(file.owner(), file.group()));

    if (file.isDir()) {
        auto const stop = std::make_shared<std::atomic<bool>>(false);
        auto* thread = QThread::create([stop, path = file.filePath(), describe, label = QPointer<QLabel>(size)] {
            qint64 bytes = 0;
            qint64 files = 0;
            QDirIterator it(path, QDir::Files | QDir::Hidden | QDir::System | QDir::NoSymLinks, QDirIterator::Subdirectories);
            while (it.hasNext() && !*stop) {
                bytes += it.nextFileInfo().size();
                ++files;
            }
            QMetaObject::invokeMethod(qApp, [label, text = describe(bytes), files] {
                if (label)
                    label->setText(files == 1 ? tr("%1 in 1 file").arg(text) : tr("%1 in %2 files").arg(text).arg(files));
            });
        });
        connect(this, &QObject::destroyed, qApp, [stop] { *stop = true; });
        connect(thread, &QThread::finished, thread, &QObject::deleteLater);
        thread->start(QThread::LowPriority);
    }

    auto* group = new QGroupBox(tr("Permissions"));
    auto* grid = new QGridLayout(group);
    static constexpr std::array<QFileDevice::Permission, 9> flags {
        QFileDevice::ReadOwner, QFileDevice::WriteOwner, QFileDevice::ExeOwner,
        QFileDevice::ReadGroup, QFileDevice::WriteGroup, QFileDevice::ExeGroup,
        QFileDevice::ReadOther, QFileDevice::WriteOther, QFileDevice::ExeOther,
    };
    std::array<QString, 3> const rows { tr("Owner:"), tr("Group:"), tr("Others:") };
    std::array<QString, 3> const columns { tr("Read"), tr("Write"), file.isDir() ? tr("Enter") : tr("Execute") };
    std::array<QCheckBox*, 9> boxes {};
    // Only the owner may change these.
    bool const editable = file.isNativePath() && file.ownerId() == ::getuid();
    for (int i = 0; i < 9; ++i) {
        if (i % 3 == 0)
            grid->addWidget(new QLabel(rows[std::size_t(i / 3)]), i / 3, 0);
        auto* box = boxes[std::size_t(i)] = new QCheckBox(columns[std::size_t(i % 3)]);
        box->setChecked(file.permissions() & flags[std::size_t(i)]);
        box->setEnabled(editable);
        grid->addWidget(box, i / 3, i % 3 + 1);
    }
    layout->addWidget(group);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, this, [this, file, boxes] {
        QFileDevice::Permissions wanted;
        QFileDevice::Permissions before;
        for (std::size_t i = 0; i < boxes.size(); ++i) {
            wanted.setFlag(flags[i], boxes[i]->isChecked());
            before.setFlag(flags[i], bool(file.permissions() & flags[i]));
        }
        if (wanted != before && !QFile::setPermissions(file.filePath(), wanted)) {
            QMessageBox::warning(this, tr("Properties"), tr("The permissions could not be changed."));
            return;
        }
        accept();
    });
}

}
