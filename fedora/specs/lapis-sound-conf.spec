Name:           lapis-sound-conf
Version:        1.0
Release:        14%{?dist}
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
# Mirror of upstream WirePlumber 0.5.19 tarball on Fedora's lookaside cache;
# gitlab.freedesktop.org serves an anti-bot HTML page to GitHub Actions runners.
Source0:        https://src.fedoraproject.org/repo/pkgs/wireplumber/wireplumber-0.5.19.tar.bz2/sha512/09ec2ed03226bf4f740ed932e583580576d95a0983a907c0373be39e802799bd78cc0acd5284e240a1320f0ad77668494ff11a4f8ae16ef9d6f38adfc72d5b5f/wireplumber-0.5.19.tar.bz2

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
/usr/lib/firmware/qcom/sm8650/Lenovo-TB520FU-tplg.bin
/usr/lib/firmware/awinic/tb520fu-aw88461-speaker-cal.bin
