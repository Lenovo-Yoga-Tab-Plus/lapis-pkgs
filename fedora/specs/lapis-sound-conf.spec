Name:           lapis-sound-conf
Version:        1.0
Release:        8%{?dist}
Summary:        Speaker, microphone, and topology configuration for the Lenovo Yoga Tab Plus
License:        MIT
URL:            https://github.com/Lenovo-Yoga-Tab-Plus/lapis-pkgs
BuildArch:      noarch

Requires:       alsa-ucm-conf-sm8650
Requires:       alsa-utils
Requires:       wireplumber
Requires:       ladspa-swh-plugins
Requires:       python3
Requires:       python3-gobject
Requires:       gtk4
Requires:       libadwaita

%global debug_package %{nil}
%global __os_install_post %{nil}

%description
WirePlumber profile, speaker tuning, and the audio topology for the
Lenovo Yoga Tab Plus (TB520FU).

%prep

%build

%install
install -Dm644 %{lapis_sourcedir}/lapis-audio.conf \
    %{buildroot}/usr/share/wireplumber/wireplumber.conf.d/lapis-audio.conf
install -Dm644 %{lapis_sourcedir}/lapis-hifi.lua \
    %{buildroot}/usr/share/wireplumber/scripts/device/lapis-hifi.lua
install -Dm755 %{lapis_sourcedir}/lapis-speaker \
    %{buildroot}/usr/bin/lapis-speaker
install -Dm644 %{lapis_sourcedir}/lapis-speaker.desktop \
    %{buildroot}/usr/share/applications/lapis-speaker.desktop
install -Dm644 %{lapis_sourcedir}/Lenovo-TB520FU-tplg.bin \
    %{buildroot}/usr/lib/firmware/qcom/sm8650/Lenovo-TB520FU-tplg.bin

%files
/usr/share/wireplumber/wireplumber.conf.d/lapis-audio.conf
/usr/share/wireplumber/scripts/device/lapis-hifi.lua
/usr/bin/lapis-speaker
/usr/share/applications/lapis-speaker.desktop
/usr/lib/firmware/qcom/sm8650/Lenovo-TB520FU-tplg.bin
