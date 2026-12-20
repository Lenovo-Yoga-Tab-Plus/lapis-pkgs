Name:           lapis-utils
Version:        1.0
Release:        100%{?dist}
Summary:        Slot, charge, camera, flashlight, pen, Dolby, OSK, MAC, auto-brightness, QDCM, and clock tools
License:        GPL-2.0-only
URL:            https://github.com/Lenovo-Yoga-Tab-Plus/lapis-pkgs
ExclusiveArch:  aarch64

# qbootctl -s moves the active flag without the partition type GUIDs and
# leaves this tablet stuck in fastboot. This package removes it on upgrade.
Conflicts:      qbootctl
Obsoletes:      qbootctl <= 999

Requires:       python3
Requires:       python3-gobject
Requires:       gtk4
Requires:       libadwaita
Requires:       iproute
Requires:       bluez
Requires:       e2fsprogs
Requires:       util-linux
Requires:       systemd
Requires:       glib2
Requires:       NetworkManager
Requires:       lapis-sensor-proxy >= 3.9-4
Requires:       gstreamer1-plugins-base
Requires:       gstreamer1-plugins-good
Requires:       gstreamer1-plugins-bad-free
Requires:       gstreamer1-plugin-gtk4
Requires:       wireplumber
Requires:       alsa-ucm-conf-sm8650 >= 1.0-6
Requires:       ladspa-swh-plugins
Requires:       pipewire
Requires:       pipewire-utils
# pactl comes from pulseaudio-utils, and the library is pulseaudio-libs.
Requires:       pulseaudio-libs
Requires:       pulseaudio-utils

%global debug_package %{nil}
# Bundled Android AArch64 Dolby DAP library is loaded by lapis_swdap.so's
# private ELF loader, not by glibc ld.so.
%global __requires_exclude_from ^/usr/lib/lapis-dolby/.*$
%global __provides_exclude_from ^/usr/lib/lapis-dolby/.*$

%description
Slot, charge, flashlight, pen settings, Dolby filter and settings, factory MAC,
Android auto-brightness, QDCM gamma, and clock tools for the Lenovo Yoga Tab
Plus (TB520FU). lapis-slot reads the slot and marks the booted slot successful.
It does not change the active slot.

%prep

%build
gcc -shared -fPIC -O2 -Wall -Wextra -o lapis_swdap.so \
    %{lapis_sourcedir}/lapis-swdap-ladspa.c -lm -lpthread

%install
install -Dm755 %{lapis_sourcedir}/lapis-touch-wake %{buildroot}/usr/bin/lapis-touch-wake
install -Dm644 %{lapis_sourcedir}/lapis-touch-wake.service %{buildroot}/usr/lib/systemd/user/lapis-touch-wake.service
install -dm755 %{buildroot}/usr/lib/systemd/user/graphical-session.target.wants
ln -s ../lapis-touch-wake.service %{buildroot}/usr/lib/systemd/user/graphical-session.target.wants/lapis-touch-wake.service
install -Dm755 %{lapis_sourcedir}/lapis-control %{buildroot}/usr/bin/lapis-control
install -Dm644 %{lapis_sourcedir}/page.lapis.Control.svg %{buildroot}/usr/share/icons/hicolor/scalable/apps/page.lapis.Control.svg
install -Dm644 %{lapis_sourcedir}/page.lapis.Control.desktop %{buildroot}/usr/share/applications/page.lapis.Control.desktop
install -Dm755 %{lapis_sourcedir}/lapis-hardware-mac %{buildroot}/usr/bin/lapis-hardware-mac
install -Dm755 %{lapis_sourcedir}/lapis-slot %{buildroot}/usr/bin/lapis-slot
install -Dm755 %{lapis_sourcedir}/lapis-charge %{buildroot}/usr/bin/lapis-charge
install -Dm755 %{lapis_sourcedir}/lapis-camera %{buildroot}/usr/bin/lapis-camera
install -Dm755 %{lapis_sourcedir}/lapis-flashlight %{buildroot}/usr/bin/lapis-flashlight
install -Dm755 %{lapis_sourcedir}/lapis-autobright %{buildroot}/usr/bin/lapis-autobright
install -Dm755 %{lapis_sourcedir}/lapis-kwin-autobright %{buildroot}/usr/bin/lapis-kwin-autobright
install -Dm644 %{lapis_sourcedir}/lapis-kwin-autobright.desktop \
    %{buildroot}/etc/xdg/autostart/lapis-kwin-autobright.desktop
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
    %{buildroot}/usr/lib/systemd/user/lapis-autobright.service
