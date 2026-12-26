# lapis-git: https://github.com/cutefishos/clock.git 1c19161b022875a6d1029b365e934e8fd3245286 clock-1c19161b022875a6d1029b365e934e8fd3245286
%global commit 1c19161b022875a6d1029b365e934e8fd3245286
%global debug_package %{nil}
%global __os_install_post %{nil}
%global _build_id_links none

Name:           cutefish-clock
Version:        1.0
Release:        1.git.1c19161%{?dist}
Summary:        CutefishOS clock
License:        GPL-3.0-or-later
URL:            https://github.com/cutefishos/clock
ExclusiveArch:  aarch64
Source0:        clock-%{commit}.tar.gz

%description
CutefishOS clock (commit 1c19161).

%prep
%autosetup -n clock-%{commit}
for fscript in scripts/fetch-*.sh; do
    if [ -f "$fscript" ]; then bash "$fscript"; fi
done


%build
cmake -B build -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX=%{_prefix} \
  -DCMAKE_INSTALL_LIBDIR=%{_libdir} \
  -DBUILD_TESTING=OFF \
  
cmake --build build -j"$(nproc)"

%install
DESTDIR=%{buildroot} cmake --install build

find %{buildroot} -mindepth 1 \( -type f -o -type l \) | sed 's|^%{buildroot}||' | sort > %{_builddir}/cutefish-clock.files



%files -f %{_builddir}/cutefish-clock.files
