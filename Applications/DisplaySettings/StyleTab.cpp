// SPDX-License-Identifier: BSD-2-Clause
#include "StyleTab.h"
#include "AppearancePreview.h"

#include <LibVitreCore/Sound.h>
#include <LibVitreCore/XdgPaths.h>

#include <QApplication>
#include <QBoxLayout>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QInputDialog>
#include <QLabel>
#include <QMessageBox>
#include <QProcess>
#include <QPushButton>
#include <QTimer>

#include <map>

namespace Vitre {

// Classic schemes have the size in their names, which come from Windows 2000.
static std::pair<QString, QString> SplitClassic(QString name)
{
    for (auto const& [ending, size] : { std::pair { " (extra large)", "Extra Large Fonts" }, { " (large)", "Large Fonts" } }) {
        if (name.endsWith(QLatin1String(ending)))
            return { name.chopped(qsizetype(qstrlen(ending))), QLatin1String(size) };
    }
    return { name, QStringLiteral("Normal") };
}

StyleTab::StyleTab(BackgroundTab const& background)
    : m_preview(new AppearancePreview)
    , m_styles(new QComboBox)
    , m_colors(new QComboBox)
    , m_sizes(new QComboBox)
    , m_advanced(new AppearanceTab(background))
    , m_effects(new EffectsTab)
{
    m_advanced->setParent(this);
    m_effects->setParent(this);
    m_advanced->hide();
    m_effects->hide();
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(11, 11, 11, 11);
    layout->addWidget(m_preview, 0, Qt::AlignHCenter);
    layout->addSpacing(8);
    auto* row = new QHBoxLayout;
    auto* choices = new QVBoxLayout;
    choices->setSpacing(3);
    for (auto const& [text, box] : { std::pair { tr("&Windows and buttons:"), m_styles }, { tr("&Color scheme:"), m_colors }, { tr("&Font size:"), m_sizes } }) {
        auto* label = new QLabel(text);
        label->setBuddy(box);
        box->setFixedWidth(206);
        choices->addWidget(label);
        choices->addWidget(box);
        choices->addSpacing(5);
    }
    row->addLayout(choices);
    row->addStretch(1);
    auto* buttons = new QVBoxLayout;
    auto* effects = new QPushButton(tr("&Effects..."));
    auto* advanced = new QPushButton(tr("A&dvanced"));
    buttons->addStretch(1);
    for (auto* button : { effects, advanced }) {
        button->setFixedSize(84, 23);
        buttons->addWidget(button);
    }
    buttons->addSpacing(8);
    row->addLayout(buttons);
    layout->addLayout(row);
    layout->addStretch(1);

    connect(m_styles, &QComboBox::activated, this, [this] {
        if (m_styles->currentIndex() == m_styles->count() - 1) {
            Browse();
            return;
        }
        Fill(m_styles->currentText(), {}, m_sizes->currentText());
        Show();
    });
    connect(m_colors, &QComboBox::activated, this, [this] {
        Fill(m_styles->currentText(), m_colors->currentText(), m_sizes->currentText());
        Show();
    });
    connect(m_sizes, &QComboBox::activated, this, &StyleTab::Show);
    connect(effects, &QPushButton::clicked, this, [this] { m_effectsChanged |= OpenPage(*m_effects, tr("Effects")); });
    connect(advanced, &QPushButton::clicked, this, [this] { m_advancedChanged |= OpenPage(*m_advanced, tr("Advanced Appearance")); });
}

void StyleTab::List()
{
    m_entries.clear();
    std::map<QString, QString> files; // the user's own come first
    for (auto const& resources : XdgPaths::ResourceDirs()) {
        for (auto const& file : QDir(QString::fromStdString((resources / "Schemes").string())).entryInfoList({ QStringLiteral("*.ini") }, QDir::Files))
            files.emplace(file.completeBaseName(), file.absoluteFilePath());
    }
    for (auto const& [name, path] : files) {
        auto const file = ConfigFile::Load(path.toStdString());
        if (!file)
            continue;
        auto const get = [&](char const* key) { return QString::fromStdString(file->Get("Style", key).value_or("")); };
        if (!get("Style").isEmpty()) {
            m_entries << Entry { name, path, get("Style"), get("Color"), get("Size") };
        } else {
            auto const [color, size] = SplitClassic(name);
            m_entries << Entry { name, path, tr("Windows Classic style"), color, size };
        }
    }
}

// What one box offers depends on those above it.
void StyleTab::Fill(QString const& style, QString const& color, QString const& size)
{
    auto const collect = [this](QComboBox& box, QString Entry::* what, QString const& wanted, auto const& fits, QString const& usual) {
        QStringList all;
        for (auto const& entry : m_entries) {
            if (fits(entry) && !all.contains(entry.*what))
                all << entry.*what;
        }
        box.clear();
        box.addItems(all);
        int const index = int(std::max<qsizetype>(0, all.contains(wanted) ? all.indexOf(wanted) : all.indexOf(usual)));
        box.setCurrentIndex(all.isEmpty() ? -1 : index);
    };
    collect(*m_styles, &Entry::style, style, [](Entry const&) { return true; }, {});
    m_styles->addItem(tr("Browse..."));
    auto const ofStyle = [this](Entry const& entry) { return entry.style == m_styles->currentText(); };
    collect(*m_colors, &Entry::color, color, ofStyle, QStringLiteral("Windows Standard"));
    collect(*m_sizes, &Entry::size, size, [&](Entry const& entry) { return ofStyle(entry) && entry.color == m_colors->currentText(); }, QStringLiteral("Normal"));
    // From small to large
    if (int const normal = m_sizes->findText(QStringLiteral("Normal")); normal > 0) {
        auto const now = m_sizes->currentText();
        m_sizes->removeItem(normal);
        m_sizes->insertItem(0, QStringLiteral("Normal"));
        m_sizes->setCurrentIndex(m_sizes->findText(now));
    }
}

QString StyleTab::Scheme() const
{
    for (auto const& entry : m_entries) {
        if (entry.style == m_styles->currentText() && entry.color == m_colors->currentText() && entry.size == m_sizes->currentText())
            return entry.scheme;
    }
    return {};
}

void StyleTab::Show()
{
    for (auto const& entry : m_entries) {
        if (entry.scheme != Scheme())
            continue;
        if (auto const theme = Theme::Load(entry.path.toStdString()))
            m_preview->Show(*theme);
    }
    m_chosen = true;
    m_advancedChanged = false;
    Q_EMIT Modified();
}

void StyleTab::Choose(QString const& scheme)
{
    for (auto const& entry : QList(m_entries)) {
        if (entry.scheme != scheme)
            continue;
        Fill(entry.style, entry.color, entry.size);
        Show();
        return;
    }
}

// Any visual style that somebody made for Windows XP
void StyleTab::Browse()
{
    auto const before = Scheme();
    auto const goBack = [&] {
        // "Browse..." itself can't stay chosen.
        auto const theme = Theme::ActivePath().stem().string();
        for (auto const& entry : QList(m_entries)) {
            if (entry.scheme == (before.isEmpty() ? QString::fromStdString(theme) : before)) {
                Fill(entry.style, entry.color, entry.size);
                return;
            }
        }
        m_styles->setCurrentIndex(0);
    };
    auto const file = QFileDialog::getOpenFileName(this, tr("Open Visual Style"), QDir::homePath(), tr("Visual Styles (*.msstyles)"));
    if (file.isEmpty()) {
        goBack();
        return;
    }
    // The file may come from anywhere, so another process reads it.
    QProcess import;
    import.start(QCoreApplication::applicationDirPath() + QStringLiteral("/ImportWindows"), { QStringLiteral("--style"), file });
    QApplication::setOverrideCursor(Qt::WaitCursor);
    bool const ended = import.waitForFinished(60000);
    QApplication::restoreOverrideCursor();
    auto const names = QString::fromUtf8(import.readAllStandardOutput()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    if (!ended || import.exitCode() != 0 || names.isEmpty()) {
        goBack();
        auto const why = QString::fromUtf8(import.readAllStandardError()).trimmed().section(QStringLiteral("ImportWindows: "), -1);
        QMessageBox::warning(this, tr("Display Properties"), tr("\"%1\" can't be used as a visual style. Only those for Windows XP work.\n\n%2").arg(QFileInfo(file).fileName(), why));
        return;
    }
    List();
    Choose(names.first());
}

bool StyleTab::OpenPage(SettingsTab& page, QString const& title)
{
    QDialog dialog(this);
    dialog.setWindowTitle(title);
    auto* layout = new QVBoxLayout(&dialog);
    page.setParent(&dialog);
    layout->addWidget(&page);
    page.show();
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    bool changed = false;
    auto const connection = connect(&page, &SettingsTab::Modified, this, [&changed] { changed = true; });
    bool const accepted = dialog.exec() == QDialog::Accepted;
    disconnect(connection);
    page.hide();
    page.setParent(this);
    if (accepted && changed) {
        Q_EMIT Modified();
        return true;
    }
    if (!accepted)
        page.Load(ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}));
    return false;
}

