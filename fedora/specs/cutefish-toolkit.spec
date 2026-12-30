# lapis-git: https://github.com/cutefishos/cutefish-toolkit.git aebcfd5b9fe76701636ea0b0fa28da428fb426bd cutefish-toolkit-aebcfd5b9fe76701636ea0b0fa28da428fb426bd
%global commit aebcfd5b9fe76701636ea0b0fa28da428fb426bd
%global debug_package %{nil}
%global __os_install_post %{nil}
%global _build_id_links none

Name:           cutefish-toolkit
Version:        1.0
Release:        3.git.aebcfd5%{?dist}
Summary:        Cutefish UI toolkit (Wayland + Skia on GLES)
License:        GPL-3.0-or-later
URL:            https://github.com/cutefishos/cutefish-toolkit
ExclusiveArch:  aarch64
Source0:        cutefish-toolkit-%{commit}.tar.gz

%description
The UI toolkit every Cutefish application is built with: a Wayland client for
cutefish-compositor drawing with Skia on GLES.

%prep
%autosetup -n cutefish-toolkit-%{commit}
patch --batch --forward -p1 < %{lapis_sourcedir}/lapis-toolkit.patch
patch --batch --forward -p1 < %{lapis_sourcedir}/0001-security-and-stability-fixes.patch
bash scripts/fetch-skia.sh || true
mkdir -p third_party/skia/bin
ln -sf /usr/bin/gn third_party/skia/bin/gn

%build
cmake -B build -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX=%{_prefix} \
  -DCMAKE_INSTALL_LIBDIR=%{_libdir} \
  -DBUILD_TESTING=OFF
cmake --build build -j"$(nproc)"

%install
DESTDIR=%{buildroot} cmake --install build
find %{buildroot} -mindepth 1 \( -type f -o -type l \) | sed 's|^%{buildroot}||' | sort > %{_builddir}/cutefish-toolkit.files

%files -f %{_builddir}/cutefish-toolkit.files