install -Dm644 %{lapis_sourcedir}/lapis-clock-restore.service \
    %{buildroot}/usr/lib/systemd/system/lapis-clock-restore.service
install -Dm644 %{lapis_sourcedir}/lapis-clock-save.service \
    %{buildroot}/usr/lib/systemd/system/lapis-clock-save.service
install -Dm644 %{lapis_sourcedir}/lapis-clock-save.timer \
    %{buildroot}/usr/lib/systemd/system/lapis-clock-save.timer
install -Dm644 %{lapis_sourcedir}/mark-boot-successful.service \
    %{buildroot}/usr/lib/systemd/system/mark-boot-successful.service
install -Dm644 %{lapis_sourcedir}/org.lapis.flashlight.policy \
    %{buildroot}/usr/share/polkit-1/actions/org.lapis.flashlight.policy
install -Dm644 %{lapis_sourcedir}/org.lapis.charge.policy \
    %{buildroot}/usr/share/polkit-1/actions/org.lapis.charge.policy
install -Dm755 %{lapis_sourcedir}/lapis-pen-button \
    %{buildroot}/usr/bin/lapis-pen-button
install -Dm644 %{lapis_sourcedir}/lapis-pen-button.service \
    %{buildroot}/usr/lib/systemd/system/lapis-pen-button.service
install -Dm644 %{lapis_sourcedir}/99-lapis-pen-touch.rules \
    %{buildroot}/usr/lib/udev/rules.d/99-lapis-pen-touch.rules
install -Dm644 %{lapis_sourcedir}/70-lapis-haptics.rules \
    %{buildroot}/usr/lib/udev/rules.d/70-lapis-haptics.rules
install -Dm644 %{lapis_sourcedir}/torch-extension.js \
    %{buildroot}/usr/share/gnome-shell/extensions/torch@lapis/extension.js
install -Dm644 %{lapis_sourcedir}/torch-metadata.json \
    %{buildroot}/usr/share/gnome-shell/extensions/torch@lapis/metadata.json
install -Dm644 %{lapis_sourcedir}/pen-extension.js \
    %{buildroot}/usr/share/gnome-shell/extensions/pen@lapis/extension.js
install -Dm644 %{lapis_sourcedir}/pen-metadata.json \
    %{buildroot}/usr/share/gnome-shell/extensions/pen@lapis/metadata.json
install -Dm755 %{lapis_sourcedir}/lapis-pen-settings \
    %{buildroot}/usr/bin/lapis-pen-settings
install -Dm644 %{lapis_sourcedir}/page.lapis.Pen.desktop \
    %{buildroot}/usr/share/applications/page.lapis.Pen.desktop
install -Dm755 %{lapis_sourcedir}/lapis-dolby \
    %{buildroot}/usr/bin/lapis-dolby
install -Dm755 lapis_swdap.so \
    %{buildroot}/usr/lib64/ladspa/lapis_swdap.so
install -Dm644 %{lapis_sourcedir}/libswdap.so \
    %{buildroot}/usr/lib/lapis-dolby/libswdap.so
install -Dm644 %{lapis_sourcedir}/dax-default.xml \
    %{buildroot}/usr/lib/lapis-dolby/dax-default.xml
install -Dm644 %{lapis_sourcedir}/lapis-dolby-filter.service \
    %{buildroot}/usr/lib/systemd/user/lapis-dolby-filter.service
install -Dm644 %{lapis_sourcedir}/lapis-dolby.service \
    %{buildroot}/usr/lib/systemd/user/lapis-dolby.service
install -Dm644 %{lapis_sourcedir}/dolby-extension.js \
    %{buildroot}/usr/share/gnome-shell/extensions/dolby@lapis/extension.js
install -Dm644 %{lapis_sourcedir}/dolby-metadata.json \
    %{buildroot}/usr/share/gnome-shell/extensions/dolby@lapis/metadata.json
install -Dm644 %{lapis_sourcedir}/lapis-osk/metadata.json \
    %{buildroot}/usr/share/gnome-shell/extensions/osk@lapis/metadata.json
install -Dm644 %{lapis_sourcedir}/lapis-osk/extension.js \
    %{buildroot}/usr/share/gnome-shell/extensions/osk@lapis/extension.js
install -Dm644 %{lapis_sourcedir}/lapis-osk/prefs.js \
    %{buildroot}/usr/share/gnome-shell/extensions/osk@lapis/prefs.js
