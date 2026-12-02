Name:           lapis-utils
Version:        1.0
Release:        18%{?dist}
Summary:        Slot, charge, flashlight, MAC, auto-brightness, and clock tools
License:        GPL-2.0-only
URL:            https://github.com/Lenovo-Yoga-Tab-Plus/lapis-pkgs
ExclusiveArch:  aarch64

# qbootctl -s moves the active flag without the partition type GUIDs and
# leaves this tablet stuck in fastboot. This package removes it on upgrade.
Conflicts:      qbootctl
Obsoletes:      qbootctl <= 999

Requires:       python3
Requires:       python3-gobject
Requires:       iproute
Requires:       bluez
Requires:       util-linux
Requires:       systemd
Requires:       glib2
Requires:       NetworkManager

%global debug_package %{nil}

%description
Slot, charge, flashlight, factory MAC, Android auto-brightness, and clock
tools for the Lenovo Yoga Tab Plus (TB520FU). lapis-slot reads the slot
and marks the booted slot successful. It does not change the active slot.

%prep

%build
gcc -shared -fPIC -O2 -Wall -Wextra -o liblapis-gsd-brightness.so \
    %{lapis_sourcedir}/lapis-gsd-brightness.c -ldl

%install
install -Dm755 %{lapis_sourcedir}/lapis-hardware-mac %{buildroot}/usr/bin/lapis-hardware-mac
install -Dm755 %{lapis_sourcedir}/lapis-slot %{buildroot}/usr/bin/lapis-slot
install -Dm755 %{lapis_sourcedir}/lapis-charge %{buildroot}/usr/bin/lapis-charge
install -Dm755 %{lapis_sourcedir}/lapis-flashlight %{buildroot}/usr/bin/lapis-flashlight
install -Dm755 %{lapis_sourcedir}/lapis-autobright %{buildroot}/usr/bin/lapis-autobright
install -Dm755 %{lapis_sourcedir}/lapis-clock %{buildroot}/usr/bin/lapis-clock
install -Dm644 %{lapis_sourcedir}/lapis-flash.conf \
    %{buildroot}/usr/lib/modules-load.d/lapis-flash.conf
install -Dm644 %{lapis_sourcedir}/mnt-persist.mount \
    %{buildroot}/usr/lib/systemd/system/mnt-persist.mount
install -Dm644 %{lapis_sourcedir}/rmtfs-no-modem.conf \
    %{buildroot}/usr/lib/systemd/system/rmtfs.service.d/no-modem.conf
install -Dm644 %{lapis_sourcedir}/lapis-hardware-mac.service \
    %{buildroot}/usr/lib/systemd/system/lapis-hardware-mac.service
install -Dm644 %{lapis_sourcedir}/lapis-charge.service \
    %{buildroot}/usr/lib/systemd/system/lapis-charge.service
install -Dm644 %{lapis_sourcedir}/lapis-autobright.service \
    %{buildroot}/usr/lib/systemd/system/lapis-autobright.service
install -Dm644 %{lapis_sourcedir}/lapis-clock-restore.service \
    %{buildroot}/usr/lib/systemd/system/lapis-clock-restore.service
install -Dm644 %{lapis_sourcedir}/lapis-clock-save.service \
    %{buildroot}/usr/lib/systemd/system/lapis-clock-save.service
install -Dm644 %{lapis_sourcedir}/mark-boot-successful.service \
    %{buildroot}/usr/lib/systemd/system/mark-boot-successful.service
install -Dm755 liblapis-gsd-brightness.so \
    %{buildroot}/usr/lib/lapis/liblapis-gsd-brightness.so
install -Dm644 %{lapis_sourcedir}/lapis-gsd-brightness.conf \
    %{buildroot}/usr/lib/systemd/user/org.gnome.SettingsDaemon.Power.service.d/lapis-brightness.conf
install -Dm644 %{lapis_sourcedir}/org.lapis.flashlight.policy \
    %{buildroot}/usr/share/polkit-1/actions/org.lapis.flashlight.policy
install -Dm644 %{lapis_sourcedir}/torch-extension.js \
    %{buildroot}/usr/share/gnome-shell/extensions/torch@lapis/extension.js
install -Dm644 %{lapis_sourcedir}/torch-metadata.json \
    %{buildroot}/usr/share/gnome-shell/extensions/torch@lapis/metadata.json

