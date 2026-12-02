Name:           alsa-ucm-conf-sm8650
Version:        1.0
Release:        2%{?dist}
Summary:        ALSA Use Case Manager configuration for the Lenovo Yoga Tab Plus
License:        MIT
URL:            https://github.com/Lenovo-Yoga-Tab-Plus/lapis-pkgs
BuildArch:      noarch

Requires:       alsa-ucm-conf

%description
ALSA UCM profiles for the Lenovo Yoga Tab Plus (TB520FU). The card name
is Lenovo-TB520FU. Silicium also looks the board name "lapis" up beside
the card.

%prep

%build

%install
install -Dm644 %{lapis_sourcedir}/Lenovo-TB520FU.conf \
    %{buildroot}/usr/share/alsa/ucm2/Lenovo/TB520FU/Lenovo-TB520FU.conf
install -Dm644 %{lapis_sourcedir}/HiFi.conf \
    %{buildroot}/usr/share/alsa/ucm2/Lenovo/TB520FU/HiFi.conf
mkdir -p %{buildroot}/usr/share/alsa/ucm2/conf.d/sm8650
ln -s ../../Lenovo/TB520FU/Lenovo-TB520FU.conf \
    %{buildroot}/usr/share/alsa/ucm2/conf.d/sm8650/Lenovo-TB520FU.conf
ln -s Lenovo-TB520FU.conf \
    %{buildroot}/usr/share/alsa/ucm2/conf.d/sm8650/Lenovo-YogaTabPlus-TB520FU-lapis.conf

%files
/usr/share/alsa/ucm2/Lenovo/TB520FU
/usr/share/alsa/ucm2/conf.d/sm8650/Lenovo-TB520FU.conf
/usr/share/alsa/ucm2/conf.d/sm8650/Lenovo-YogaTabPlus-TB520FU-lapis.conf
