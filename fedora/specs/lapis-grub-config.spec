Name:           lapis-grub-config
Version:        1.0
Release:        5%{?dist}
Summary:        GRUB config refresh helper for the Lenovo Yoga Tab Plus
License:        MIT
URL:            https://github.com/Lenovo-Yoga-Tab-Plus/lapis-pkgs
BuildArch:      noarch

Requires:       bash
Requires:       coreutils
Requires:       util-linux

%description
Rewrites the Yoga Tab Plus GRUB menu from the kernel and initramfs on
the boot filesystem. The helper is /usr/local/bin/lapis-refresh-grub-config,
which is the path the image builder calls. It does not change the active
slot.

%prep

%build

%install
install -Dm755 %{lapis_sourcedir}/lapis-refresh-grub-config \
    %{buildroot}/usr/local/bin/lapis-refresh-grub-config

%files
/usr/local/bin/lapis-refresh-grub-config
