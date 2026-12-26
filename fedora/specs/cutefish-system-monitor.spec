# lapis-git: https://github.com/cutefishos/system-monitor.git 30991b89ad2345632716cc5d8ff7b3cb9a1e3ad1 system-monitor-30991b89ad2345632716cc5d8ff7b3cb9a1e3ad1
%global commit 30991b89ad2345632716cc5d8ff7b3cb9a1e3ad1
%global debug_package %{nil}
%global __os_install_post %{nil}
%global _build_id_links none

Name:           cutefish-system-monitor
Version:        1.0
Release:        1.git.30991b8%{?dist}
Summary:        CutefishOS system monitor
License:        GPL-3.0-or-later
URL:            https://github.com/cutefishos/system-monitor
ExclusiveArch:  aarch64
Source0:        system-monitor-%{commit}.tar.gz

%description
CutefishOS system monitor (commit 30991b8).

%prep
%autosetup -n system-monitor-%{commit}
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

find %{buildroot} -mindepth 1 \( -type f -o -type l \) | sed 's|^%{buildroot}||' | sort > %{_builddir}/cutefish-system-monitor.files



%files -f %{_builddir}/cutefish-system-monitor.files