void StyleTab::Load(ConfigFile const& settings)
{
    QSignalBlocker const blocker(this);
    m_advanced->Load(settings);
    m_effects->Load(settings);
    List();
    Choose(QString::fromStdString(Theme::ActivePath().stem().string()));
    m_chosen = m_advancedChanged = m_effectsChanged = false;
}

void StyleTab::Save(ConfigFile& settings)
{
    if (m_effectsChanged)
        m_effects->Save(settings);
    if (m_advancedChanged) {
        m_advanced->Save(settings);
    } else if (auto const scheme = Scheme(); m_chosen && !scheme.isEmpty()) {
        settings.Set("Theme", "Scheme", scheme.toStdString());
        settings.Remove("Desktop", "Color"); // each brings its own
    }
}

// Themes

static QDir OwnThemes() { return QDir(QString::fromStdString((XdgPaths::DataHome() / "Vitre32/Themes").string())); }

ThemesTab::ThemesTab(BackgroundTab& background, StyleTab& style)
    : m_background(background)
    , m_style(style)
    , m_themes(new QComboBox)
    , m_delete(new QPushButton(tr("&Delete")))
    , m_sample(new AppearancePreview)
{
    m_sample->setFixedSize(351, 222);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(11, 11, 11, 11);
    auto* text = new QLabel(tr("A theme is a background plus a set of sounds, icons, and other elements to help you personalize your computer with one click."));
    text->setWordWrap(true);
    layout->addWidget(text);
    layout->addSpacing(4);
    auto* label = new QLabel(tr("&Theme:"));
    label->setBuddy(m_themes);
    layout->addWidget(label);
    auto* row = new QHBoxLayout;
    auto* saveAs = new QPushButton(tr("Sa&ve As..."));
    row->addWidget(m_themes, 1);
    for (auto* button : { saveAs, m_delete }) {
        button->setFixedSize(75, 23);
        row->addWidget(button);
    }
    layout->addLayout(row);
    layout->addSpacing(4);
    layout->addWidget(new QLabel(tr("Sample:")));
    layout->addWidget(m_sample, 0, Qt::AlignHCenter);
    layout->addStretch(1);
    connect(m_themes, &QComboBox::activated, this, &ThemesTab::Choose);
    connect(saveAs, &QPushButton::clicked, this, &ThemesTab::SaveAs);
    connect(m_delete, &QPushButton::clicked, this, &ThemesTab::Delete);
    // What is changed on the other pages belongs to no theme any more.
    for (SettingsTab* page : { static_cast<SettingsTab*>(&background), static_cast<SettingsTab*>(&style) }) {
        connect(page, &SettingsTab::Modified, this, [this] {
            if (!m_choosing)
                List({});
            ShowSample();
        });
    }
}