mkdir -p \
    %{buildroot}/usr/lib/systemd/system/local-fs.target.wants \
    %{buildroot}/usr/lib/systemd/system/multi-user.target.wants \
    %{buildroot}/usr/lib/systemd/system/sysinit.target.wants \
    %{buildroot}/usr/lib/systemd/system/time-sync.target.wants
ln -s ../mnt-persist.mount \
    %{buildroot}/usr/lib/systemd/system/local-fs.target.wants/mnt-persist.mount
ln -s ../lapis-hardware-mac.service \
    %{buildroot}/usr/lib/systemd/system/multi-user.target.wants/lapis-hardware-mac.service
ln -s ../lapis-charge.service \
    %{buildroot}/usr/lib/systemd/system/multi-user.target.wants/lapis-charge.service
ln -s ../lapis-autobright.service \
    %{buildroot}/usr/lib/systemd/system/multi-user.target.wants/lapis-autobright.service
ln -s ../mark-boot-successful.service \
    %{buildroot}/usr/lib/systemd/system/multi-user.target.wants/mark-boot-successful.service
ln -s ../lapis-clock-restore.service \
    %{buildroot}/usr/lib/systemd/system/sysinit.target.wants/lapis-clock-restore.service
ln -s ../lapis-clock-save.service \
    %{buildroot}/usr/lib/systemd/system/time-sync.target.wants/lapis-clock-save.service

%post
systemctl daemon-reload >/dev/null 2>&1 || :
if [ "$1" -ge 2 ]; then
    systemctl disable --now lapis-privacy-led.service >/dev/null 2>&1 || :
    systemctl disable --now lapis-tablet-mode.service >/dev/null 2>&1 || :
    systemctl disable --now lapis-wakeup.service >/dev/null 2>&1 || :
    rm -f /usr/bin/lapis-tablet-mode \
        /usr/lib/systemd/system/lapis-tablet-mode.service \
        /usr/lib/systemd/system/multi-user.target.wants/lapis-tablet-mode.service \
        /usr/lib/systemd/system-sleep/lapis-wakeup \
        /usr/lib/systemd/system/lapis-wakeup.service \
        /usr/lib/systemd/system/multi-user.target.wants/lapis-wakeup.service \
        /usr/lib/systemd/user/lapis-autobright.service \
        /usr/lib/systemd/user/graphical-session.target.wants/lapis-autobright.service
fi
systemctl enable --now lapis-autobright.service >/dev/null 2>&1 || :
systemctl enable mark-boot-successful.service >/dev/null 2>&1 || :

%files
/usr/bin/lapis-hardware-mac
/usr/bin/lapis-slot
/usr/bin/lapis-charge
/usr/bin/lapis-flashlight
/usr/bin/lapis-autobright
/usr/bin/lapis-clock
/usr/lib/modules-load.d/lapis-flash.conf
/usr/lib/systemd/system/mnt-persist.mount
/usr/lib/systemd/system/rmtfs.service.d/no-modem.conf
/usr/lib/systemd/system/lapis-hardware-mac.service
/usr/lib/systemd/system/lapis-charge.service
/usr/lib/systemd/system/lapis-autobright.service
/usr/lib/systemd/system/lapis-clock-restore.service
/usr/lib/systemd/system/lapis-clock-save.service
/usr/lib/systemd/system/mark-boot-successful.service
/usr/lib/lapis/liblapis-gsd-brightness.so
/usr/lib/systemd/user/org.gnome.SettingsDaemon.Power.service.d/lapis-brightness.conf
/usr/share/polkit-1/actions/org.lapis.flashlight.policy
/usr/share/gnome-shell/extensions/torch@lapis
/usr/lib/systemd/system/local-fs.target.wants/mnt-persist.mount
/usr/lib/systemd/system/multi-user.target.wants/lapis-hardware-mac.service
/usr/lib/systemd/system/multi-user.target.wants/lapis-charge.service
/usr/lib/systemd/system/multi-user.target.wants/lapis-autobright.service
/usr/lib/systemd/system/multi-user.target.wants/mark-boot-successful.service
/usr/lib/systemd/system/sysinit.target.wants/lapis-clock-restore.service
/usr/lib/systemd/system/time-sync.target.wants/lapis-clock-save.service