install -Dm644 %{lapis_sourcedir}/lapis-osk/stylesheet.css \
    %{buildroot}/usr/share/gnome-shell/extensions/osk@lapis/stylesheet.css
install -Dm644 %{lapis_sourcedir}/lapis-osk/lib/layout.js \
    %{buildroot}/usr/share/gnome-shell/extensions/osk@lapis/lib/layout.js
install -Dm644 %{lapis_sourcedir}/lapis-osk/lib/sizing.js \
    %{buildroot}/usr/share/gnome-shell/extensions/osk@lapis/lib/sizing.js
install -Dm644 %{lapis_sourcedir}/lapis-osk/lib/toolbar.js \
    %{buildroot}/usr/share/gnome-shell/extensions/osk@lapis/lib/toolbar.js
install -Dm644 %{lapis_sourcedir}/lapis-osk/lib/fieldFocus.js \
    %{buildroot}/usr/share/gnome-shell/extensions/osk@lapis/lib/fieldFocus.js
install -Dm644 %{lapis_sourcedir}/lapis-osk/lib/feedback.js \
    %{buildroot}/usr/share/gnome-shell/extensions/osk@lapis/lib/feedback.js
install -Dm644 %{lapis_sourcedir}/lapis-osk/lib/haptic.py \
    %{buildroot}/usr/share/gnome-shell/extensions/osk@lapis/lib/haptic.py
install -Dm644 %{lapis_sourcedir}/lapis-osk/click.wav \
    %{buildroot}/usr/share/gnome-shell/extensions/osk@lapis/click.wav
install -Dm644 %{lapis_sourcedir}/lapis-osk/schemas/org.gnome.shell.extensions.lapis-osk.gschema.xml \
    %{buildroot}/usr/share/gnome-shell/extensions/osk@lapis/schemas/org.gnome.shell.extensions.lapis-osk.gschema.xml
glib-compile-schemas \
    %{buildroot}/usr/share/gnome-shell/extensions/osk@lapis/schemas
install -Dm644 %{lapis_sourcedir}/lapis-touch/metadata.json \
    %{buildroot}/usr/share/gnome-shell/extensions/touch@lapis/metadata.json
install -Dm644 %{lapis_sourcedir}/lapis-touch/extension.js \
    %{buildroot}/usr/share/gnome-shell/extensions/touch@lapis/extension.js
install -Dm644 %{lapis_sourcedir}/lapis-touch/gestures.js \
    %{buildroot}/usr/share/gnome-shell/extensions/touch@lapis/gestures.js
install -Dm644 %{lapis_sourcedir}/lapis-touch/dock.js \
    %{buildroot}/usr/share/gnome-shell/extensions/touch@lapis/dock.js
install -Dm644 %{lapis_sourcedir}/lapis-touch/tablet.js \
    %{buildroot}/usr/share/gnome-shell/extensions/touch@lapis/tablet.js
install -Dm644 %{lapis_sourcedir}/lapis-touch/panel.js \
    %{buildroot}/usr/share/gnome-shell/extensions/touch@lapis/panel.js
install -Dm644 %{lapis_sourcedir}/lapis-touch/quick.js \
    %{buildroot}/usr/share/gnome-shell/extensions/touch@lapis/quick.js
install -Dm644 %{lapis_sourcedir}/lapis-touch/textActions.js \
    %{buildroot}/usr/share/gnome-shell/extensions/touch@lapis/textActions.js
install -Dm644 %{lapis_sourcedir}/lapis-touch/prefs.js \
    %{buildroot}/usr/share/gnome-shell/extensions/touch@lapis/prefs.js
install -Dm644 %{lapis_sourcedir}/lapis-touch/grip.svg \
    %{buildroot}/usr/share/gnome-shell/extensions/touch@lapis/grip.svg
install -Dm644 %{lapis_sourcedir}/lapis-touch/stylesheet.css \
    %{buildroot}/usr/share/gnome-shell/extensions/touch@lapis/stylesheet.css
install -Dm644 %{lapis_sourcedir}/lapis-touch/schemas/org.gnome.shell.extensions.lapis-touch.gschema.xml \
    %{buildroot}/usr/share/gnome-shell/extensions/touch@lapis/schemas/org.gnome.shell.extensions.lapis-touch.gschema.xml
glib-compile-schemas \
    %{buildroot}/usr/share/gnome-shell/extensions/touch@lapis/schemas
