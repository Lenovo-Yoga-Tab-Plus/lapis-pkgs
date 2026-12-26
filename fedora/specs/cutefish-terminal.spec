# lapis-git: https://github.com/cutefishos/terminal.git ac49a4da31ff8740b74cfe51e4e28b233571eb30 terminal-ac49a4da31ff8740b74cfe51e4e28b233571eb30
%global commit ac49a4da31ff8740b74cfe51e4e28b233571eb30
%global debug_package %{nil}
%global __os_install_post %{nil}
%global _build_id_links none

Name:           cutefish-terminal
Version:        1.0
Release:        1.git.ac49a4d%{?dist}
Summary:        CutefishOS terminal emulator
License:        GPL-3.0-or-later
URL:            https://github.com/cutefishos/terminal
ExclusiveArch:  aarch64
Source0:        terminal-%{commit}.tar.gz

%description
CutefishOS terminal emulator (commit ac49a4d).

%prep
%autosetup -n terminal-%{commit}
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

find %{buildroot} -mindepth 1 \( -type f -o -type l \) | sed 's|^%{buildroot}||' | sort > %{_builddir}/cutefish-terminal.files



%files -f %{_builddir}/cutefish-terminal.files
