// SPDX-License-Identifier: BSD-2-Clause
#include "PermanentMounts.h"

#include "RootDialog.h"

#include <LibVitreCore/XdgPaths.h>

#include <QCheckBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QStandardPaths>

#include <cstring>
#include <pwd.h>
#include <unistd.h>

namespace Vitre {

static QString Tr(char const* text) { return QCoreApplication::translate("Vitre::PermanentMounts", text); }
static QString Program() { return QCoreApplication::applicationDirPath() + QStringLiteral("/ChangeMounts"); }

// "\040" is a space there.
static QString Unpacked(QString const& text)
{
    QByteArray const from = text.toUtf8();
    QByteArray to;
    for (qsizetype i = 0; i < from.size(); ++i) {
        bool isNumber = false;
        int const code = from[i] == '\\' ? from.mid(i + 1, 3).toInt(&isNumber, 8) : 0;
        if (isNumber && code > 0 && code < 256) {
            to += char(code);
            i += 3;
        } else {
            to += from[i];
        }
    }
    return QString::fromUtf8(to);
}

static bool IsOfSystem(QString const& place)
{
    static QRegularExpression const s_places(QStringLiteral("^(/|none|swap|/home|/opt|/srv|/(bin|boot|dev|efi|etc|lib|nix|proc|root|run|sbin|sys|tmp|usr|var).*)$"));
    return s_places.match(place).hasMatch();
}

PermanentMounts::Entry PermanentMounts::FindIn(QString const& fstab, QString const& device, std::function<QString(QString const& spec)> const& resolve)
{
    static QRegularExpression const s_space(QStringLiteral("\\s+"));
    for (auto const& line : fstab.split(QLatin1Char('\n'))) {
        auto const words = line.trimmed().split(s_space, Qt::SkipEmptyParts);
        if (words.size() < 3 || words.first().startsWith(QLatin1Char('#')) || resolve(Unpacked(words.first())) != device)
            continue;
        auto const place = Unpacked(words[1]);
        return { place, words[2] == QLatin1String("swap") || IsOfSystem(place) };
    }
    return {};
}

PermanentMounts::Entry PermanentMounts::Find(QString const& device)
{
    QFile file(QStringLiteral("/etc/fstab"));
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return FindIn(QString::fromUtf8(file.readAll()), QFileInfo(device).canonicalFilePath(), [](QString const& spec) {
        if (spec.startsWith(QLatin1String("/dev/")))
            return QFileInfo(spec).canonicalFilePath();
        auto const kind = spec.section(QLatin1Char('='), 0, 0).toLower();
        auto const name = spec.section(QLatin1Char('='), 1).remove(QLatin1Char('"'));
        if (!QStringList { QStringLiteral("uuid"), QStringLiteral("label"), QStringLiteral("partuuid"), QStringLiteral("partlabel") }.contains(kind) || name.contains(QLatin1Char('/')))
            return QString();
        // udev writes what is unusual there as "\x20".
        QByteArray packed;
        for (char const c : name.toUtf8())
            packed += (c >= 0 && !QChar::fromLatin1(c).isLetterOrNumber() && !strchr("#+-.:=@_", c)) || c == '\\' ? "\\x" + QByteArray::number(uchar(c), 16).rightJustified(2, '0') : QByteArray(1, c);
        auto const link = QStringLiteral("/dev/disk/by-%1/%2").arg(kind, QString::fromUtf8(packed));
        return QFileInfo(link).canonicalFilePath();
    });
}

QString PermanentMounts::Suggest(QString const& name)
{
    auto folder = name;
    folder.remove(QRegularExpression(QStringLiteral("[/\\x00-\\x1f\\x7f]")));
    folder = folder.trimmed().left(60);
    while (folder.startsWith(QLatin1Char('.')))
        folder.remove(0, 1);
    if (folder.isEmpty())
        folder = QStringLiteral("Drive");
    auto const first = QStringLiteral("/mnt/") + folder;
    auto place = first;
    for (int i = 2; QFileInfo::exists(place) && !QDir(place).isEmpty(); ++i)
        place = first + QStringLiteral(" %1").arg(i);
    return place;
}

bool PermanentMounts::IsAvailable() { return QFileInfo::exists(QStringLiteral("/etc/fstab")) && QFileInfo(Program()).isExecutable() && !QStandardPaths::findExecutable(QStringLiteral("blkid"), { QStringLiteral("/usr/bin"), QStringLiteral("/usr/sbin"), QStringLiteral("/sbin") }).isEmpty(); }

void PermanentMounts::Ask(QWidget* parent, QString const& device, QString const& name, std::function<void()> changed)
{
    auto const now = Find(device);
    if (now.isOfSystem) {
        QMessageBox::information(parent, Tr("Mount at Startup"), Tr("\"%1\" is always mounted, as the system needs it.").arg(name));
        return;
    }
    auto* dialog = new QDialog(parent);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle(Tr("Mount at Startup"));
    bool const isNew = XdgPaths::IsSince("Vista");
    int const width = isNew ? 400 : 357;
    dialog->setFixedSize(width, 186);
    auto* text = new QLabel(Tr("Drives that are mounted at startup are always in the same folder, for all users and programs. If the drive isn't connected, the computer starts without it."), dialog);
    text->setWordWrap(true);
    text->setGeometry(11, 11, width - 22, 48);
    auto* isOn = new QCheckBox(Tr("&Mount \"%1\" when the computer starts").arg(QString(name).replace(QLatin1Char('&'), QLatin1String("&&"))), dialog);
    isOn->setGeometry(11, 66, width - 22, 20);
    isOn->setChecked(true);
    auto* label = new QLabel(Tr("&Folder:"), dialog);
    label->setGeometry(28, 97, 52, 20);
    auto* place = new QLineEdit(now.place.isEmpty() ? Suggest(name) : now.place, dialog);
    place->setGeometry(82, 96, width - 82 - 95, 23);
    label->setBuddy(place);
    auto* browse = new QPushButton(Tr("B&rowse..."), dialog);
    browse->setGeometry(width - 86, 96, 75, 23);
    auto* ok = new QPushButton(Tr("OK"), dialog);
    ok->setGeometry(width - 167, 152, 75, 23);
    ok->setDefault(true);
    auto* cancel = new QPushButton(Tr("Cancel"), dialog);
    cancel->setGeometry(width - 86, 152, 75, 23);
    // To put it elsewhere, it has to be taken away first.
    bool const isThere = !now.place.isEmpty();
    auto const update = [=] {
        place->setEnabled(isOn->isChecked() && !isThere);
        browse->setEnabled(place->isEnabled());
        ok->setEnabled(!isOn->isChecked() || !place->text().trimmed().isEmpty());
    };
    QObject::connect(isOn, &QCheckBox::toggled, dialog, update);
    QObject::connect(place, &QLineEdit::textChanged, dialog, update);
    QObject::connect(browse, &QPushButton::clicked, dialog, [=] {
        if (auto const folder = QFileDialog::getExistingDirectory(dialog, Tr("Choose an empty folder"), QStringLiteral("/mnt")); !folder.isEmpty())
            place->setText(folder);
    });
    QObject::connect(cancel, &QPushButton::clicked, dialog, &QDialog::reject);
    QObject::connect(ok, &QPushButton::clicked, dialog, [=] {
        if (isOn->isChecked() == isThere) {
            dialog->accept();
            return;
        }
        QStringList command { Program(), isOn->isChecked() ? QStringLiteral("add") : QStringLiteral("remove"), device };
        if (isOn->isChecked()) {
            auto const* user = ::getpwuid(::getuid());
            if (!user)
                return;
            command << QDir::cleanPath(place->text().trimmed()) << QString::fromLocal8Bit(user->pw_name);
        }
        if (!RootDialog::Run(dialog, Tr("Mount at Startup"), isOn->isChecked() ? Tr("mount this drive when the computer starts") : Tr("no longer mount this drive when the computer starts"), command))
            return;
        changed();
        dialog->accept();
    });
    update();
    dialog->show();
}

}
