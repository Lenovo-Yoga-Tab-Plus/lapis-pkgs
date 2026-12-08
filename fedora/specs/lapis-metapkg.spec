Name:           lapis-metapkg
Version:        1.0
Release:        11%{?dist}
Summary:        Lenovo Yoga Tab Plus support meta package
License:        MIT
URL:            https://github.com/Lenovo-Yoga-Tab-Plus/lapis-pkgs
BuildArch:      noarch

Requires:       kernel-lapis
Requires:       kernel-lapis-modules
Requires:       lenovo-lapis-firmware
Requires:       lapis-dracut
Requires:       lapis-grub-config
Requires:       alsa-ucm-conf-sm8650
Requires:       lapis-sound-conf
Requires:       lapis-configs
Requires:       lapis-utils
Requires:       lapis-hotspot
Requires:       lapis-adbd
Requires:       lapis-fingerprint
Requires:       fprintd
Requires:       fprintd-pam
Requires:       libcamera
Requires:       pipewire-plugin-libcamera
Requires:       qrtr
Requires:       hexagonrpc
Requires:       iio-sensor-proxy
Requires:       lapis-sensor-proxy
Requires:       mesa-dri-drivers
Requires:       mesa-vulkan-drivers
Requires:       wireless-regdb

%description
Pulls the Fedora packages that bring up the Lenovo Yoga Tab Plus
(TB520FU). qbootctl is not a dependency. The active slot is changed
with fastboot set_active, and lapis-slot only marks the booted slot
successful.

%prep

%build

%install
mkdir -p %{buildroot}/usr/share/lapis
echo 'Lenovo Yoga Tab Plus support meta package' > %{buildroot}/usr/share/lapis/metapkg

%files
/usr/share/lapis/metapkg
