// SPDX-License-Identifier: BSD-2-Clause
#include "LanguageTexts.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/Language.h>
#include <LibVitreCore/XdgPaths.h>

#include <QCoreApplication>
#include <QLibraryInfo>
#include <QLocale>
#include <QFontMetrics>
#include <QPainter>
#include <QTranslator>

#include <cstring>

namespace Vitre {

namespace {

class LanguageTexts final : public QTranslator {
public:
    LanguageTexts(QObject* parent, bool isOurs)
        : QTranslator(parent)
        , m_isOurs(isOurs)
    {
    }
    bool isEmpty() const override { return false; }
    QString translate(char const* context, char const* text, char const* meaning, int) const override
    {
        if (!text || (!m_isOurs && (!context || std::strncmp(context, "Vitre::", 7) != 0)))
            return {};
        // The same word may stand for something else: "Start|button"
        auto found = meaning && *meaning ? TranslationOf(std::string(text) + '|' + meaning) : std::string();
        if (found.empty())
            found = TranslationOf(text);
        return found.empty() ? QString() : QString::fromStdString(found);
    }

private:
    bool m_isOurs;
};

}

void InstallLanguage()
{
    auto const& language = Language();
    auto* application = QCoreApplication::instance();
    if (language.empty() || !application)
        return;
    std::error_code ec;
    auto const program = std::filesystem::read_symlink("/proc/self/exe", ec);
    // Programs of ours are all in one directory.
    bool const isOurs = !ec && std::filesystem::exists(program.parent_path() / "WindowServer", ec);
    if (isOurs) {
        auto const name = QString::fromStdString(language);
        // The names of days and months belong to the texts, unless the user has chosen formats.
        auto const settings = ConfigFile::Load(XdgPaths::SettingsFile());
        // (QLocale takes the language of $LANGUAGE, but not its formats.)
        if (QLocale(QString::fromLocal8Bit(qgetenv("LANG"))).language() != QLocale(name).language() && !(settings && settings->Get("Environment", "LC_TIME")))
            QLocale::setDefault(QLocale(name));
        // What Qt itself says
        auto* const usual = new QTranslator(application);
        if (usual->load(QStringLiteral("qtbase_") + name, QLibraryInfo::path(QLibraryInfo::TranslationsPath)))
            QCoreApplication::installTranslator(usual);
        else
            delete usual;
    }
    QCoreApplication::installTranslator(new LanguageTexts(application, isOurs));
}

QString UsualClockFormat() { return Language().empty() ? QStringLiteral("h:mm AP") : QLocale().timeFormat(QLocale::ShortFormat); }

QFont FittedFont(QFont const& font, QRect const& place, int flags, QString const& text)
{
    if (Language().empty() || text.isEmpty() || place.isEmpty())
        return font;
    auto fitted = font;
    QRect const large(place.topLeft(), flags & Qt::TextWordWrap ? QSize(place.width(), 10000) : QSize(10000, 10000));
    auto const size = [&] { return QFontMetrics(fitted).boundingRect(large, (flags & (Qt::TextWordWrap | Qt::TextShowMnemonic | Qt::TextSingleLine | Qt::TextExpandTabs)) | Qt::AlignLeft | Qt::AlignTop, text).size(); };
    auto const fits = [&](QSize wanted) { return wanted.width() <= place.width() && (!(flags & Qt::TextWordWrap) || wanted.height() <= place.height()); };
    if (fits(size()))
        return font;
    if (auto const narrow = FontForLanguage("Narrow", 0).family; narrow != "Narrow")
        fitted.setFamily(QString::fromStdString(narrow));
    for (int stretch = 95; stretch >= 70 && !fits(size()); stretch -= 5)
        fitted.setStretch(stretch);
    return fitted;
}

void DrawFitted(QPainter& painter, QRect const& place, int flags, QString const& text)
{
    auto const before = painter.font();
    painter.setFont(FittedFont(before, place, flags, text));
    painter.drawText(place, flags, text);
    painter.setFont(before);
}

QString FamilyForLanguage(char const* family) { return QString::fromStdString(FontForLanguage(family, 0).family); }

}
