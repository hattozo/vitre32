// SPDX-License-Identifier: BSD-2-Clause
#include "PolicyFile.h"

#include <LibVitreCore/ConfigFile.h>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace Vitre::PolicyFile {

QStringList Files(Policy::Info const&, Policy::Scope);

using Kind = Policy::Option::Kind;
using State = Policy::State;

namespace {

QString Tr(char const* text) { return QCoreApplication::translate("Vitre::PolicyFile", text); }

bool IsJson(Policy::Info const& info) { return info.target.starts_with("json:"); }

QString PathOf(Policy::Info const& info)
{
    auto path = QString::fromStdString(info.target.substr(info.target.find(':') + 1));
    if (path.startsWith(QLatin1String("~/")))
        path = QDir::homePath() + path.mid(1);
    return path;
}

QByteArray Contents(QString const& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

QJsonValue ParseValue(QString const& text)
{
    auto const wrapped = QJsonDocument::fromJson('[' + text.toUtf8() + ']');
    return wrapped.isArray() && wrapped.array().size() == 1 ? wrapped.array().first() : QJsonValue(text);
}

// What the user filled in, as the program wants it
QJsonValue OptionValue(Policy::Info const& info, QString const& option)
{
    switch (info.option.kind) {
    case Kind::Number:
        return option.toInt();
    case Kind::Choice: {
        auto const value = ParseValue(option);
        return value.isDouble() || value.isBool() ? value : QJsonValue(option);
    }
    case Kind::List: {
        QJsonArray list;
        for (auto const& line : option.split(QLatin1Char('|'), Qt::SkipEmptyParts))
            list << line.trimmed();
        return list;
    }
    default:
        return option;
    }
}

QString Shown(QJsonValue const& value)
{
    if (value.isString())
        return value.toString();
    auto text = QString::fromUtf8(QJsonDocument(QJsonArray { value }).toJson(QJsonDocument::Compact));
    return text.mid(1, text.size() - 2);
}

QStringList Keys(Policy::Info const& info) { return QString::fromStdString(info.key).split(QLatin1Char('/')); }

QJsonValue At(QJsonObject const& object, QStringList const& keys)
{
    QJsonValue value = object;
    for (auto const& key : keys)
        value = value.toObject().value(key); // undefined if there is none
    return value;
}

// An undefined value takes it away, and what is empty then
QJsonObject With(QJsonObject object, QStringList const& keys, QJsonValue const& value)
{
    auto const& key = keys.first();
    if (keys.size() == 1) {
        if (value.isUndefined())
            object.remove(key);
        else
            object.insert(key, value);
        return object;
    }
    auto const inner = With(object.value(key).toObject(), keys.mid(1), value);
    if (inner.isEmpty() && value.isUndefined())
        object.remove(key);
    else
        object.insert(key, inner);
    return object;
}

// The section is all before the last /.
std::pair<std::string, std::string> SectionAndKey(Policy::Info const& info)
{
    auto const slash = info.key.rfind('/');
    return slash == std::string::npos ? std::pair { std::string(), info.key } : std::pair { info.key.substr(0, slash), info.key.substr(slash + 1) };
}

bool Has(Policy::Info const& info, QString const& path)
{
    if (IsJson(info))
        return !At(QJsonDocument::fromJson(Contents(path)).object(), Keys(info)).isUndefined();
    auto const [section, key] = SectionAndKey(info);
    return ConfigFile::Parse(Contents(path).toStdString()).Get(section, key).has_value();
}

// The one that has the policy, or where it is to be written
QString FileWith(Policy::Info const& info)
{
    auto const path = PathOf(info);
    if (Has(info, path))
        return path;
    for (auto const& file : Files(info, Policy::Scope::Computer)) {
        if (Has(info, file))
            return file;
    }
    return path;
}

}

QStringList Files(Policy::Info const& info, Policy::Scope scope)
{
    if (info.target.empty())
        return { QString::fromStdString(Policy::FileOf(scope).string()) };
    auto const path = PathOf(info);
    QStringList files { path };
    if (info.hasSiblings) {
        QFileInfo const file(path);
        for (auto const& other : file.dir().entryInfoList({ QStringLiteral("*.") + file.suffix() }, QDir::Files, QDir::Name)) {
            if (other.filePath() != path)
                files << other.filePath();
        }
    }
    return files;
}

Found Read(Policy::Info const& info, Policy::Scope scope)
{
    Found found;
    if (info.target.empty()) {
        found.value = Policy::Read(scope, info.id);
        return found;
    }
    auto const path = FileWith(info);
    if (!Has(info, path))
        return found;
    auto const enabled = QString::fromStdString(info.whenEnabled);
    auto const disabled = QString::fromStdString(info.whenDisabled);
    auto const enable = [&](QString const& option) {
        found.value.state = State::Enabled;
        found.value.option = option.toStdString();
    };
    if (IsJson(info)) {
        auto const value = At(QJsonDocument::fromJson(Contents(path)).object(), Keys(info));
        if (info.saysDisabled && value == ParseValue(disabled)) {
            found.value.state = State::Disabled;
        } else if (enabled != QLatin1String("%1")) {
            if (value == ParseValue(enabled))
                enable({});
            else
                found.isOther = true;
        } else {
            QStringList lines;
            for (auto const& line : value.toArray())
                lines << Shown(line);
            auto const option = value.isArray() ? lines.join(QLatin1Char('|')) : Shown(value);
            // It must be the same after it has been read and written.
            if (OptionValue(info, option) == value)
                enable(option);
            else
                found.isOther = true;
        }
        found.shown = Shown(value);
        return found;
    }
    auto const [section, key] = SectionAndKey(info);
    auto const value = QString::fromStdString(ConfigFile::Parse(Contents(path).toStdString()).Get(section, key).value_or(""));
    found.shown = value;
    if (info.saysDisabled && value == disabled)
        found.value.state = State::Disabled;
    else if (enabled == QLatin1String("%1"))
        enable(value);
    else if (value == enabled)
        enable({});
    else
        found.isOther = true;
    return found;
}

Change Prepare(Policy::Info const& info, Policy::Scope scope, Policy::Value const& value)
{
    if (info.target.empty())
        return { QString::fromStdString(Policy::FileOf(scope).string()), QByteArray::fromStdString(Policy::TextWith(scope, info.id, value)), {} };
    Change change;
    change.path = FileWith(info);
    auto const before = Contents(change.path);
    bool const isGone = value.state == State::NotConfigured || (value.state == State::Disabled && !info.saysDisabled);
    auto const chosen = QString::fromStdString(value.state == State::Enabled ? info.whenEnabled : info.whenDisabled);
    if (QFileInfo::exists(change.path) && !QFileInfo(change.path).isReadable()) {
        change.error = Tr("\"%1\" cannot be read, so it is not changed either.").arg(change.path);
        return change;
    }
    if (IsJson(info)) {
        QJsonParseError error;
        auto const document = QJsonDocument::fromJson(before, &error);
        if (!before.trimmed().isEmpty() && !document.isObject()) {
            change.error = Tr("\"%1\" has a mistake, so it is not changed: %2").arg(change.path, error.errorString());
            return change;
        }
        auto const wanted = isGone ? QJsonValue(QJsonValue::Undefined) : chosen == QLatin1String("%1") ? OptionValue(info, QString::fromStdString(value.option)) : ParseValue(chosen);
        change.text = QJsonDocument(With(document.object(), Keys(info), wanted)).toJson();
        return change;
    }
    auto file = ConfigFile::Parse(before.toStdString());
    auto const [section, key] = SectionAndKey(info);
    if (isGone)
        file.Remove(section, key);
    else
        file.Set(section, key, chosen == QLatin1String("%1") ? value.option : chosen.toStdString());
    change.text = QByteArray::fromStdString(file.ToString());
    return change;
}

}
