// SPDX-License-Identifier: BSD-2-Clause
#include "Widgets.h"

#include <LibVitreCore/ForEdition.h>
#include <LibVitreCore/Language.h>
#include <LibVitreCore/NextSession.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/RootDialog.h>

#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QCoreApplication>
#include <QFileInfo>
#include <QGroupBox>
#include <QLocale>
#include <QProcess>
#include <QTemporaryFile>

namespace Vitre {

namespace {

// What follows the place, and not the language
constexpr char const* s_formats[] = { "LC_NUMERIC", "LC_TIME", "LC_MONETARY", "LC_PAPER", "LC_MEASUREMENT", "LC_NAME", "LC_ADDRESS", "LC_TELEPHONE" };

// Only those that the system has can be used.
QStringList InstalledLocales()
{
    QProcess process;
    process.start(QStringLiteral("locale"), { QStringLiteral("-a") });
    if (!process.waitForFinished(5000))
        return {};
    QStringList locales;
    for (auto const& line : QString::fromUtf8(process.readAllStandardOutput()).split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
        // Every program expects UTF-8 today.
        if (line.contains(QLatin1String("utf"), Qt::CaseInsensitive) && line.contains(QLatin1Char('_')))
            locales << line;
    }
    return locales;
}

QString NameOf(QString const& locale)
{
    QLocale const known(locale.section(QLatin1Char('.'), 0, 0));
    if (known.language() == QLocale::C)
        return locale;
    return QStringLiteral("%1 (%2)").arg(QLocale::languageToString(known.language()), QLocale::territoryToString(known.territory()));
}

class GeneralTab final : public SettingsTab {
    Q_OBJECT
public:
    GeneralTab()
    {
        // The language of the desktop itself, once an ISO has brought another one
        m_languages = ImportedLanguages();
        int const more = m_languages.empty() ? 0 : 58;
        (new QGroupBox(tr("Settings for the current user"), this))->setGeometry(13, 14, 353, 128 + more);
        Text(this, tr("Many programs support international settings for numbers, currencies, times, and dates."), 23, 32, 335, 30);
        auto const locales = InstalledLocales();
        auto const add = [&](QString const& name, int y) {
            Text(this, name, 23, y + 4, 120);
            auto* box = new QComboBox(this);
            box->setGeometry(145, y, 211, 21);
            box->setAccessibleName(name);
            box->addItem(tr("Default of the system"), QString());
            for (auto const& locale : locales)
                box->addItem(NameOf(locale), locale);
            connect(box, &QComboBox::activated, this, [this] {
                ShowExamples();
                Q_EMIT Modified();
            });
            return box;
        };
        if (more) {
            m_display = add(tr("Display language:"), 72);
            m_display->clear();
            m_display->addItem(tr("Default of the system"), QString());
            m_display->addItem(QStringLiteral("English"), QStringLiteral("en"));
            for (auto const& language : m_languages) {
                auto const id = QString::fromStdString(language);
                m_display->addItem(QLocale(id).nativeLanguageName(), id);
            }
            m_forAll = new QCheckBox(tr("Also for the &login screen and the boot screen"), this);
            m_forAll->setGeometry(145, 97, 215, 20);
            m_forAll->setVisible(QFileInfo::exists(QStringLiteral("/usr/local/share/Vitre32/Login/Vitre32/Settings.ini")));
            connect(m_forAll, &QCheckBox::clicked, this, &GeneralTab::Modified);
        }
        m_language = add(tr("Language of programs:"), 72 + more);
        m_formats = add(tr("Your locale (location):"), 102 + more);
        (new QGroupBox(tr("Appearance samples"), this))->setGeometry(13, 154 + more, 353, 122);
        int y = 174 + more;
        for (auto const& [name, label] : { std::pair { tr("Number:"), &m_number }, { tr("Currency:"), &m_currency }, { tr("Time:"), &m_time }, { tr("Short date:"), &m_short }, { tr("Long date:"), &m_long } }) {
            Text(this, name, 23, y, 90);
            *label = Text(this, {}, 120, y, 236);
            y += 19;
        }
        Text(this, tr("Programs use this from the next time you log on. More languages come from the packages of your system."), 15, 288 + more, 350, 30);
    }
    void Load(ConfigFile const& settings) override
    {
        auto const choose = [&](QComboBox* box, char const* name) {
            auto const value = QString::fromStdString(settings.Get("Environment", name).value_or(""));
            if (box->findData(value) < 0)
                box->addItem(NameOf(value), value);
            box->setCurrentIndex(box->findData(value));
        };
        if (m_display)
            m_display->setCurrentIndex(std::max(0, m_display->findData(QString::fromStdString(NextSession::ChosenLanguage(settings)))));
        choose(m_language, "LANG");
        choose(m_formats, s_formats[0]);
        ShowExamples();
    }
    void Save(ConfigFile& settings) override
    {
        auto const store = [&](char const* name, QComboBox const* box) {
            auto const value = box->currentData().toString().toStdString();
            value.empty() ? settings.Remove("Environment", name) : settings.Set("Environment", name, value);
        };
        if (m_display) {
            NextSession::SetLanguage(settings, m_display->currentData().toString().toStdString());
            if (m_forAll->isChecked())
                TellLoginScreen(settings);
        }
        store("LANG", m_language);
        for (auto const* name : s_formats)
            store(name, m_formats);
    }

private:
    void TellLoginScreen(ConfigFile const& settings)
    {
        m_forAll->setChecked(false);
        auto const texts = QString::fromStdString((XdgPaths::DataHome() / "Vitre32/Languages").string());
        QTemporaryFile copy;
        // That one has it at once.
        auto theirs = settings;
        theirs.Set("Shell", "Language", NextSession::ChosenLanguage(settings));
        if (copy.open() && theirs.Save(copy.fileName().toStdString()))
            RootDialog::Run(this, tr("Region and Language"), tr("change the login screen"), { QCoreApplication::applicationDirPath() + QStringLiteral("/ImportWindows"), QStringLiteral("--share-languages"), texts, copy.fileName() });
    }

    void ShowExamples()
    {
        auto chosen = m_formats->currentData().toString();
        if (chosen.isEmpty())
            chosen = m_language->currentData().toString();
        auto const locale = chosen.isEmpty() ? QLocale::system() : QLocale(chosen.section(QLatin1Char('.'), 0, 0));
        auto const now = QDateTime::currentDateTime();
        m_number->setText(locale.toString(123456789.0, 'f', 2));
        m_currency->setText(locale.toCurrencyString(123456789.0));
        m_time->setText(locale.toString(now.time(), QLocale::ShortFormat));
        m_short->setText(locale.toString(now.date(), QLocale::ShortFormat));
        m_long->setText(locale.toString(now.date(), QLocale::LongFormat));
    }
    std::vector<std::string> m_languages;
    QComboBox* m_display { nullptr };
    QCheckBox* m_forAll { nullptr };
    QComboBox* m_language;
    QComboBox* m_formats;
    QLabel* m_number;
    QLabel* m_currency;
    QLabel* m_time;
    QLabel* m_short;
    QLabel* m_long;
};

}

void ShowRegional()
{
    auto* window = new SettingsWindow(ForEdition(GeneralTab::tr("Regional Options"), GeneralTab::tr("Regional and Language Options"), GeneralTab::tr("Regional and Language Options")));
    window->setAttribute(Qt::WA_DeleteOnClose);
    window->SetSize(398, 423 + (ImportedLanguages().empty() ? 0 : 58));
    window->AddTab(new GeneralTab, GeneralTab::tr("General"), QStringLiteral("general"));
    window->show();
}

}

#include "Regional.moc"
