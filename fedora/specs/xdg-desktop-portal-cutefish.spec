# lapis-git: https://github.com/cutefishos/xdg-desktop-portal-cutefish.git 00b5828a55b5f103cfbe84dc91ee7011c965b1bb xdg-desktop-portal-cutefish-00b5828a55b5f103cfbe84dc91ee7011c965b1bb
%global commit 00b5828a55b5f103cfbe84dc91ee7011c965b1bb
%global debug_package %{nil}
%global __os_install_post %{nil}
%global _build_id_links none

Name:           xdg-desktop-portal-cutefish
Version:        1.0
Release:        2.git.00b5828%{?dist}
Summary:        XDG Desktop Portal backend for CutefishOS
License:        GPL-3.0-or-later
URL:            https://github.com/cutefishos/xdg-desktop-portal-cutefish
ExclusiveArch:  aarch64
Source0:        xdg-desktop-portal-cutefish-%{commit}.tar.gz

%description
XDG Desktop Portal backend for CutefishOS (commit 00b5828).

%prep
%autosetup -n xdg-desktop-portal-cutefish-%{commit}
for fscript in scripts/fetch-*.sh; do
    if [ -f "$fscript" ]; then bash "$fscript"; fi
done
patch --batch --forward -p1 < %{lapis_sourcedir}/0001-security-and-stability-fixes.patch

%build
cmake -B build -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX=%{_prefix} \
  -DCMAKE_INSTALL_LIBDIR=%{_libdir} \
  -DBUILD_TESTING=OFF \
  
cmake --build build -j"$(nproc)"

%install
DESTDIR=%{buildroot} cmake --install build

find %{buildroot} -mindepth 1 \( -type f -o -type l \) | sed 's|^%{buildroot}||' | sort > %{_builddir}/xdg-desktop-portal-cutefish.files



%files -f %{_builddir}/xdg-desktop-portal-cutefish.files
