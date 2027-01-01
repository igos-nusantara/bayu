# Builds the whole Bayu monorepo. Sources come from packaging/rpmbuild.sh:
# Source0 is `git archive` of the repository, Source1 the pinned Skia checkout
# that bayu-toolkit builds (components/bayu-toolkit/scripts/fetch-skia.sh),
# Source2 the crates bayu-computer-use builds with (cargo vendor).
#
# One build, one package per component (bayu-toolkit, bayu-terminal...; the
# list is in docs/building.md). bayu-desktop is the metapackage that pulls them
# all in with the system services a desktop needs: it keeps the name the
# images, nabau and installed systems know, so `dnf upgrade` moves the files of
# the old single bayu-desktop to the component packages in one transaction.
# A staged file that no %files lists fails the build.
%global debug_package %{nil}
%global _unpackaged_files_terminate_build 1
%global _missing_doc_files_terminate_build 1
# Every component package needs the libraries of the same build: their ABI is
# not versioned, so the soname alone does not say which build they come from.
%global same_build %{version}-%{release}
%global toolkit_req Requires: bayu-toolkit%{?_isa} = %{same_build}
%global framework_req Requires: bayu-framework%{?_isa} = %{same_build}
# The old single bayu-desktop owned every file: install a component package
# only together with the bayu-desktop of its build, never beside an old one.
%global split_conflicts Conflicts: bayu-desktop < %{same_build}
%global __brp_mangle_shebangs %{nil}

Name:           bayu-desktop
Version:        %{?bayu_version}%{!?bayu_version:0.1.0}
Release:        %{?bayu_release}%{!?bayu_release:1}%{?dist}
Summary:        Bayu desktop environment (metapackage)
License:        GPL-3.0-or-later AND BSD-3-Clause
URL:            https://github.com/igos-nusantara/bayu
Source0:        bayu-%{version}.tar.gz
Source1:        skia.tar.gz
Source2:        computer-use-vendor.tar.gz

BuildRequires:  git cmake ninja-build pkgconf clang gcc-c++ python3 gettext
BuildRequires:  gtk-update-icon-cache libxcrypt-devel libzip-devel pam-devel
BuildRequires:  pkgconfig(wayland-client) pkgconfig(wayland-server) pkgconfig(wayland-egl)
BuildRequires:  pkgconfig(wayland-scanner) pkgconfig(wayland-protocols) pkgconfig(egl) pkgconfig(glesv2)
BuildRequires:  pkgconfig(xkbcommon) pkgconfig(libsystemd) pkgconfig(fontconfig) pkgconfig(freetype2)
BuildRequires:  pkgconfig(harfbuzz) pkgconfig(icu-uc) pkgconfig(icu-i18n) pkgconfig(expat)
BuildRequires:  pkgconfig(libpng) pkgconfig(libjpeg) pkgconfig(zlib) pkgconfig(libwebp)
BuildRequires:  pkgconfig(libtiff-4) pkgconfig(libheif) pkgconfig(libjxl) pkgconfig(libjxl_threads)
BuildRequires:  pkgconfig(libpipewire-0.3) pkgconfig(libspa-0.2) pkgconfig(gbm) pkgconfig(libdrm)
BuildRequires:  pkgconfig(libavcodec) pkgconfig(libavformat) pkgconfig(libavutil) pkgconfig(libswscale)
BuildRequires:  pkgconfig(libva) pkgconfig(libinput) pkgconfig(libseat) pkgconfig(libudev)
BuildRequires:  pkgconfig(xcb) pkgconfig(xcb-composite) pkgconfig(xcb-xfixes) pkgconfig(xcb-shape)
BuildRequires:  pkgconfig(xcb-sync) pkgconfig(xcursor) pkgconfig(libpcre2-16) pkgconfig(libpcre2-8)
BuildRequires:  pkgconfig(libarchive) pkgconfig(fuse3) pkgconfig(libmtp) pkgconfig(smbclient)
BuildRequires:  pkgconfig(libssh) pkgconfig(libcurl) pkgconfig(libical) pkgconfig(librsvg-2.0)
BuildRequires:  flatpak-devel cups-devel
BuildRequires:  cargo rust
BuildRequires:  qt6-qtbase-devel qt6-qtbase-private-devel qt6-qtdeclarative-devel

