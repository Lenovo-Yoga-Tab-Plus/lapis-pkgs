Name:           lapis-pipewire
Version:        1.6.12
Release:        1%{?dist}
Summary:        Lapis PulseAudio protocol module for PipeWire
License:        MIT
URL:            https://gitlab.freedesktop.org/pipewire/pipewire
# Mirror of upstream 1.6.12 tarball on Fedora's lookaside cache; gitlab.freedesktop.org
# serves an anti-bot HTML page to GitHub Actions runners on archive URLs.
Source0:        https://src.fedoraproject.org/repo/pkgs/pipewire/pipewire-%{version}.tar.gz/sha512/4dc757e8d7538f5d7845f85ba2267943c849f4acec4af049127f2f690b0a97b6c81802277782d548b9143511b4b24732e61bcdd867d0fc10fe7196b8eb999533/pipewire-%{version}.tar.gz
BuildRequires:  gcc meson ninja-build patchelf patch dbus-devel avahi-devel glib2-devel
Requires:       pipewire-pulseaudio >= %{version}

%description
Handle short cached sounds and card enumeration in the PulseAudio server.

%prep
%setup -q -n pipewire-%{version}
patch -p1 < %{lapis_sourcedir}/0001-pulse-drain-cached-samples.patch
patch -p1 < %{lapis_sourcedir}/0002-publish-ready-cards.patch

%build
meson setup build --prefix=/usr --libdir=%{_libdir} --buildtype=release \
    -Dauto_features=disabled -Ddbus=enabled -Dgsettings=enabled \
    -Davahi=enabled -Dflatpak=enabled -Dsession-managers=[]
ninja -C build %{?_smp_mflags} src/modules/libpipewire-module-protocol-pulse.so

%install
sh %{lapis_sourcedir}/install-module %{buildroot} %{_libdir}

%files
%license COPYING
%{_libdir}/lapis/pipewire-0.3/libpipewire-module-protocol-pulse.so
/usr/lib/systemd/user/pipewire-pulse.service.d/60-lapis.conf