install -Dm644 %{lapis_sourcedir}/zz-lapis-extensions.gschema.override \
    %{buildroot}/usr/share/glib-2.0/schemas/zz-lapis-extensions.gschema.override
install -Dm644 %{lapis_sourcedir}/power-extension.js \
    %{buildroot}/usr/share/gnome-shell/extensions/power@lapis/extension.js
install -Dm644 %{lapis_sourcedir}/power-metadata.json \
    %{buildroot}/usr/share/gnome-shell/extensions/power@lapis/metadata.json
install -Dm755 %{lapis_sourcedir}/lapis-pen-sync-bt \
    %{buildroot}/usr/bin/lapis-pen-sync-bt
install -Dm755 %{lapis_sourcedir}/lapis-folio \
    %{buildroot}/usr/bin/lapis-folio
install -Dm644 %{lapis_sourcedir}/lapis-folio.service \
    %{buildroot}/usr/lib/systemd/user/lapis-folio.service
install -Dm755 %{lapis_sourcedir}/lapis-osk-sync %{buildroot}/usr/bin/lapis-osk-sync
install -Dm644 %{lapis_sourcedir}/lapis-osk-sync.service \
    %{buildroot}/usr/lib/systemd/user/lapis-osk-sync.service
install -Dm755 %{lapis_sourcedir}/lapis-charge-thermal %{buildroot}/usr/bin/lapis-charge-thermal
install -Dm644 %{lapis_sourcedir}/lapis-charge-thermal.service \
    %{buildroot}/usr/lib/systemd/system/lapis-charge-thermal.service
install -Dm755 %{lapis_sourcedir}/lapis-extensions \
    %{buildroot}/usr/bin/lapis-extensions
install -Dm644 %{lapis_sourcedir}/lapis-extensions.service \
    %{buildroot}/usr/lib/systemd/user/lapis-extensions.service
install -Dm755 %{lapis_sourcedir}/lapis-dolby-settings \
    %{buildroot}/usr/bin/lapis-dolby-settings
install -Dm644 %{lapis_sourcedir}/page.lapis.Dolby.desktop \
    %{buildroot}/usr/share/applications/page.lapis.Dolby.desktop
install -Dm755 %{lapis_sourcedir}/lapis-qdcm \
    %{buildroot}/usr/bin/lapis-qdcm
install -Dm644 %{lapis_sourcedir}/lapis-qdcm.service \
    %{buildroot}/usr/lib/systemd/user/lapis-qdcm.service
install -Dm644 %{lapis_sourcedir}/qdcm_calib_data_nt36532_tianma_3k_video_mode_dsi_panel.json \
    %{buildroot}/usr/share/qdcm/qdcm_calib_data_nt36532_tianma_3k_video_mode_dsi_panel.json
install -Dm644 %{lapis_sourcedir}/qdcm_calib_data_nt36532_boe_3k_video_mode_dsi_panel.json \
    %{buildroot}/usr/share/qdcm/qdcm_calib_data_nt36532_boe_3k_video_mode_dsi_panel.json

mkdir -p \
    %{buildroot}/usr/lib/systemd/system/local-fs.target.wants \
    %{buildroot}/usr/lib/systemd/system/multi-user.target.wants \
    %{buildroot}/usr/lib/systemd/system/sysinit.target.wants \
    %{buildroot}/usr/lib/systemd/system/timers.target.wants \
    %{buildroot}/usr/lib/systemd/user/graphical-session.target.wants
ln -s ../mnt-persist.mount \
    %{buildroot}/usr/lib/systemd/system/local-fs.target.wants/mnt-persist.mount
ln -s ../lapis-hardware-mac.service \
    %{buildroot}/usr/lib/systemd/system/multi-user.target.wants/lapis-hardware-mac.service
ln -s ../lapis-charge.service \
    %{buildroot}/usr/lib/systemd/system/multi-user.target.wants/lapis-charge.service
ln -s ../mark-boot-successful.service \
    %{buildroot}/usr/lib/systemd/system/multi-user.target.wants/mark-boot-successful.service
ln -s ../lapis-clock-restore.service \
    %{buildroot}/usr/lib/systemd/system/sysinit.target.wants/lapis-clock-restore.service
ln -s ../lapis-clock-save.timer \
    %{buildroot}/usr/lib/systemd/system/timers.target.wants/lapis-clock-save.timer
ln -s ../lapis-pen-button.service \
    %{buildroot}/usr/lib/systemd/system/multi-user.target.wants/lapis-pen-button.service