# The components, all of the same build.
Requires:       bayu-toolkit%{?_isa} = %{same_build}
Requires:       bayu-framework%{?_isa} = %{same_build}
Requires:       bayu-qt-plugins%{?_isa} = %{same_build}
Requires:       bayu-core%{?_isa} = %{same_build}
Requires:       bayu-compositor%{?_isa} = %{same_build}
Requires:       bayu-dm%{?_isa} = %{same_build}
Requires:       bayu-filemanager%{?_isa} = %{same_build}
Requires:       bayu-terminal%{?_isa} = %{same_build}
Requires:       bayu-settings%{?_isa} = %{same_build}
Requires:       bayu-system-monitor%{?_isa} = %{same_build}
Requires:       bayu-text-editor%{?_isa} = %{same_build}
Requires:       bayu-calendar%{?_isa} = %{same_build}
Requires:       bayu-store%{?_isa} = %{same_build}
Requires:       xdg-desktop-portal-bayu%{?_isa} = %{same_build}
Requires:       bayu-computer-use%{?_isa} = %{same_build}
Requires:       bayu-icons = %{same_build}
Requires:       bayu-gtk-theme = %{same_build}
Requires:       bayu-wallpapers = %{same_build}

# Runtime services, from upstream's getting-started step 4.
Requires:       accountsservice polkit gsettings-desktop-schemas xdg-user-dirs
Requires:       redhat-display-fonts redhat-text-fonts
# Settings > System Update and the bar's updates: the system's updates and
# the offline update that installs them at a restart.
Requires:       PackageKit
Requires:       NetworkManager NetworkManager-wifi bluez upower (power-profiles-daemon or tuned-ppd) udisks2 fuse3
Requires:       pipewire pipewire-pulseaudio wireplumber gnome-keyring
# xdg-desktop-portal offers OpenURI, how Flatpak apps open links and show a
# file in its folder, only with an AppChooser backend: the GTK portal's.
Requires:       xdg-desktop-portal-gtk adwaita-icon-theme
Requires:       glibc-langpack-en
# xdg-open opens links, from the terminal's Ctrl+click and from command-line
# programs; wl-copy is how those programs copy to the clipboard (Claude Code's
# own selection does). Without them both fail silently.
Requires:       xdg-utils wl-clipboard
# Hardware (issue #73): USB Wi-Fi adapters that first show up as a CD with
# their driver (usb_modeswitch, from packaging/usb-modeswitch), printers found
# on USB and on the network and set up with their driver (Settings > Printers),
# foomatic for those no other driver knows, such as Epson dot-matrix printers
# (issue #165), scanners, and the tools that show what hardware is there (lsusb, lspci...).
Requires:       usb_modeswitch usb_modeswitch-data
Requires:       cups cups-filters cups-browsed ipp-usb system-config-printer-udev avahi nss-mdns
Requires:       hplip gutenprint-cups splix foomatic foomatic-db-ppds
Requires:       sane-backends sane-airscan
Requires:       usbutils pciutils lshw dmidecode hwinfo lm_sensors smartmontools nvme-cli iw ethtool hdparm

