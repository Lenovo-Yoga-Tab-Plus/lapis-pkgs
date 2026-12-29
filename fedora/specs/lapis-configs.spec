Name:           lapis-configs
Version:        1.1
Release:        48%{?dist}
Summary:        Network, camera, logind, and session configuration for the Lenovo Yoga Tab Plus
License:        MIT AND CC0-1.0
URL:            https://github.com/Lenovo-Yoga-Tab-Plus/lapis-pkgs
BuildArch:      noarch

Requires:       glib2
Requires:       iw
Requires:       systemd
Requires:       python3
Requires:       lapis-pipewire

%description
USB gadget address, Wi-Fi MAC policy, camera rules, logind, the
sleep configuration, and the Waydroid TB520FU identity helper for the
Lenovo Yoga Tab Plus (TB520FU).

%prep

%build

%install
install -Dm644 %{lapis_sourcedir}/lapis.conf \
    %{buildroot}/usr/lib/modules-load.d/lapis.conf
install -Dm644 %{lapis_sourcedir}/waydroid.conf \
    %{buildroot}/usr/lib/modules-load.d/waydroid.conf
install -Dm644 %{lapis_sourcedir}/lapis-camera.conf \
    %{buildroot}/usr/lib/modules-load.d/lapis-camera.conf
install -Dm644 %{lapis_sourcedir}/logind.conf \
    %{buildroot}/usr/lib/systemd/logind.conf.d/lapis.conf
install -Dm644 %{lapis_sourcedir}/10-usb0.network \
    %{buildroot}/usr/lib/systemd/network/10-usb0.network
install -Dm644 %{lapis_sourcedir}/20-wlan.network \
    %{buildroot}/usr/lib/systemd/network/20-wlan.network
install -Dm644 %{lapis_sourcedir}/10-wlan.link \
    %{buildroot}/usr/lib/systemd/network/10-wlan.link
install -Dm644 %{lapis_sourcedir}/70-lapis-camera.rules \
    %{buildroot}/usr/lib/udev/rules.d/70-lapis-camera.rules
install -Dm644 %{lapis_sourcedir}/72-lapis-pogo.rules \
    %{buildroot}/usr/lib/udev/rules.d/72-lapis-pogo.rules
install -Dm644 %{lapis_sourcedir}/gc13a0.yaml \
    %{buildroot}/usr/share/libcamera/ipa/simple/gc13a0.yaml
install -Dm644 %{lapis_sourcedir}/gc13a0.yaml \
    %{buildroot}/usr/share/libcamera/ipa/simple/gc13a2.yaml
install -Dm644 %{lapis_sourcedir}/sc202cs.yaml \
    %{buildroot}/usr/share/libcamera/ipa/simple/sc202cs.yaml
install -Dm644 %{lapis_sourcedir}/machine-info %{buildroot}/etc/machine-info
install -Dm644 %{lapis_sourcedir}/99-lapis-sensors.gschema.override \
    %{buildroot}/usr/share/glib-2.0/schemas/99-lapis-sensors.gschema.override
install -Dm644 %{lapis_sourcedir}/lenovo-yoga-tab-plus.tablet \
    %{buildroot}/usr/share/libwacom/lenovo-yoga-tab-plus.tablet
install -Dm644 %{lapis_sourcedir}/sleep.conf \
    %{buildroot}/usr/lib/systemd/sleep.conf.d/10-lapis.conf
install -Dm755 %{lapis_sourcedir}/lapis-wifi-suspend \
    %{buildroot}/usr/lib/systemd/system-sleep/lapis-wifi-suspend
install -Dm644 %{lapis_sourcedir}/50-lapis-libcamera-only.conf \
    %{buildroot}/usr/share/wireplumber/wireplumber.conf.d/50-lapis-libcamera-only.conf
install -Dm644 %{lapis_sourcedir}/99-lapis-wifi-mac.conf \
    %{buildroot}/usr/lib/NetworkManager/conf.d/99-lapis-wifi-mac.conf
install -Dm644 %{lapis_sourcedir}/90-lapis-perf.rules \
    %{buildroot}/usr/lib/udev/rules.d/90-lapis-perf.rules
install -Dm644 %{lapis_sourcedir}/90-lapis-wifi-regdom.rules \
    %{buildroot}/usr/lib/udev/rules.d/90-lapis-wifi-regdom.rules
install -Dm644 %{lapis_sourcedir}/90-lapis-perf.conf \
    %{buildroot}/usr/lib/sysctl.d/90-lapis-perf.conf
install -Dm644 %{lapis_sourcedir}/90-lapis-perf.tmpfiles \
    %{buildroot}/usr/lib/tmpfiles.d/90-lapis-perf.conf
install -Dm644 %{lapis_sourcedir}/lapis-balanced.tuned.conf \
    %{buildroot}/usr/lib/tuned/profiles/lapis-balanced/tuned.conf
install -Dm644 %{lapis_sourcedir}/lapis-performance.tuned.conf \
    %{buildroot}/usr/lib/tuned/profiles/lapis-performance/tuned.conf
install -Dm644 %{lapis_sourcedir}/lapis-powersave.tuned.conf \
    %{buildroot}/usr/lib/tuned/profiles/lapis-powersave/tuned.conf
install -Dm644 %{lapis_sourcedir}/waydroid-tb520fu.prop \
    %{buildroot}/usr/share/lapis/waydroid/tb520fu.prop
install -Dm644 %{lapis_sourcedir}/lapis-waydroid-touch.rc \
    %{buildroot}/usr/share/lapis/waydroid/lapis-waydroid-touch.rc
