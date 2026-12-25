%global debug_package %{nil}
%global __os_install_post %{nil}
%global _build_id_links none

Name:           lapis-cutefish-apps
Version:        1.0
Release:        1%{?dist}
Summary:        Native CutefishToolkit Lapis tablet control apps
License:        GPL-3.0-or-later
URL:            https://github.com/Lenovo-Yoga-Tab-Plus/lapis-pkgs
ExclusiveArch:  aarch64
Requires:       cutefish-toolkit
Requires:       lapis-utils

%description
Native C++20/Skia CutefishToolkit ports of lapis-control, lapis-dolby-settings,
lapis-pen-settings, and lapis-pen-float.

%build
cmake -S %{lapis_sourcedir} -B %{_builddir}/lapis-cutefish-apps-build -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX=%{_prefix} \
  -DCMAKE_INSTALL_LIBEXECDIR=libexec
cmake --build %{_builddir}/lapis-cutefish-apps-build -j"$(nproc)"

%install
DESTDIR=%{buildroot} cmake --install %{_builddir}/lapis-cutefish-apps-build
find %{buildroot} -mindepth 1 \( -type f -o -type l \) | sed 's|^%{buildroot}||' | sort > %{_builddir}/lapis-cutefish-apps.files

%files -f %{_builddir}/lapis-cutefish-apps.files
