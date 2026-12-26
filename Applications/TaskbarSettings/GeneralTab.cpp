// SPDX-License-Identifier: BSD-2-Clause
#include "GeneralTab.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreShell/Banner.h>

#include <QCheckBox>
#include <QLabel>
#include <QPainter>

namespace Vitre {

// The measures of both pages are those of Windows 2000.
GeneralTab::GeneralTab()
    : m_preview(new QLabel(this))
{
    m_preview->setGeometry(23, 26, 274, 130);
    // Windows Vista has other pictures, which are not imported, and more choices.
    bool const isVista = XdgPaths::IsSince("Vista");
    m_preview->setVisible(!isVista);
    int y = isVista ? 27 : 177;
    int const pitch = XdgPaths::Edition() == "XP" ? 21 : 25; // for one more
    auto const add = [&](QString const& text) {
        auto* box = new QCheckBox(text, this);
        box->setGeometry(24, y, 260, 17);
        y += pitch;
        connect(box, &QCheckBox::clicked, this, [this] {
            ShowPreview();
            Q_EMIT Modified();
        });
        return box;
    };
    if (XdgPaths::Edition() != "2000")
        m_locked = add(tr("&Lock the taskbar"));
    m_onTop = add(tr("Always on &top"));
    m_autoHide = add(tr("A&uto hide"));
    m_smallIcons = add(tr("Show &small icons in Start menu"));
    m_clock = add(tr("Show &clock"));
    m_quickLaunch = add(tr("Show &Quick Launch"));
    if (isVista) {
        m_smallIcons->hide(); // its start menu has none
        for (auto* box : { m_clock, m_quickLaunch })
            box->move(box->x(), box->y() - 25);
        y -= 25;
        m_group = add(tr("&Group similar taskbar buttons"));
        m_thumbnails = add(tr("Show &window previews (thumbnails)"));
    }
    // Windows 2000 has no such box. It is beside the one that it depends on.
    m_clock->resize(110, 17);
    m_seconds = new QCheckBox(tr("Show s&econds"), this);
    m_seconds->setGeometry(150, m_clock->y(), 130, 17);
    connect(m_seconds, &QCheckBox::clicked, this, &GeneralTab::SecondsChosen);
    connect(m_clock, &QCheckBox::toggled, m_seconds, &QWidget::setEnabled);
}

void GeneralTab::Load(ConfigFile const& settings)
{
    if (m_locked)
        m_locked->setChecked(settings.GetBool("Taskbar", "Locked").value_or(true));
    m_onTop->setChecked(settings.GetBool("Taskbar", "AlwaysOnTop").value_or(true));
    m_autoHide->setChecked(settings.GetBool("Taskbar", "AutoHide").value_or(false));
    m_clock->setChecked(settings.GetBool("Taskbar", "ShowClock").value_or(true));
    m_seconds->setEnabled(m_clock->isChecked());
    m_quickLaunch->setChecked(settings.GetBool("Taskbar", "ShowQuickLaunch").value_or(true));
    m_smallIcons->setChecked(settings.GetBool("StartMenu", "SmallIcons").value_or(false));
    if (m_group) {
        m_group->setChecked(settings.GetBool("Taskbar", "Group").value_or(true));
        m_thumbnails->setChecked(settings.GetBool("Taskbar", "Thumbnails").value_or(true));
    }
    ShowPreview();
}

void GeneralTab::SetSeconds(bool shown) { m_seconds->setChecked(shown); }

void GeneralTab::Save(ConfigFile& settings)
{
    auto const set = [&](char const* section, char const* key, QCheckBox const* box) { settings.Set(section, key, box->isChecked() ? "true" : "false"); };
    if (m_locked)
        set("Taskbar", "Locked", m_locked);
    set("Taskbar", "AlwaysOnTop", m_onTop);
    set("Taskbar", "AutoHide", m_autoHide);
    set("Taskbar", "ShowClock", m_clock);
    set("Taskbar", "ShowQuickLaunch", m_quickLaunch);
    set("StartMenu", "SmallIcons", m_smallIcons);
    if (m_group) {
        set("Taskbar", "Group", m_group);
        set("Taskbar", "Thumbnails", m_thumbnails);
    }
}

// Put together from the pieces that explorer.exe has for this.
void GeneralTab::ShowPreview()
{
    auto const desktop = ImportedBitmap("TaskbarPreview");
    if (desktop.isNull())
        return;
    QImage picture(m_preview->size(), QImage::Format_RGB32);
    {
        QPainter painter(&picture);
        painter.drawPixmap(0, 0, desktop);
        if (!m_smallIcons->isChecked())
            painter.drawPixmap(2, 0, ImportedBitmap("TaskbarPreviewMenu"));
        if (!m_autoHide->isChecked()) {
            painter.drawPixmap(3, 100, ImportedBitmap("TaskbarPreviewBar"));
            if (!m_clock->isChecked())
                painter.drawPixmap(3 + 269 - 79 - 3, 103, ImportedBitmap("TaskbarPreviewTray"));
        }
    }
    // The gray of the time before color schemes had one of their own
    auto const& theme = ThemeWatcher::Instance().Current();
    auto const face = ToQColor(theme[ColorRole::ButtonFace]).rgb();
    for (int y = 0; y < picture.height(); ++y) {
        for (int x = 0; x < picture.width(); ++x) {
            if (picture.pixel(x, y) == 0xffc0c0c0)
                picture.setPixel(x, y, face);
        }
    }
    m_preview->setPixmap(QPixmap::fromImage(picture));
}

}