install -Dm755 %{lapis_sourcedir}/lapis-waydroid-identity \
    %{buildroot}/usr/bin/lapis-waydroid-identity
install -Dm644 %{lapis_sourcedir}/plasma-keyboard.sh \
    %{buildroot}/etc/xdg/plasma-workspace/env/90-lapis-keyboard.sh
install -Dm644 %{lapis_sourcedir}/plasma-kwinrc \
    %{buildroot}/etc/xdg/kwinrc
install -Dm755 %{lapis_sourcedir}/lapis-gnome-uclamp \
    %{buildroot}/usr/bin/lapis-gnome-uclamp
install -Dm644 %{lapis_sourcedir}/10-lapis-uclamp.conf \
    %{buildroot}/usr/lib/systemd/user/org.gnome.Shell@.service.d/10-lapis-uclamp.conf
install -Dm644 %{lapis_sourcedir}/99-lapis-gdm-power \
    %{buildroot}/etc/dconf/db/gdm.d/99-lapis-power

mkdir -p %{buildroot}/etc/systemd/system
for target in hibernate hybrid-sleep suspend-then-hibernate; do
    ln -s /dev/null %{buildroot}/etc/systemd/system/${target}.target
done

%post
glib-compile-schemas /usr/share/glib-2.0/schemas >/dev/null 2>&1 || :
dconf update >/dev/null 2>&1 || :
rm -f /etc/systemd/system/multi-user.target.wants/lapis-sync-state.service || :

%postun
glib-compile-schemas /usr/share/glib-2.0/schemas >/dev/null 2>&1 || :
dconf update >/dev/null 2>&1 || :

# plymouth owns /etc/plymouth/plymouthd.conf. Patch DeviceScale after the
# transaction so this package does not collide with plymouth at install.
%posttrans
conf=/etc/plymouth/plymouthd.conf
if [ -f "$conf" ]; then
    if grep -q '^DeviceScale=' "$conf"; then
        sed -i 's/^DeviceScale=.*/DeviceScale=2/' "$conf"
    else
        printf 'DeviceScale=2\n' >> "$conf"
    fi
fi
ppd=/etc/tuned/ppd.conf
if [ -f "$ppd" ]; then
    sed -i \
        -e 's/^balanced=balanced$/balanced=lapis-balanced/' \
        -e 's/^balanced=balanced-battery$/balanced=lapis-balanced/' \
        -e 's/^performance=throughput-performance$/performance=lapis-performance/' \
        -e 's/^power-saver=powersave$/power-saver=lapis-powersave/' \
        "$ppd"
fi
if [ -d /var/lib/waydroid/overlay ] && [ -f /usr/share/lapis/waydroid/lapis-waydroid-touch.rc ]; then
    install -Dm644 /usr/share/lapis/waydroid/lapis-waydroid-touch.rc \
        /var/lib/waydroid/overlay/vendor/etc/init/lapis-waydroid-touch.rc
    command -v restorecon >/dev/null 2>&1 && \
        restorecon -R /var/lib/waydroid/overlay/vendor/etc/init >/dev/null 2>&1 || :
fi

%files
%config(noreplace) /etc/machine-info
/etc/systemd/system/hibernate.target
/etc/systemd/system/hybrid-sleep.target
/etc/systemd/system/suspend-then-hibernate.target
/usr/lib/modules-load.d/lapis.conf
/usr/lib/modules-load.d/waydroid.conf
/usr/lib/modules-load.d/lapis-camera.conf
/usr/lib/systemd/logind.conf.d/lapis.conf
/usr/lib/systemd/network/10-usb0.network
/usr/lib/systemd/network/20-wlan.network
/usr/lib/systemd/network/10-wlan.link
/usr/lib/udev/rules.d/70-lapis-camera.rules
/usr/lib/udev/rules.d/72-lapis-pogo.rules
/usr/lib/udev/rules.d/90-lapis-perf.rules
/usr/lib/udev/rules.d/90-lapis-wifi-regdom.rules
/usr/lib/sysctl.d/90-lapis-perf.conf
/usr/lib/tmpfiles.d/90-lapis-perf.conf
/usr/lib/tuned/profiles/lapis-balanced/tuned.conf
/usr/lib/tuned/profiles/lapis-performance/tuned.conf
/usr/lib/tuned/profiles/lapis-powersave/tuned.conf
/usr/share/libcamera/ipa/simple/gc13a0.yaml
/usr/share/libcamera/ipa/simple/gc13a2.yaml
/usr/share/libcamera/ipa/simple/sc202cs.yaml
/usr/share/glib-2.0/schemas/99-lapis-sensors.gschema.override
/usr/share/libwacom/lenovo-yoga-tab-plus.tablet
/usr/lib/systemd/sleep.conf.d/10-lapis.conf
/usr/lib/systemd/system-sleep/lapis-wifi-suspend
/usr/share/wireplumber/wireplumber.conf.d/50-lapis-libcamera-only.conf
/usr/lib/NetworkManager/conf.d/99-lapis-wifi-mac.conf
/usr/share/lapis/waydroid/tb520fu.prop
/usr/share/lapis/waydroid/lapis-waydroid-touch.rc
/usr/bin/lapis-waydroid-identity
/etc/xdg/plasma-workspace/env/90-lapis-keyboard.sh
%config(noreplace) /etc/xdg/kwinrc
/usr/bin/lapis-gnome-uclamp
/usr/lib/systemd/user/org.gnome.Shell@.service.d/10-lapis-uclamp.conf
/etc/dconf/db/gdm.d/99-lapis-power