void ThemesTab::List(QString const& current)
{
    m_themes->clear();
    if (current.isEmpty())
        m_themes->addItem(tr("Modified Theme"));
    m_themes->addItem(QStringLiteral("Windows XP"), QStringLiteral("xp"));
    m_themes->addItem(tr("Windows Classic"), QStringLiteral("classic"));
    for (auto const& file : OwnThemes().entryInfoList({ QStringLiteral("*.ini") }, QDir::Files, QDir::Name))
        m_themes->addItem(file.completeBaseName(), file.absoluteFilePath());
    m_themes->setCurrentIndex(std::max(0, m_themes->findText(current)));
    m_delete->setEnabled(m_themes->currentData().toString().startsWith(QLatin1Char('/')));
}

void ThemesTab::Choose()
{
    auto const id = m_themes->currentData().toString();
    if (id.isEmpty())
        return;
    m_choosing = true;
    auto const name = m_themes->currentText();
    if (id == QLatin1String("xp") || id == QLatin1String("classic")) {
        bool const isXp = id == QLatin1String("xp");
        auto const bliss = XdgPaths::FindResource("Wallpapers/Bliss.jpg");
        m_background.Choose(isXp && bliss ? QString::fromStdString(bliss->string()) : QString(), QStringLiteral("Fill"));
        m_style.Choose(isXp ? QStringLiteral("Windows XP style - Default (blue)") : QStringLiteral("Windows Standard"));
        m_sounds = QLatin1String(Sound::DefaultScheme);
    } else if (auto const theme = ConfigFile::Load(id.toStdString())) {
        auto const get = [&](char const* section, char const* key) { return QString::fromStdString(theme->Get(section, key).value_or("")); };
        m_background.Choose(get("Desktop", "Wallpaper"), get("Desktop", "WallpaperMode"));
        m_style.Choose(get("Theme", "Scheme"));
        m_sounds = get("Sounds", "Scheme");
    }
    m_choosing = false;
    List(name);
    ShowSample();
    Q_EMIT Modified();
}

