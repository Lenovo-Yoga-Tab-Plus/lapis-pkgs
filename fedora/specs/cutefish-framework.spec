# lapis-git: https://github.com/cutefishos/cutefish-framework.git 9c61873bfd63350b4d37955f367f7a102866e289 cutefish-framework-9c61873bfd63350b4d37955f367f7a102866e289
%global commit 9c61873bfd63350b4d37955f367f7a102866e289
%global debug_package %{nil}
%global __os_install_post %{nil}
%global _build_id_links none

Name:           cutefish-framework
Version:        1.0
Release:        2.git.9c61873%{?dist}
Summary:        CutefishOS shared desktop framework
License:        GPL-3.0-or-later
URL:            https://github.com/cutefishos/cutefish-framework
ExclusiveArch:  aarch64
Source0:        cutefish-framework-%{commit}.tar.gz

%description
CutefishOS shared desktop framework (commit 9c61873).

%prep
%autosetup -n cutefish-framework-%{commit}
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

find %{buildroot} -mindepth 1 \( -type f -o -type l \) | sed 's|^%{buildroot}||' | sort > %{_builddir}/cutefish-framework.files



%files -f %{_builddir}/cutefish-framework.files
