# With link-time optimization, which Fedora turns on, the linker of binutils loses
# functions of the static libraries: "undefined reference to Vitre::Import::Bytes::U32".
%global _lto_cflags %{nil}

Name:           vitre32
Version:        0.1.0
Release:        %{?vitre_release}%{!?vitre_release:1}%{?dist}
Summary:        Wayland desktop that replicates Windows 2000, XP, Vista and 7
License:        BSD-2-Clause AND LGPL-2.1-or-later AND GPL-2.0-or-later
URL:            https://github.com/hattozo/vitre32
Source0:        vitre32.tar.gz

BuildRequires:  cmake ninja-build gcc-c++ pkgconf wayland-devel wayland-protocols-devel
BuildRequires:  qt6-qtbase-devel qt6-qtbase-private-devel qt6-qtwayland-devel qt6-qtmultimedia-devel qt6-qtsvg-devel
BuildRequires:  pkgconfig(wlroots-0.20) pkgconfig(wayland-server) pkgconfig(xkbcommon) pkgconfig(libinput)
BuildRequires:  pkgconfig(libdrm) pkgconfig(gbm) pkgconfig(pixman-1) pkgconfig(pangocairo) pkgconfig(fontconfig)
BuildRequires:  pkgconfig(freetype2) pkgconfig(libpng) pkgconfig(xcb) pkgconfig(xcb-ewmh) pkgconfig(xcb-icccm) pkgconfig(egl) pkgconfig(glesv2) pkgconfig(libpipewire-0.3)
BuildRequires:  pam-devel
# The boot screen has as few libraries as possible in the initramfs.
BuildRequires:  libstdc++-static
# It uses parts of Qt that change with every version.
%{?_qt6:Requires: %{_qt6}%{?_isa} = %{_qt6_version}}
Requires:       xorg-x11-server-Xwayland dbus-daemon adwaita-icon-theme shared-mime-info 7zip tar zstd util-linux udisks2
Recommends:     xdg-desktop-portal pipewire wireplumber qt6-qtsvg qt6-qtmultimedia
Suggests:       NetworkManager pam-kwallet alsa-utils ffmpeg-free polkit wine fluidsynth fluid-soundfont-gm ddcutil ntfsprogs dosfstools efibootmgr

%description
A desktop environment with its own compositor, taskbar, Explorer, Control Panel,
Notepad, Paint, Media Player and login screen. It contains no files from
Microsoft: the pictures, sounds and fonts come from the ISO of a Windows version
that you own.

%prep
%autosetup -n vitre32

%build
%cmake -G Ninja -DBUILD_TESTING=OFF -DCMAKE_INSTALL_LIBEXECDIR=lib
%cmake_build

%install
%cmake_install

%preun
if [ "$1" = 0 ]; then %{_prefix}/lib/Vitre32/SetUpLogin disable || :; fi

%post
%{_prefix}/lib/Vitre32/SetUpLogin update || :

%files
%license LICENSE Licenses
%{_bindir}/vitre32
%{_bindir}/vitre32-login
%{_prefix}/lib/systemd/system/vitre32-logon.service
%{_prefix}/lib/systemd/user/vitre32-session.target
%{_prefix}/lib/systemd/system/vitre32-boot-screen.service
%{_prefix}/lib/systemd/system/emergency.service.d/vitre32.conf
%{_prefix}/lib/systemd/system/rescue.service.d/vitre32.conf
%{_prefix}/lib/systemd/system/getty@tty1.service.d/vitre32.conf
%{_prefix}/lib/systemd/system/emergency.service.d/vitre32-recovery.conf
%{_prefix}/lib/systemd/system/vitre32-recovery.service
%{_prefix}/lib/systemd/system/vitre32-recovery-start.service
%{_prefix}/lib/systemd/system-generators/vitre32-safe-mode
%{_prefix}/lib/dracut/modules.d/90vitre32
%{_prefix}/lib/initcpio
%{_datadir}/initramfs-tools
%{_prefix}/lib/sysusers.d/vitre32-login.conf
%{_prefix}/lib/systemd/system/vitre32-keep-screen.service
%{_prefix}/lib/Vitre32
%{_libdir}/libVitre32QtTheme.so*
%{_libdir}/qt6/plugins/*/*vitre32*.so
%{_datadir}/Vitre32
%{_datadir}/applications/org.vitre32.*.desktop
%{_datadir}/applications/vitre32-mimeapps.list
%{_datadir}/wayland-sessions/Vitre32.desktop
%{_datadir}/xdg-desktop-portal/portals/vitre32.portal
%{_datadir}/xdg-desktop-portal/vitre32-portals.conf

%changelog