ln -s ../lapis-dolby.service \
    %{buildroot}/usr/lib/systemd/user/graphical-session.target.wants/lapis-dolby.service
ln -s ../lapis-qdcm.service \
    %{buildroot}/usr/lib/systemd/user/graphical-session.target.wants/lapis-qdcm.service
ln -s ../lapis-folio.service \
    %{buildroot}/usr/lib/systemd/user/graphical-session.target.wants/lapis-folio.service
ln -s ../lapis-osk-sync.service \
    %{buildroot}/usr/lib/systemd/user/graphical-session.target.wants/lapis-osk-sync.service
ln -s ../lapis-charge-thermal.service \
    %{buildroot}/usr/lib/systemd/system/multi-user.target.wants/lapis-charge-thermal.service
ln -s ../lapis-extensions.service \
    %{buildroot}/usr/lib/systemd/user/graphical-session.target.wants/lapis-extensions.service
install -Dm755 %{lapis_sourcedir}/lapis-pen-session \
    %{buildroot}/usr/bin/lapis-pen-session
install -Dm644 %{lapis_sourcedir}/lapis-pen-session.service \
    %{buildroot}/usr/lib/systemd/user/lapis-pen-session.service
ln -s ../lapis-pen-session.service \
    %{buildroot}/usr/lib/systemd/user/graphical-session.target.wants/lapis-pen-session.service
install -Dm644 %{lapis_sourcedir}/plasma-controls-metadata.json \
    %{buildroot}/usr/share/plasma/plasmoids/org.lapis.controls/metadata.json
install -Dm644 %{lapis_sourcedir}/plasma-controls-main.qml \
    %{buildroot}/usr/share/plasma/plasmoids/org.lapis.controls/contents/ui/main.qml

%post
systemctl daemon-reload >/dev/null 2>&1 || :
if [ "$1" -ge 2 ]; then
    systemctl try-restart lapis-pen-button.service >/dev/null 2>&1 || :
    systemctl disable --now lapis-privacy-led.service >/dev/null 2>&1 || :
    systemctl disable --now lapis-tablet-mode.service >/dev/null 2>&1 || :
    systemctl disable --now lapis-wakeup.service >/dev/null 2>&1 || :
    systemctl disable --now lapis-waydroid-gpu.service >/dev/null 2>&1 || :
    rm -f /usr/bin/lapis-tablet-mode \
        /usr/lib/systemd/system/lapis-tablet-mode.service \
        /usr/lib/systemd/system/multi-user.target.wants/lapis-tablet-mode.service \
        /usr/lib/systemd/system-sleep/lapis-wakeup \
        /usr/lib/systemd/system/lapis-wakeup.service \
        /usr/lib/systemd/system/multi-user.target.wants/lapis-wakeup.service \
        /etc/systemd/system/multi-user.target.wants/lapis-waydroid-gpu.service
    systemctl stop lapis-autobright.service >/dev/null 2>&1 || :
    rm -f /etc/systemd/system/multi-user.target.wants/lapis-autobright.service
fi
systemctl enable mark-boot-successful.service >/dev/null 2>&1 || :
systemctl enable --now lapis-pen-button.service >/dev/null 2>&1 || :
systemctl enable --now lapis-charge-thermal.service >/dev/null 2>&1 || :
glib-compile-schemas /usr/share/glib-2.0/schemas >/dev/null 2>&1 || :
udevadm control --reload >/dev/null 2>&1 || :
for ev in /sys/class/input/event*; do
    if [ "$(cat "$ev/device/name" 2>/dev/null)" = "qcom-hv-haptics" ]; then
        udevadm trigger --action=change --settle "$ev" >/dev/null 2>&1 || :
    fi
done

%postun
glib-compile-schemas /usr/share/glib-2.0/schemas >/dev/null 2>&1 || :

%posttrans
glib-compile-schemas /usr/share/glib-2.0/schemas >/dev/null 2>&1 || :

