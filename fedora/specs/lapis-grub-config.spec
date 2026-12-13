Name:           lapis-grub-config
Version:        1.0
Release:        13%{?dist}
Summary:        GRUB config refresh helper for the Lenovo Yoga Tab Plus
License:        MIT
URL:            https://github.com/Lenovo-Yoga-Tab-Plus/lapis-pkgs
BuildArch:      noarch

Requires:       bash
Requires:       coreutils
Requires:       util-linux

%description
Rewrites the Yoga Tab Plus GRUB menu from the kernel and initramfs on
the boot filesystem. The helper is /usr/bin/lapis-refresh-grub-config.
It does not change the active slot.

%prep

%build

%install
install -Dm755 %{lapis_sourcedir}/lapis-refresh-grub-config \
    %{buildroot}/usr/bin/lapis-refresh-grub-config

%post
if [ -e /usr/local/bin/lapis-refresh-grub-config ] && \
   [ ! -L /usr/local/bin/lapis-refresh-grub-config ]; then
    rm -f /usr/local/bin/lapis-refresh-grub-config
fi

%posttrans
if [ -x /usr/bin/lapis-refresh-initramfs ] && \
   [ -f /usr/share/kernel/lenovo-lapis/kernel.release ]; then
    /usr/bin/lapis-refresh-initramfs || :
fi

%files
/usr/bin/lapis-refresh-grub-config
