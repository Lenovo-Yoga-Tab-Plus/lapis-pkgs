# lapis-git: https://github.com/cutefishos/settings.git 2b1163e93278c86ee4ae0370ab0e06dfc084d42d settings-2b1163e93278c86ee4ae0370ab0e06dfc084d42d
%global commit 2b1163e93278c86ee4ae0370ab0e06dfc084d42d
%global debug_package %{nil}
%global __os_install_post %{nil}
%global _build_id_links none

Name:           cutefish-settings
Version:        1.0
Release:        2.git.2b1163e%{?dist}
Summary:        CutefishOS Settings with Lapis tablet and software pages
License:        GPL-3.0-or-later
URL:            https://github.com/cutefishos/settings
ExclusiveArch:  aarch64
Source0:        settings-%{commit}.tar.gz

%description
CutefishOS Settings with Lapis tablet and software pages (commit 2b1163e).

%prep
%autosetup -n settings-%{commit}
for fscript in scripts/fetch-*.sh; do
    if [ -f "$fscript" ]; then bash "$fscript"; fi
done
patch --batch --forward -p1 < %{lapis_sourcedir}/lapis-tablet-settings.patch

%build
cmake -B build -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX=%{_prefix} \
  -DCMAKE_INSTALL_LIBDIR=%{_libdir} \
  -DBUILD_TESTING=OFF \
  
cmake --build build -j"$(nproc)"

%install
DESTDIR=%{buildroot} cmake --install build

find %{buildroot} -mindepth 1 \( -type f -o -type l \) | sed 's|^%{buildroot}||' | sort > %{_builddir}/cutefish-settings.files



%files -f %{_builddir}/cutefish-settings.files