void ThemesTab::ShowSample()
{
    auto const path = XdgPaths::FindResource("Schemes/" + m_style.Scheme().toStdString() + ".ini");
    if (auto const theme = path ? Theme::Load(*path) : std::nullopt)
        m_sample->Show(*theme);
    m_sample->ShowOn(QPixmap(m_background.Wallpaper()));
}

void ThemesTab::SaveAs()
{
    auto const name = QInputDialog::getText(this, tr("Save As"), tr("Save this theme as:"), QLineEdit::Normal, tr("My Favorite Theme")).trimmed();
    if (name.isEmpty())
        return;
    ConfigFile theme;
    theme.Set("Theme", "Scheme", m_style.Scheme().toStdString());
    theme.Set("Desktop", "Wallpaper", m_background.Wallpaper().toStdString());
    theme.Set("Desktop", "WallpaperMode", m_background.Mode().toStdString());
    theme.Set("Sounds", "Scheme", m_sounds.toStdString());
    if (name.contains(QLatin1Char('/')) || name.startsWith(QLatin1Char('.')) || !OwnThemes().mkpath(QStringLiteral(".")) || !theme.Save(OwnThemes().filePath(name + QStringLiteral(".ini")).toStdString())) {
        QMessageBox::warning(this, tr("Save As"), tr("The theme could not be saved as \"%1\".").arg(name));
        return;
    }
    List(name);
    Q_EMIT Modified();
}

void ThemesTab::Delete()
{
    auto const name = m_themes->currentText();
    if (QMessageBox::question(this, tr("Delete Theme"), tr("Do you want to delete the theme \"%1\"?").arg(name)) != QMessageBox::Yes)
        return;
    QFile::remove(OwnThemes().filePath(name + QStringLiteral(".ini")));
    List({});
    Q_EMIT Modified();
}

void ThemesTab::Load(ConfigFile const& settings)
{
    m_sounds = QString::fromStdString(settings.Get("Sounds", "Scheme").value_or(Sound::DefaultScheme));
    bool const isUntouched = !settings.Get("Theme", "Scheme") && !settings.Get("Desktop", "Wallpaper");
    List(QString::fromStdString(settings.Get("Theme", "Name").value_or(isUntouched ? "Windows XP" : "")));
    QTimer::singleShot(0, this, &ThemesTab::ShowSample); // once the other pages are loaded, too
}

void ThemesTab::Save(ConfigFile& settings)
{
    bool const hasName = !m_themes->currentData().toString().isEmpty();
    settings.Set("Theme", "Name", hasName ? m_themes->currentText().toStdString() : "");
    if (hasName)
        settings.Set("Sounds", "Scheme", m_sounds.toStdString());
}

}
