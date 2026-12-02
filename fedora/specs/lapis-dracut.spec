Name:           lapis-dracut
Version:        1.0
Release:        6%{?dist}
Summary:        Dracut modules for the Lenovo Yoga Tab Plus
License:        GPL-2.0-only
URL:            https://github.com/Lenovo-Yoga-Tab-Plus/lapis-pkgs
BuildArch:      noarch

Requires:       dracut
Requires:       lenovo-lapis-firmware

%description
Dracut configuration for the Lenovo Yoga Tab Plus (TB520FU). The panel
firmware is copied into the initramfs. The rest of the drivers stay out
of it because they are built into the kernel.

%prep

%build

%install
install -Dm755 %{lapis_sourcedir}/module-setup.sh \
    %{buildroot}/usr/lib/dracut/modules.d/90lapisfw/module-setup.sh
install -Dm644 %{lapis_sourcedir}/lapis.conf \
    %{buildroot}/usr/lib/dracut/dracut.conf.d/10-lapis.conf
install -Dm755 %{lapis_sourcedir}/lapis-refresh-initramfs \
    %{buildroot}/usr/local/bin/lapis-refresh-initramfs

%posttrans
if [ -x /usr/local/bin/lapis-refresh-initramfs ]; then
    /usr/local/bin/lapis-refresh-initramfs >/dev/null 2>&1 || :
fi

%files
/usr/lib/dracut/modules.d/90lapisfw/module-setup.sh
/usr/lib/dracut/dracut.conf.d/10-lapis.conf
/usr/local/bin/lapis-refresh-initramfs
