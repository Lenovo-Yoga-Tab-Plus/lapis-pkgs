Name:           lapis-sound-conf
Version:        1.0
Release:        13%{?dist}
Summary:        Microphone routing, WirePlumber profile, and audio topology for the Lenovo Yoga Tab Plus
License:        MIT
URL:            https://github.com/Lenovo-Yoga-Tab-Plus/lapis-pkgs
BuildArch:      noarch

Requires:       alsa-ucm-conf-sm8650 >= 1.0-6
Requires:       kernel-lapis-modules >= 7.4.0-0.rc6.28
Requires:       alsa-utils
Requires:       wireplumber >= 0.5.18
Requires:       lapis-pipewire
BuildRequires:  patch
Source0:        https://gitlab.freedesktop.org/pipewire/wireplumber/-/archive/0.5.19/wireplumber-0.5.19.tar.gz

%global debug_package %{nil}
%global __os_install_post %{nil}

%description
WirePlumber profile and the audio topology for the Lenovo Yoga Tab Plus
(TB520FU). Speaker processing is the Dolby app in lapis-utils.

%prep
%setup -q -n wireplumber-0.5.19
patch -p1 < %{lapis_sourcedir}/alsa-device-ownership.patch

%build

%install
install -Dm644 %{lapis_sourcedir}/lapis-audio.conf \
    %{buildroot}/usr/share/wireplumber/wireplumber.conf.d/lapis-audio.conf
install -Dm644 %{lapis_sourcedir}/lapis-hifi.lua \
    %{buildroot}/usr/share/wireplumber/scripts/device/lapis-hifi.lua
install -Dm644 %{lapis_sourcedir}/Lenovo-TB520FU-tplg.bin \
    %{buildroot}/usr/lib/firmware/qcom/sm8650/Lenovo-TB520FU-tplg.bin
install -Dm644 %{lapis_sourcedir}/tb520fu-aw88461-speaker-cal.bin \
    %{buildroot}/usr/lib/firmware/awinic/tb520fu-aw88461-speaker-cal.bin
install -Dm644 src/scripts/monitors/alsa.lua \
    %{buildroot}/usr/share/wireplumber/scripts/monitors/lapis-alsa.lua

%post
file=/usr/local/share/wireplumber/scripts/monitors/alsa.lua
if [ "$1" -gt 1 ] && [ -f "$file" ] && [ ! -L "$file" ]; then
    digest=$(tail -n +2 "$file" | sha256sum | cut -d ' ' -f1)
    if [ "$(head -n 1 "$file")" = "-- lapis-managed alsa.lua sha256=$digest" ]; then
        rm -- "$file"
    fi
fi

%files
%license LICENSE
/usr/share/wireplumber/scripts/monitors/lapis-alsa.lua
/usr/share/wireplumber/wireplumber.conf.d/lapis-audio.conf
/usr/share/wireplumber/scripts/device/lapis-hifi.lua
/usr/lib/firmware/qcom/sm8650/Lenovo-TB520FU-tplg.bin
/usr/lib/firmware/awinic/tb520fu-aw88461-speaker-cal.bin
