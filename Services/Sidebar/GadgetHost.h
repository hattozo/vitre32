// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Gadget.h"

#include <QObject>
#include <QPointer>

#include <map>
#include <memory>

class QMenu;

namespace Vitre {

class DesktopGadget;
class GadgetGallery;
class LayerKeeper;
class SidebarWindow;

// Knows all gadgets, those in the Sidebar and those on the desktop, and lets them change
// from one to the other.
class GadgetHost final : public QObject {
    Q_OBJECT
public:
    static GadgetHost& Instance();

    // Puts those on the desktop that belong there. To be called once there is a session.
    void Start();
    void SetVisible(bool); // for the moment, as the user logs off

    QList<Gadget::Entry> const& Entries() const { return m_entries; }
    Gadget::Entry* Find(int number);
    void SaveOrder(QList<int> const& docked); // of those in the Sidebar
    void Add(QString const& kind);
    void Close(int number);
    void Undock(int number, QPoint place);
    void Dock(int number, int y);
    void Moved(int number, QPoint place); // to another place on the desktop
    void ShowOptions(Gadget&);
    void OpenGallery();
    // In front of the windows, until the user goes on with one of them
    void BringToFront();
    bool IsInFront() const { return m_isInFront; }
    void SetSidebar(SidebarWindow*);
    SidebarWindow* Sidebar() const;
    // What the menus of a gadget and of the Sidebar begin with
    void FillMenu(QMenu&, Gadget*);

Q_SIGNALS:
    void FrontChanged();

private:
    GadgetHost();
    ~GadgetHost() override;
    void Show(int number);
    QPoint FreePlace(QSize) const;
    void Save() const { Gadget::Save(m_entries); }

    QList<Gadget::Entry> m_entries;
    std::map<int, std::unique_ptr<LayerKeeper>> m_keepers;
    std::map<int, DesktopGadget*> m_windows;
    QPointer<SidebarWindow> m_sidebar;
    QPointer<GadgetGallery> m_gallery;
    QPointer<QWidget> m_options;
    class ShellClient* m_shell { nullptr };
    bool m_isInFront { false };
};

}
