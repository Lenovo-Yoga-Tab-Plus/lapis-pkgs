# lapis-git: https://github.com/cutefishos/calendar.git ff8b1050666b5ba050cfc8bba4495e449e98c305 calendar-ff8b1050666b5ba050cfc8bba4495e449e98c305
%global commit ff8b1050666b5ba050cfc8bba4495e449e98c305
%global debug_package %{nil}
%global __os_install_post %{nil}
%global _build_id_links none

Name:           cutefish-calendar
Version:        1.0
Release:        1.git.ff8b105%{?dist}
Summary:        CutefishOS calendar
License:        GPL-3.0-or-later
URL:            https://github.com/cutefishos/calendar
ExclusiveArch:  aarch64
Source0:        calendar-%{commit}.tar.gz

%description
CutefishOS calendar (commit ff8b105).

%prep
%autosetup -n calendar-%{commit}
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

find %{buildroot} -mindepth 1 \( -type f -o -type l \) | sed 's|^%{buildroot}||' | sort > %{_builddir}/cutefish-calendar.files



%files -f %{_builddir}/cutefish-calendar.files
