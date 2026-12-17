Name:           lapis-sound-conf
Version:        1.0
Release:        12%{?dist}
Summary:        Microphone routing, WirePlumber profile, and audio topology for the Lenovo Yoga Tab Plus
License:        MIT
URL:            https://github.com/Lenovo-Yoga-Tab-Plus/lapis-pkgs
BuildArch:      noarch

Requires:       alsa-ucm-conf-sm8650 >= 1.0-6
Requires:       kernel-lapis-modules >= 7.4.0-0.rc6.28
Requires:       alsa-utils
Requires:       wireplumber
Requires:       python3

%global debug_package %{nil}
%global __os_install_post %{nil}

%description
WirePlumber profile and the audio topology for the Lenovo Yoga Tab Plus
(TB520FU). Speaker processing is the Dolby app in lapis-utils.

%prep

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
install -Dm755 %{lapis_sourcedir}/lapis-patch-alsa-monitor \
    %{buildroot}/usr/bin/lapis-patch-alsa-monitor

%post
/usr/bin/lapis-patch-alsa-monitor || :

%preun
if [ "$1" -eq 0 ]; then
    /usr/bin/lapis-patch-alsa-monitor --remove || :
fi

%transfiletriggerin -- /usr/share/wireplumber/scripts/monitors/alsa.lua
/usr/bin/lapis-patch-alsa-monitor || :

%files
/usr/share/wireplumber/wireplumber.conf.d/lapis-audio.conf
/usr/share/wireplumber/scripts/device/lapis-hifi.lua
/usr/lib/firmware/qcom/sm8650/Lenovo-TB520FU-tplg.bin
/usr/lib/firmware/awinic/tb520fu-aw88461-speaker-cal.bin
/usr/bin/lapis-patch-alsa-monitor
