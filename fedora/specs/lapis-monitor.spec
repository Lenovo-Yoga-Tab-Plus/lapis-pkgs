%global debug_package %{nil}
%global __os_install_post %{nil}
%global _build_id_links none

Name:           lapis-monitor
Version:        1.0
Release:        1%{?dist}
Summary:        Live system monitor for the Cutefish menu bar
License:        GPL-3.0-or-later
URL:            https://github.com/Lenovo-Yoga-Tab-Plus/lapis-pkgs
ExclusiveArch:  aarch64
Requires:       cutefish-toolkit
Requires:       cutefish-system-monitor

%description
Live CPU/RAM/network/temperature menu bar monitor for CutefishOS on Lapis.

%build
cmake -S %{lapis_sourcedir} -B %{_builddir}/lapis-monitor-build -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX=%{_prefix}
cmake --build %{_builddir}/lapis-monitor-build -j"$(nproc)"

%install
DESTDIR=%{buildroot} cmake --install %{_builddir}/lapis-monitor-build
find %{buildroot} -mindepth 1 \( -type f -o -type l \) | sed 's|^%{buildroot}||' | sort > %{_builddir}/lapis-monitor.files

%files -f %{_builddir}/lapis-monitor.files