%description
Bayu is a Wayland desktop environment forked from Cutefish
(https://github.com/cutefishos): compositor, shell, session, display
manager, file manager, settings, terminal and the apps around them.

This metapackage installs all of them, with the system services they use.

%package -n bayu-toolkit
Summary:        Bayu's UI toolkit: the libraries every Bayu application links
%{split_conflicts}

%description -n bayu-toolkit
bayu-toolkit draws Bayu's applications with Skia on Wayland: widgets, text,
images and the protocols the compositor offers them.

%package -n bayu-toolkit-devel
Summary:        Headers and CMake configuration of bayu-toolkit
Requires:       bayu-toolkit%{?_isa} = %{same_build}
%{split_conflicts}

%description -n bayu-toolkit-devel
The headers, CMake package (BayuToolkit) and translation helpers to build
applications with bayu-toolkit.

%package -n bayu-framework
Summary:        Bayu's client libraries for the system services and files
%{toolkit_req}
%{split_conflicts}

%description -n bayu-framework
Libraries the Bayu applications share: clients of accounts, appearance,
audio, Bluetooth, displays, NetworkManager, PackageKit, power profiles,
time and date, UPower, and the file operations and thumbnails.

%package -n bayu-framework-devel
Summary:        Headers and CMake configuration of bayu-framework
Requires:       bayu-framework%{?_isa} = %{same_build}
Requires:       bayu-toolkit-devel%{?_isa} = %{same_build}
%{split_conflicts}

%description -n bayu-framework-devel
The headers and CMake packages (BayuClients, BayuFiles) of bayu-framework.

%package -n bayu-qt-plugins
Summary:        Bayu's Qt platform theme, style and image formats
%{split_conflicts}

%description -n bayu-qt-plugins
Makes Qt applications look and scroll like Bayu's: the platform theme, the
style, touchpad scrolling, and HEIF, JPEG XL and SVG (librsvg) images.

%package -n bayu-core
Summary:        Bayu session, services, polkit agent and app runtime
%{toolkit_req}
%{framework_req}
%{split_conflicts}
# dbus-update-activation-environment: the session hands its environment
# (WAYLAND_DISPLAY, XDG_CURRENT_DESKTOP) to D-Bus and systemd services.
Requires:       dbus-tools
# Default UI and fixed-width fonts (60-bayu-noto-mono.conf).
Requires:       google-noto-sans-vf-fonts google-noto-sans-mono-vf-fonts

%description -n bayu-core
The Bayu Wayland session and the services around it: bayu-session,
bayu-services, the polkit agent, the app runtime, the screen recorder, the
locales and privacy helpers, and the default fonts.

%package -n bayu-compositor
Summary:        Bayu's Wayland compositor and shell
%{toolkit_req}
%{framework_req}
%{split_conflicts}
Requires:       xorg-x11-server-Xwayland mesa-dri-drivers mesa-libEGL mesa-libgbm

%description -n bayu-compositor
The Bayu compositor: windows, the bar, the dock, the launcher, the control
center, notifications, screenshots and the lock screen.

%package -n bayu-dm
Summary:        Bayu's display manager and login screen
%{toolkit_req}
%{split_conflicts}
Requires(pre):  shadow-utils
# Unlocks the keyring with the login password (packaging/pam/bayu-dm).
Requires:       gnome-keyring-pam
# X11 sessions at the login screen (issue #102): window managers and desktops
# that only have an xsessions entry, such as IceWM, run on Xorg, which
# bayu-dm-xsession starts with xinit and an xauth cookie.
Requires:       xorg-x11-server-Xorg xorg-x11-drv-libinput xorg-x11-xinit xorg-x11-xauth

%description -n bayu-dm
bayu-dm, the display manager: the login screen, its PAM configuration and
the bayu-greeter user it runs as.

%package -n bayu-filemanager
Summary:        Bayu's file manager
%{toolkit_req}
%{framework_req}
%{split_conflicts}

%description -n bayu-filemanager
The Bayu file manager, its file operations and preview services, and the
mount daemon for disks, phones (MTP) and network shares.

%package -n bayu-terminal
Summary:        Bayu's terminal
%{toolkit_req}
%{split_conflicts}

%description -n bayu-terminal
The Bayu terminal, with its color schemes and keyboard layouts.

%package -n bayu-settings
Summary:        Bayu's settings
%{toolkit_req}
%{framework_req}
%{split_conflicts}
# Memory compression (Settings > Memory, issue #72): a zram swap, by default
# half the memory up to 8 GiB (components/settings/admin/zram-generator.conf).
Requires:       zram-generator

%description -n bayu-settings
Bayu's settings application and the helper that makes its system changes,
with the driver database of Settings > Drivers & Hardware.

%package -n bayu-system-monitor
Summary:        Bayu's system monitor
%{toolkit_req}
%{split_conflicts}

%description -n bayu-system-monitor
The Bayu system monitor: processes, resources and file systems.

%package -n bayu-text-editor
Summary:        Bayu's text editor
%{toolkit_req}
%{split_conflicts}

%description -n bayu-text-editor
The Bayu text editor.

%package -n bayu-calendar
Summary:        Bayu's calendar
%{toolkit_req}
%{split_conflicts}

%description -n bayu-calendar
The Bayu calendar and its reminders.

%package -n bayu-store
Summary:        Bayu's app store and welcome screen
%{toolkit_req}
%{framework_req}
%{split_conflicts}
# The store installs Flatpak apps system-wide (Flathub and IGOS's remotes).
Requires:       flatpak flatpak-libs
Requires(post): flatpak

%description -n bayu-store
The Bayu store, which installs Flatpak and Android apps, and the welcome
screen of a new user.

%package -n xdg-desktop-portal-bayu
Summary:        xdg-desktop-portal backend for Bayu
%{toolkit_req}
%{split_conflicts}
Requires:       xdg-desktop-portal

%description -n xdg-desktop-portal-bayu
The portal backend of the Bayu session: file chooser, screenshots and
screen sharing for sandboxed applications.

%package -n bayu-computer-use
Summary:        Lets an agent drive the Bayu desktop
%{split_conflicts}

%description -n bayu-computer-use
bayu-computer-use, the only client the compositor lets drive the desktop
(computerControlClients): screenshots, pointer and keyboard.

%package -n bayu-icons
Summary:        Bayu's icon theme
BuildArch:      noarch
%{split_conflicts}

%description -n bayu-icons
The Bayu icon theme.

%package -n bayu-gtk-theme
Summary:        Bayu's GTK 3 and GTK 4 themes
BuildArch:      noarch
%{split_conflicts}

%description -n bayu-gtk-theme
The Bayu and Bayu-dark themes for GTK 3 and GTK 4 applications.

%package -n bayu-wallpapers
Summary:        Bayu's wallpapers
BuildArch:      noarch
%{split_conflicts}

%description -n bayu-wallpapers
The wallpapers of Bayu, the dynamic ones among them.

%package -n nabau
Summary:        Installs the system from Bayu live media
# The live system has bayu-desktop (the image's PACKAGES); nabau itself only
# links bayu-toolkit, and post-install removes it with --noautoremove.
%{toolkit_req}
Requires:       anaconda-live anaconda-core polkit redhat-mono-fonts rsync kbd chrony
# checkisomd5: the medium is checked before a disk is changed.
Requires:       isomd5sum
Requires:       libblockdev-lvm libblockdev-dm libblockdev-mpath libblockdev-mdraid lvm2
Requires:       dosfstools e2fsprogs xfsprogs efibootmgr cryptsetup
Recommends:     ntfsprogs

%description -n nabau
Nabau, the installer of Bayu live media: a native frontend for Anaconda's
installation modules. It copies the live system to a disk, beside Windows
or alone, and removes itself from the installed system.

%prep
%autosetup -n bayu-%{version}
mkdir -p components/bayu-toolkit/third_party
tar -xzf %{SOURCE1} -C components/bayu-toolkit/third_party
# The vendored crates instead of Debian's, offline.
tar -xzf %{SOURCE2} -C components/bayu-computer-use
cat > components/bayu-computer-use/.cargo/config.toml <<'EOF'
[source.crates-io]
replace-with = "vendored"

[source.vendored]
directory = "vendor"

[net]
offline = true
EOF

%build
BUILD=$PWD/_build STAGE=$PWD/_stage ./build.sh
(cd components/bayu-computer-use && cargo build --release --locked)

%install
cp -a _stage/. %{buildroot}/
# The only path the compositor lets drive the desktop (computerControlClients).
install -Dm 755 components/bayu-computer-use/target/release/bayu-computer-use \
  %{buildroot}%{_bindir}/bayu-computer-use
install -m 644 packaging/pam/bayu-dm packaging/pam/bayu-dm-greeter packaging/pam/bayu-auth \
  %{buildroot}%{_sysconfdir}/pam.d/
# Bayu's file manager opens folders: in the config directories, which the
# lists read before /usr/share/applications/mimeapps.list (Nautilus).
install -Dm 644 packaging/mimeapps.list %{buildroot}%{_sysconfdir}/xdg/mimeapps.list
# What the devices of a computer need from the repositories, for Settings >
# Drivers & Hardware (packaging/kernel/driver-db.sh).
install -Dm 644 packaging/kernel/drivers.db %{buildroot}%{_datadir}/bayu/drivers.db
install -Dm 644 packaging/fontconfig/60-bayu-noto-mono.conf \
  %{buildroot}%{_datadir}/fontconfig/conf.avail/60-bayu-noto-mono.conf
mkdir -p %{buildroot}%{_sysconfdir}/fonts/conf.d
ln -s ../../..%{_datadir}/fontconfig/conf.avail/60-bayu-noto-mono.conf \
  %{buildroot}%{_sysconfdir}/fonts/conf.d/60-bayu-noto-mono.conf

%pre -n bayu-dm
getent passwd bayu-greeter >/dev/null || \
  useradd --system --user-group --home-dir /var/lib/bayu-greeter --create-home bayu-greeter
:

# The system-wide fixes and services stay with the metapackage.
%post
# Images up to 0.3.2 copied their profile overlay with its owner: / and /etc,
# and the overlay's files, belonged to the UID that built the image, which a
# later user could get. Back to root; then the boot-only directories
# systemd-tmpfiles skipped over the unsafe / (/tmp/.X11-unix for Xwayland).
if [ "$(stat -c %%u /)" != 0 ]; then
    chown root:root / && chmod go-w /
fi
find /etc /usr/share/icons/hicolor -xdev -uid +999 -exec chown root:root {} + -exec chmod go-w {} + 2>/dev/null || :
systemd-tmpfiles --create --boot /usr/lib/tmpfiles.d/x11.conf >/dev/null 2>&1 || :
# Printers on the network (issue #73), once, so that a later change by the
# administrator stays: cups-browsed makes the printers Avahi finds queues that
# every application lists, and Avahi needs mDNS through the firewall.
if [ ! -e /var/lib/bayu-desktop/printing ]; then
    systemctl enable cups.service cups-browsed.service avahi-daemon.service >/dev/null 2>&1 || :
    if firewall-cmd --state >/dev/null 2>&1; then
        firewall-cmd --permanent --add-service=mdns >/dev/null 2>&1 && firewall-cmd --reload >/dev/null 2>&1 || :
    else
        firewall-offline-cmd --add-service=mdns >/dev/null 2>&1 || :
    fi
    mkdir -p /var/lib/bayu-desktop && touch /var/lib/bayu-desktop/printing
fi
# The Bayu GTK themes, which bayu-services copies to ~/.themes, for every Flatpak application.
flatpak override --system --filesystem=~/.themes:ro >/dev/null 2>&1 || :
gtk-update-icon-cache -q -f /usr/share/icons/* 2>/dev/null || :
glib-compile-schemas /usr/share/glib-2.0/schemas 2>/dev/null || :

%post -n bayu-store
# The store installs Flathub apps system-wide.
flatpak remote-add --system --if-not-exists flathub %{_datadir}/bayu-store/flathub.flatpakrepo >/dev/null 2>&1 || :
# And IGOS Nusantara's own (github.com/igos-nusantara/flathub), the ArtCraft apps among them.
flatpak remote-add --system --if-not-exists igos %{_datadir}/bayu-store/igos.flatpakrepo >/dev/null 2>&1 || :

%post -n bayu-icons
gtk-update-icon-cache -q -f %{_datadir}/icons/Bayu 2>/dev/null || :

%files
%license LICENSE LICENSE.cutefish
%doc README.md FORK.md

%files -n bayu-toolkit
%license LICENSE LICENSE.cutefish
%{_libdir}/libbayu-toolkit.so.*
%{_libdir}/libbayu-toolkit-base.so.*
%{_datadir}/locale/*/LC_MESSAGES/bayu-toolkit.mo

%files -n bayu-toolkit-devel
%{_includedir}/bayu-toolkit/
%{_libdir}/cmake/BayuToolkit/
%{_libdir}/libbayu-toolkit.so
%{_libdir}/libbayu-toolkit-base.so

%files -n bayu-framework
%license LICENSE
%{_libdir}/libbayu-*-client.so.*
%{_libdir}/libbayu-files.so.*
%{_libdir}/libbayu-files-thumbnails.so.*
%{_datadir}/locale/*/LC_MESSAGES/bayu-framework.mo

%files -n bayu-framework-devel
%{_includedir}/bayu/
%{_libdir}/cmake/BayuClients/
%{_libdir}/cmake/BayuFiles/
%{_libdir}/libbayu-*-client.so
%{_libdir}/libbayu-files.so
%{_libdir}/libbayu-files-thumbnails.so

%files -n bayu-qt-plugins
%license LICENSE
# Loaded by name (QLibrary "bayu-qt-scrolling-quick"): unversioned on purpose.
%{_libdir}/libbayu-qt-scrolling.so
%{_libdir}/libbayu-qt-scrolling-quick.so
%{_libdir}/libbayu-qt-scrolling-widgets.so
%{_libdir}/qt6/plugins/imageformats/libqheif.so
%{_libdir}/qt6/plugins/imageformats/libqjxl.so
%{_libdir}/qt6/plugins/imageformats/libqsvg-rsvg.so
%{_libdir}/qt6/plugins/platformthemes/libbayuplatformtheme.so
%{_libdir}/qt6/plugins/styles/libbayustyle.so

%files -n bayu-core
%license LICENSE
%{_bindir}/bayu-appruntime
%{_bindir}/bayu-polkit-agent
%{_bindir}/bayu-services
%{_bindir}/bayu-session
%{_bindir}/bayu-wayland-session
%{_libexecdir}/bayu-locales
%{_libexecdir}/bayu-privacy
%{_libexecdir}/bayu-screenrecorder
%{_prefix}/lib/modules-load.d/bayu-ddc.conf
%{_unitdir}/bayu-locales.service
%{_unitdir}/bayu-privacy.service
%{_userunitdir}/xdg-document-portal.service.d/bayu-session.conf
%{_udevrulesdir}/60-bayu-ddc.rules
%{_udevrulesdir}/60-bayu-privacy.rules
%{_datadir}/bayu-services/
%{_datadir}/dbus-1/system.d/org.bayu.Locales.conf
%{_datadir}/dbus-1/system.d/org.bayu.Privacy.conf
%{_datadir}/dbus-1/system-services/org.bayu.Locales.service
%{_datadir}/dbus-1/system-services/org.bayu.Privacy.service
%{_datadir}/locale/*/LC_MESSAGES/bayu-core.mo
%{_datadir}/polkit-1/actions/org.bayu.locales.policy
%{_datadir}/polkit-1/actions/org.bayu.privacy.policy
%{_datadir}/wayland-sessions/bayu-wayland.desktop
%{_datadir}/fontconfig/conf.avail/60-bayu-noto-mono.conf
%config(noreplace) %{_sysconfdir}/fonts/conf.d/60-bayu-noto-mono.conf

%files -n bayu-compositor
# Its own licenses (Chromium's, sommelier's, the protocols'), from CMake.
%license %{_datadir}/licenses/bayu-compositor/*
%dir %{_datadir}/licenses/bayu-compositor
%config(noreplace) %{_sysconfdir}/pam.d/bayu-auth
%{_bindir}/bayu-compositor
%{_bindir}/bayu-displayctl
%{_bindir}/bayu-screenshot
%{_libexecdir}/bayu-auth-helper
%{_datadir}/applications/bayu-screenshot.desktop
%{_datadir}/bayu-compositor/
%{_datadir}/locale/*/LC_MESSAGES/bayu-compositor.mo

%files -n bayu-dm
%license LICENSE
%config(noreplace) %{_sysconfdir}/pam.d/bayu-dm
%config(noreplace) %{_sysconfdir}/pam.d/bayu-dm-greeter
%{_bindir}/bayu-dm
%{_libexecdir}/bayu-dm-helper
%{_libexecdir}/bayu-dm-session
%{_libexecdir}/bayu-dm-xsession
%{_unitdir}/bayu-dm.service
%{_userunitdir}/*.service.d/bayu-dm.conf
%{_userunitdir}/*.socket.d/bayu-dm.conf
%{_datadir}/dbus-1/system.d/org.bayu.DisplayManager.conf
%{_datadir}/locale/*/LC_MESSAGES/bayu-dm.mo

%files -n bayu-filemanager
%license LICENSE
%{_bindir}/bayu-filemanager
%{_libexecdir}/bayu-admin-mount
%{_libexecdir}/bayu-filemanager-daemon
%{_libexecdir}/bayu-mountd
%{_datadir}/applications/bayu-filemanager.desktop
%{_datadir}/dbus-1/services/org.bayu.FileManager1.service
%{_datadir}/dbus-1/services/org.bayu.FileOperations.service
%{_datadir}/dbus-1/services/org.bayu.FilePreview.service
%{_datadir}/dbus-1/services/org.bayu.Mounts1.service
%{_datadir}/locale/*/LC_MESSAGES/bayu-filemanager.mo
%{_datadir}/polkit-1/actions/org.bayu.filemanager.admin.policy
%{_datadir}/polkit-1/rules.d/60-bayu-filemanager.rules

%files -n bayu-terminal
%license LICENSE
%{_bindir}/bayu-terminal
%{_datadir}/applications/bayu-terminal.desktop
%{_datadir}/bayu-terminal/
%{_datadir}/locale/*/LC_MESSAGES/bayu-terminal.mo

%files -n bayu-settings
%license LICENSE
%{_bindir}/bayu-settings
%{_libexecdir}/bayu-settings-admin
%{_prefix}/lib/systemd/zram-generator.conf.d/bayu.conf
%{_datadir}/applications/bayu-settings.desktop
%{_datadir}/bayu-settings/
%dir %{_datadir}/bayu
%{_datadir}/bayu/drivers.db
%{_datadir}/locale/*/LC_MESSAGES/bayu-settings.mo
%{_datadir}/polkit-1/actions/org.bayu.settings.admin.policy
%{_datadir}/polkit-1/rules.d/60-bayu-datetime.rules
%{_datadir}/polkit-1/rules.d/60-bayu-updates.rules

%files -n bayu-system-monitor
%license LICENSE
%{_bindir}/bayu-system-monitor
%{_datadir}/applications/bayu-system-monitor.desktop
%{_datadir}/locale/*/LC_MESSAGES/bayu-system-monitor.mo

%files -n bayu-text-editor
%license LICENSE
%{_bindir}/bayu-text-editor
%{_datadir}/applications/bayu-text-editor.desktop
%{_datadir}/locale/*/LC_MESSAGES/bayu-text-editor.mo

%files -n bayu-calendar
%license LICENSE
%config(noreplace) %{_sysconfdir}/xdg/autostart/bayu-calendar-reminders.desktop
%{_bindir}/bayu-calendar
%{_bindir}/bayu-calendar-reminders
%{_datadir}/applications/bayu-calendar.desktop
%{_datadir}/locale/*/LC_MESSAGES/bayu-calendar.mo

%files -n bayu-store
%license LICENSE
%config(noreplace) %{_sysconfdir}/xdg/autostart/bayu-welcome.desktop
%{_bindir}/bayu-store
%{_bindir}/bayu-welcome
%{_libexecdir}/bayu-store/
%{_userunitdir}/lapis-session.service.d/bayu-store.conf
%{_datadir}/applications/bayu-android-install.desktop
%{_datadir}/applications/bayu-store.desktop
%{_datadir}/applications/bayu-welcome.desktop
%{_datadir}/bayu-store/
%{_datadir}/locale/*/LC_MESSAGES/bayu-store.mo
%{_datadir}/polkit-1/actions/org.bayu.store.policy

%files -n xdg-desktop-portal-bayu
%license LICENSE
%{_libexecdir}/xdg-desktop-portal-bayu
%{_userunitdir}/xdg-desktop-portal-bayu.service
%{_datadir}/dbus-1/services/org.freedesktop.impl.portal.desktop.bayu.service
%{_datadir}/xdg-desktop-portal/bayu-portals.conf
%{_datadir}/xdg-desktop-portal/portals/bayu.portal

%files -n bayu-computer-use
%license LICENSE
%{_bindir}/bayu-computer-use

%files -n bayu-icons
%license LICENSE
%{_datadir}/icons/Bayu/

%files -n bayu-gtk-theme
%license LICENSE
%{_datadir}/themes/Bayu/
%{_datadir}/themes/Bayu-dark/

%files -n bayu-wallpapers
%license LICENSE
%{_datadir}/backgrounds/bayuos/

%files -n nabau
%license LICENSE
%config(noreplace) %{_sysconfdir}/xdg/autostart/nabau.desktop
%{_bindir}/nabau
%{_libexecdir}/nabau/
%dir %{_datadir}/cockpit
%dir %{_datadir}/cockpit/anaconda-webui
%{_datadir}/applications/nabau.desktop
%{_datadir}/locale/*/LC_MESSAGES/nabau.mo
%{_datadir}/polkit-1/actions/org.bayu.nabau.policy
%{_datadir}/polkit-1/rules.d/50-nabau.rules
