Name:           lapis-hotspot
Version:        1.0
Release:        7%{?dist}
Summary:        Concurrent Wi-Fi hotspot for the Lenovo Yoga Tab Plus
License:        GPL-2.0-only
URL:            https://github.com/Lenovo-Yoga-Tab-Plus/lapis-pkgs
BuildArch:      noarch

Requires:       bash
Requires:       hostapd
Requires:       dnsmasq
Requires:       iw
Requires:       iproute
Requires:       NetworkManager
Requires:       nftables

%description
Concurrent Wi-Fi hotspot for the Lenovo Yoga Tab Plus (TB520FU).

%prep

%build

%install
install -Dm755 %{lapis_sourcedir}/lapis-hotspot %{buildroot}/usr/bin/lapis-hotspot
install -Dm600 %{lapis_sourcedir}/lapis-hotspot.conf %{buildroot}/etc/lapis-hotspot.conf
install -Dm644 %{lapis_sourcedir}/lapis-hotspot.service \
    %{buildroot}/usr/lib/systemd/system/lapis-hotspot.service
install -Dm644 %{lapis_sourcedir}/80-lapis-hotspot.rules \
    %{buildroot}/usr/lib/udev/rules.d/80-lapis-hotspot.rules
install -Dm644 %{lapis_sourcedir}/99-lapis-hotspot.conf \
    %{buildroot}/usr/lib/NetworkManager/conf.d/99-lapis-hotspot.conf
install -Dm644 %{lapis_sourcedir}/lapis-hotspot.xml \
    %{buildroot}/usr/lib/firewalld/zones/lapis-hotspot.xml

%post
if command -v firewall-cmd >/dev/null 2>&1 && firewall-cmd --state >/dev/null 2>&1; then
    firewall-cmd --reload >/dev/null 2>&1 || :
fi

%files
/usr/bin/lapis-hotspot
%config(noreplace) %attr(0600,root,root) /etc/lapis-hotspot.conf
/usr/lib/systemd/system/lapis-hotspot.service
/usr/lib/udev/rules.d/80-lapis-hotspot.rules
/usr/lib/NetworkManager/conf.d/99-lapis-hotspot.conf
/usr/lib/firewalld/zones/lapis-hotspot.xml