%files
/usr/bin/lapis-touch-wake
/usr/lib/systemd/user/lapis-touch-wake.service
/usr/lib/systemd/user/graphical-session.target.wants/lapis-touch-wake.service
/usr/bin/lapis-control
/usr/share/icons/hicolor/scalable/apps/page.lapis.Control.svg
/usr/share/applications/page.lapis.Control.desktop
/usr/bin/lapis-hardware-mac
/usr/bin/lapis-slot
/usr/bin/lapis-charge
/usr/bin/lapis-camera
/usr/bin/lapis-flashlight
/usr/bin/lapis-autobright
/usr/bin/lapis-kwin-autobright
/etc/xdg/autostart/lapis-kwin-autobright.desktop
/usr/bin/lapis-clock
/usr/bin/lapis-pen-button
/usr/bin/lapis-pen-settings
/usr/bin/lapis-dolby
/usr/bin/lapis-dolby-settings
/usr/lib64/ladspa/lapis_swdap.so
/usr/lib/lapis-dolby/libswdap.so
/usr/lib/lapis-dolby/dax-default.xml
/usr/bin/lapis-qdcm
/usr/bin/lapis-pen-sync-bt
/usr/bin/lapis-folio
/usr/bin/lapis-osk-sync
/usr/bin/lapis-charge-thermal
/usr/bin/lapis-extensions
/usr/bin/lapis-pen-session
/usr/lib/modules-load.d/lapis-flash.conf
/usr/lib/systemd/system/mnt-persist.mount
/usr/lib/systemd/system/rmtfs.service.d/no-modem.conf
/usr/lib/systemd/system/lapis-hardware-mac.service
/usr/lib/systemd/system/lapis-charge.service
/usr/lib/systemd/user/lapis-autobright.service
/usr/lib/systemd/system/lapis-clock-restore.service
/usr/lib/systemd/system/lapis-clock-save.service
/usr/lib/systemd/system/lapis-clock-save.timer
/usr/lib/systemd/system/mark-boot-successful.service
/usr/lib/systemd/system/lapis-pen-button.service
/usr/lib/udev/rules.d/99-lapis-pen-touch.rules
/usr/lib/udev/rules.d/70-lapis-haptics.rules
/usr/lib/systemd/user/lapis-dolby-filter.service
/usr/lib/systemd/user/lapis-dolby.service
/usr/lib/systemd/user/lapis-qdcm.service
/usr/lib/systemd/user/lapis-folio.service
/usr/lib/systemd/user/lapis-osk-sync.service
/usr/lib/systemd/system/lapis-charge-thermal.service
/usr/lib/systemd/user/lapis-extensions.service
/usr/lib/systemd/user/lapis-pen-session.service
/usr/share/plasma/plasmoids/org.lapis.controls
/usr/share/polkit-1/actions/org.lapis.flashlight.policy
/usr/share/polkit-1/actions/org.lapis.charge.policy
/usr/share/gnome-shell/extensions/torch@lapis
/usr/share/gnome-shell/extensions/pen@lapis
/usr/share/gnome-shell/extensions/dolby@lapis
/usr/share/gnome-shell/extensions/osk@lapis
/usr/share/gnome-shell/extensions/touch@lapis
/usr/share/gnome-shell/extensions/power@lapis
/usr/share/glib-2.0/schemas/zz-lapis-extensions.gschema.override
/usr/share/applications/page.lapis.Pen.desktop
/usr/share/applications/page.lapis.Dolby.desktop
/usr/share/qdcm/qdcm_calib_data_nt36532_tianma_3k_video_mode_dsi_panel.json
/usr/share/qdcm/qdcm_calib_data_nt36532_boe_3k_video_mode_dsi_panel.json
/usr/lib/systemd/system/local-fs.target.wants/mnt-persist.mount
/usr/lib/systemd/system/multi-user.target.wants/lapis-hardware-mac.service
/usr/lib/systemd/system/multi-user.target.wants/lapis-charge.service
/usr/lib/systemd/system/multi-user.target.wants/mark-boot-successful.service
/usr/lib/systemd/system/sysinit.target.wants/lapis-clock-restore.service
/usr/lib/systemd/system/timers.target.wants/lapis-clock-save.timer
/usr/lib/systemd/system/multi-user.target.wants/lapis-pen-button.service
/usr/lib/systemd/user/graphical-session.target.wants/lapis-dolby.service
/usr/lib/systemd/user/graphical-session.target.wants/lapis-qdcm.service
/usr/lib/systemd/user/graphical-session.target.wants/lapis-folio.service
/usr/lib/systemd/user/graphical-session.target.wants/lapis-osk-sync.service
/usr/lib/systemd/system/multi-user.target.wants/lapis-charge-thermal.service
/usr/lib/systemd/user/graphical-session.target.wants/lapis-extensions.service
/usr/lib/systemd/user/graphical-session.target.wants/lapis-pen-session.service
