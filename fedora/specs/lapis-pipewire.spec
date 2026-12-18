Name:           lapis-pipewire
Version:        1.6.12
Release:        1%{?dist}
Summary:        Lapis PulseAudio protocol module for PipeWire
License:        MIT
URL:            https://gitlab.freedesktop.org/pipewire/pipewire
Source0:        https://gitlab.freedesktop.org/pipewire/pipewire/-/archive/%{version}/pipewire-%{version}.tar.gz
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
