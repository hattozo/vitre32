// SPDX-License-Identifier: BSD-2-Clause
#include "FileChooser.h"

#include <LibVitreExplorer/DialogFrame.h>

#include <QCheckBox>
#include <QComboBox>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMetaType>
#include <QDir>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QUrl>

namespace Vitre {

// The types of the protocol: a(sa(us)) and a(ssa(ss)s)
struct FilterRule {
    uint kind { 0 }; // 0: a pattern, 1: a MIME type
    QString text;
};
struct PortalFilter {
    QString name;
    QList<FilterRule> rules;
};
struct TextPair {
    QString first;
    QString second;
};
struct PortalChoice {
    QString id;
    QString label;
    QList<TextPair> options; // none for a check box
    QString selected;
};

static QDBusArgument& operator<<(QDBusArgument& a, FilterRule const& v) { a.beginStructure(); a << v.kind << v.text; a.endStructure(); return a; }
static QDBusArgument const& operator>>(QDBusArgument const& a, FilterRule& v) { a.beginStructure(); a >> v.kind >> v.text; a.endStructure(); return a; }
static QDBusArgument& operator<<(QDBusArgument& a, PortalFilter const& v) { a.beginStructure(); a << v.name << v.rules; a.endStructure(); return a; }
static QDBusArgument const& operator>>(QDBusArgument const& a, PortalFilter& v) { a.beginStructure(); a >> v.name >> v.rules; a.endStructure(); return a; }
static QDBusArgument& operator<<(QDBusArgument& a, TextPair const& v) { a.beginStructure(); a << v.first << v.second; a.endStructure(); return a; }
static QDBusArgument const& operator>>(QDBusArgument const& a, TextPair& v) { a.beginStructure(); a >> v.first >> v.second; a.endStructure(); return a; }
static QDBusArgument& operator<<(QDBusArgument& a, PortalChoice const& v) { a.beginStructure(); a << v.id << v.label << v.options << v.selected; a.endStructure(); return a; }
static QDBusArgument const& operator>>(QDBusArgument const& a, PortalChoice& v) { a.beginStructure(); a >> v.id >> v.label >> v.options >> v.selected; a.endStructure(); return a; }

// GTK marks the letter with an underscore.
static QString WithMnemonic(QString text)
{
    text.replace(QLatin1Char('&'), QLatin1String("&&"));
    if (auto const at = text.indexOf(QLatin1Char('_')); at >= 0)
        text.replace(at, 1, QLatin1Char('&'));
    return text;
}

// Paths come as bytes with a null at the end.
static QString ToPath(QVariant const& bytes)
{
    auto path = bytes.toByteArray();
    while (path.endsWith('\0'))
        path.chop(1);
    return QFile::decodeName(path);
}

FileChooser::FileChooser(QObject& portal)
    : QDBusAbstractAdaptor(&portal)
{
    qDBusRegisterMetaType<FilterRule>();
    qDBusRegisterMetaType<QList<FilterRule>>();
    qDBusRegisterMetaType<PortalFilter>();
    qDBusRegisterMetaType<QList<PortalFilter>>();
    qDBusRegisterMetaType<TextPair>();
    qDBusRegisterMetaType<QList<TextPair>>();
    qDBusRegisterMetaType<PortalChoice>();
    qDBusRegisterMetaType<QList<PortalChoice>>();
}

FileChooser::~FileChooser() = default;

uint FileChooser::OpenFile(QDBusObjectPath const& handle, QString const&, QString const&, QString const& title, QVariantMap const& options, QDBusMessage const& message, QVariantMap&)
{
    using Mode = FileDialog::Mode;
    auto const mode = options.value(QStringLiteral("directory")).toBool() ? Mode::Directory : options.value(QStringLiteral("multiple")).toBool() ? Mode::OpenSeveral : Mode::Open;
    return Start(handle.path(), mode, title, options, message);
}

uint FileChooser::SaveFile(QDBusObjectPath const& handle, QString const&, QString const&, QString const& title, QVariantMap const& options, QDBusMessage const& message, QVariantMap&)
{
    return Start(handle.path(), FileDialog::Mode::Save, title, options, message);
}

// Several files whose names are known, into one directory
uint FileChooser::SaveFiles(QDBusObjectPath const& handle, QString const&, QString const&, QString const& title, QVariantMap const& options, QDBusMessage const& message, QVariantMap&)
{
    auto const response = Start(handle.path(), FileDialog::Mode::Directory, title, options, message);
    if (auto const it = m_requests.find(handle.path()); it != m_requests.end()) {
        for (auto const& name : qdbus_cast<QList<QByteArray>>(options.value(QStringLiteral("files"))))
            it->second.names << QFileInfo(ToPath(name)).fileName();
    }
    return response;
}

uint FileChooser::Start(QString const& path, FileDialog::Mode mode, QString const& title, QVariantMap const& options, QDBusMessage const& message)
{
    if (m_requests.contains(path))
        return PortalFailed;
    message.setDelayedReply(true);
    auto& request = m_requests[path];
    request.message = message;
    UseExplorerDialogs();
    request.dialog = std::make_unique<FileDialog>(mode);
    auto& dialog = *request.dialog;
    if (!title.isEmpty())
        dialog.setWindowTitle(title);
    if (auto const label = options.value(QStringLiteral("accept_label")).toString(); !label.isEmpty())
        dialog.SetAcceptLabel(WithMnemonic(label));

    auto const filters = qdbus_cast<QList<PortalFilter>>(options.value(QStringLiteral("filters")));
    PortalFilter wanted;
    if (auto const current = options.value(QStringLiteral("current_filter")); current.isValid())
        wanted = qdbus_cast<PortalFilter>(current);
    QList<FileFilter> own;
    int selected = 0;
    for (auto const& filter : filters) {
        if (filter.name == wanted.name)
            selected = int(own.size());
        FileFilter one { filter.name, {} };
        for (auto const& rule : filter.rules)
            (rule.kind == 0 ? one.patterns : one.mimeTypes) << rule.text;
        own << one;
        request.filters << QVariant::fromValue(filter);
    }
    dialog.SetFilters(own, selected);

    if (auto const folder = ToPath(options.value(QStringLiteral("current_folder"))); !folder.isEmpty())
        dialog.SetDirectory(folder);
    if (auto const file = ToPath(options.value(QStringLiteral("current_file"))); !file.isEmpty()) {
        dialog.SetDirectory(QFileInfo(file).absolutePath());
        dialog.SetName(QFileInfo(file).fileName());
    } else if (auto const name = options.value(QStringLiteral("current_name")).toString(); !name.isEmpty()) {
        dialog.SetName(QFileInfo(name).fileName()); // never a path
    }

    for (auto const& choice : qdbus_cast<QList<PortalChoice>>(options.value(QStringLiteral("choices")))) {
        if (choice.options.isEmpty()) {
            auto* box = new QCheckBox(WithMnemonic(choice.label));
            box->setChecked(choice.selected == QLatin1String("true"));
            dialog.AddExtra(box);
            request.choices[choice.id] = [box] { return box->isChecked() ? QStringLiteral("true") : QStringLiteral("false"); };
            continue;
        }
        auto* row = new QWidget;
        auto* layout = new QHBoxLayout(row);
        layout->setContentsMargins(0, 0, 0, 0);
        auto* label = new QLabel(WithMnemonic(choice.label));
        auto* list = new QComboBox;
        label->setBuddy(list);
        for (auto const& option : choice.options)
            list->addItem(option.second, option.first);
        list->setCurrentIndex(std::max(0, list->findData(choice.selected)));
        layout->addWidget(label);
        layout->addWidget(list, 1);
        dialog.AddExtra(row);
        request.choices[choice.id] = [list] { return list->currentData().toString(); };
    }

    connect(&dialog, &QDialog::finished, this, [this, path](int result) { Finish(path, result == QDialog::Accepted); }, Qt::QueuedConnection);
    request.handle = std::make_unique<PortalHandle>(path, false);
    connect(request.handle.get(), &PortalHandle::CloseRequested, &dialog, &QDialog::reject, Qt::QueuedConnection);
    dialog.show();
    dialog.raise();
    dialog.activateWindow();
    return PortalSuccess; // not sent
}

void FileChooser::Finish(QString const& path, bool accepted)
{
    auto const it = m_requests.find(path);
    if (it == m_requests.end())
        return;
    auto const& request = it->second;
    QVariantMap results;
    if (accepted) {
        QStringList uris;
        auto const files = request.dialog->Files();
        for (auto const& name : request.names) {
            // Nothing is overwritten that the user was not asked about.
            QDir const directory(files.value(0));
            auto target = directory.filePath(name);
            for (int i = 2; QFileInfo::exists(target); ++i)
                target = directory.filePath(QStringLiteral("%1 (%2)%3").arg(QFileInfo(name).completeBaseName()).arg(i).arg(QFileInfo(name).suffix().isEmpty() ? QString() : QLatin1Char('.') + QFileInfo(name).suffix()));
            uris << QString::fromLatin1(QUrl::fromLocalFile(target).toEncoded());
        }
        for (auto const& file : files) {
            if (request.names.isEmpty())
                uris << QString::fromLatin1(QUrl::fromLocalFile(file).toEncoded());
        }
        results.insert(QStringLiteral("uris"), uris);
        results.insert(QStringLiteral("writable"), true);
        if (auto const filter = request.filters.value(request.dialog->CurrentFilter()); filter.isValid())
            results.insert(QStringLiteral("current_filter"), filter);
        QList<TextPair> choices;
        for (auto const& [id, value] : request.choices)
            choices << TextPair { id, value() };
        if (!choices.isEmpty())
            results.insert(QStringLiteral("choices"), QVariant::fromValue(choices));
    }
    QDBusConnection::sessionBus().send(request.message.createReply({ accepted ? PortalSuccess : PortalCancelled, results }));
    m_requests.erase(it);
}

}

Q_DECLARE_METATYPE(Vitre::FilterRule)
Q_DECLARE_METATYPE(Vitre::PortalFilter)
Q_DECLARE_METATYPE(Vitre::TextPair)
Q_DECLARE_METATYPE(Vitre::PortalChoice)
