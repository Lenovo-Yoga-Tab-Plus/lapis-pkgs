%global debug_package %{nil}
%global __os_install_post %{nil}
%global _build_id_links none

Name:           cutefish-tweaks
Version:        1.0
Release:        1%{?dist}
Summary:        Native CutefishToolkit tweaker for CutefishOS and Lapis
License:        GPL-3.0-or-later
URL:            https://github.com/Lenovo-Yoga-Tab-Plus/lapis-pkgs
ExclusiveArch:  aarch64
Requires:       cutefish-toolkit

%description
Native C++20/Skia CutefishToolkit tweaker for CutefishOS and Lapis.

%build
cmake -S %{lapis_sourcedir} -B %{_builddir}/cutefish-tweaks-build -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX=%{_prefix}
cmake --build %{_builddir}/cutefish-tweaks-build -j"$(nproc)"

%install
DESTDIR=%{buildroot} cmake --install %{_builddir}/cutefish-tweaks-build
install -Dm644 %{lapis_sourcedir}/cutefish-tweaks.desktop %{buildroot}/usr/share/applications/cutefish-tweaks.desktop
install -Dm644 %{lapis_sourcedir}/cutefish-tweaks.svg %{buildroot}/usr/share/icons/hicolor/scalable/apps/cutefish-tweaks.svg
install -Dm644 %{lapis_sourcedir}/cutefish-tweaks.svg %{buildroot}/usr/share/icons/Cutefish/apps/scalable/cutefish-tweaks.svg
find %{buildroot} -mindepth 1 \( -type f -o -type l \) | sed 's|^%{buildroot}||' | sort > %{_builddir}/cutefish-tweaks.files

%files -f %{_builddir}/cutefish-tweaks.files
