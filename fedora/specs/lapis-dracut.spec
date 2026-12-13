Name:           lapis-dracut
Version:        1.0
Release:        11%{?dist}
Summary:        Dracut modules for the Lenovo Yoga Tab Plus
License:        GPL-2.0-only
URL:            https://github.com/Lenovo-Yoga-Tab-Plus/lapis-pkgs
BuildArch:      noarch

Requires:       dracut
Requires:       systemd
Requires:       lapis-grub-config >= 1.0-12
Requires:       lenovo-lapis-firmware

%description
Dracut configuration for the Lenovo Yoga Tab Plus (TB520FU). The initramfs
includes DSP, GPU and video firmware for built-in drivers.

%prep

%build

%install
install -Dm755 %{lapis_sourcedir}/module-setup.sh \
    %{buildroot}/usr/lib/dracut/modules.d/90lapisfw/module-setup.sh
install -Dm644 %{lapis_sourcedir}/lapis.conf \
    %{buildroot}/usr/lib/dracut/dracut.conf.d/10-lapis.conf
install -Dm755 %{lapis_sourcedir}/lapis-refresh-initramfs \
    %{buildroot}/usr/bin/lapis-refresh-initramfs
install -Dm755 %{lapis_sourcedir}/lapis-plymouth-splash \
    %{buildroot}/usr/bin/lapis-plymouth-splash
install -Dm644 %{lapis_sourcedir}/71-lapis-plymouth.rules \
    %{buildroot}/usr/lib/udev/rules.d/71-lapis-plymouth.rules

%posttrans
if [ -e /usr/local/bin/lapis-refresh-initramfs ] && \
   [ ! -L /usr/local/bin/lapis-refresh-initramfs ]; then
    rm -f /usr/local/bin/lapis-refresh-initramfs
fi
if [ -x /usr/bin/lapis-refresh-initramfs ] && \
   [ -f /usr/share/kernel/lenovo-lapis/kernel.release ]; then
    /usr/bin/lapis-refresh-initramfs || :
fi

%files
/usr/lib/dracut/modules.d/90lapisfw/module-setup.sh
/usr/lib/dracut/dracut.conf.d/10-lapis.conf
/usr/bin/lapis-refresh-initramfs
/usr/bin/lapis-plymouth-splash
/usr/lib/udev/rules.d/71-lapis-plymouth.rules
